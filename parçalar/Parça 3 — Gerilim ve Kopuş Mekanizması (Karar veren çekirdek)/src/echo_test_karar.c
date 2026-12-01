/*
 * echo_test_karar.c — echo Parça 3 canlı görsel doğrulama modu (--test-karar).
 *
 * Gerçek 0x14 ekosistemi akışı (sıfır bypass):
 *   - Görsel akış : Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3
 *                   Yalnızca gerçek `goz` akışından (--goz-kanal veya standart
 *                   girdi) gelen "[X, Y, R, G, B]" pikselleri işlenir.
 *   - Hareket akışı: El -> Sinaps -> Parça 2
 *                   Ayrı gerçek zamanlı `pthread` iş parçacığında --el-kanal
 *                   üzerinden gelen ham hareket komutları olay anında Makine
 *                   zamanı ile damgalanarak işlenir.
 *   - Tepki çıkışı : Parça 3 -> Sinaps -> El (--tepki-kanal)
 *   - Canlı pencere ve MP4 kaydı: Sol tarafta canlı ekran + yapılan/seçilen
 *     hareket, sağ tarafta Karar durumu, Seçilen hareket, Aktif dal, kaynak
 *     uyanan zincir / enkaz ve olasılık dağılımı, alt şeritte canlı Dal ağacı
 *     ve son kararlar şeridi.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca3.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <cairo/cairo.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static atomic_int g_karar_durdur = 0;

static void karar_sinyal_yakala(int sig)
{
	(void)sig;
	atomic_store(&g_karar_durdur, 1);
}

static void kisa_bekle_ms(long ms)
{
	struct timespec ts;
	ts.tv_sec = ms / 1000L;
	ts.tv_nsec = (ms % 1000L) * 1000000L;
	nanosleep(&ts, NULL);
}

/* ------------------------------------------- MP4 bölüm işaretleri ve kayıt */

typedef struct bolum_isareti {
	int64_t baslangic_ms;
	int64_t bitis_ms;
	char baslik[320];
} bolum_isareti;

typedef struct bolum_listesi {
	bolum_isareti *ogeler;
	size_t sayi;
	size_t kapasite;
} bolum_listesi;

static void bolum_ekle(bolum_listesi *bl, int64_t ms, const char *baslik)
{
	bolum_isareti *yeni;

	if (bl->sayi == bl->kapasite) {
		size_t kap = (bl->kapasite == 0u) ? 16u : bl->kapasite * 2u;
		yeni = (bolum_isareti *)realloc(bl->ogeler, kap * sizeof(bolum_isareti));
		if (yeni == NULL) {
			return;
		}
		bl->ogeler = yeni;
		bl->kapasite = kap;
	}
	if (bl->sayi > 0u) {
		int64_t bitis = ms;
		if (bitis <= bl->ogeler[bl->sayi - 1u].baslangic_ms) {
			bitis = bl->ogeler[bl->sayi - 1u].baslangic_ms + 1;
		}
		bl->ogeler[bl->sayi - 1u].bitis_ms = bitis;
	}
	bl->ogeler[bl->sayi].baslangic_ms = ms;
	bl->ogeler[bl->sayi].bitis_ms = ms + 1000;
	snprintf(bl->ogeler[bl->sayi].baslik, sizeof(bl->ogeler[bl->sayi].baslik),
		 "%s", baslik);
	bl->sayi++;
}

typedef struct video_kayit {
	AVFormatContext *fmt_ctx;
	AVCodecContext *codec_ctx;
	AVStream *stream;
	struct SwsContext *sws_ctx;
	AVFrame *yuv_frame;
	AVPacket *pkt;
	int32_t genislik;
	int32_t yukseklik;
	int64_t kare_indeks;
} video_kayit;

static int video_paketleri_yaz(video_kayit *vk)
{
	int ret;

	while (1) {
		ret = avcodec_receive_packet(vk->codec_ctx, vk->pkt);
		if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
			return 0;
		}
		if (ret < 0) {
			return -1;
		}
		av_packet_rescale_ts(vk->pkt, vk->codec_ctx->time_base, vk->stream->time_base);
		vk->pkt->stream_index = vk->stream->index;
		ret = av_interleaved_write_frame(vk->fmt_ctx, vk->pkt);
		av_packet_unref(vk->pkt);
		if (ret < 0) {
			return -1;
		}
	}
}

static int video_ac(video_kayit *vk, const char *dosya_yolu, int32_t w, int32_t h)
{
	const AVCodec *codec;
	int ret;

	memset(vk, 0, sizeof(*vk));
	vk->genislik = w;
	vk->yukseklik = h;
	av_log_set_level(AV_LOG_ERROR);

	ret = avformat_alloc_output_context2(&vk->fmt_ctx, NULL, "mp4", dosya_yolu);
	if (ret < 0 || vk->fmt_ctx == NULL) {
		return -1;
	}
	codec = avcodec_find_encoder_by_name("libx264");
	if (codec == NULL) {
		codec = avcodec_find_encoder(AV_CODEC_ID_H264);
	}
	if (codec == NULL) {
		return -1;
	}
	vk->stream = avformat_new_stream(vk->fmt_ctx, NULL);
	if (vk->stream == NULL) {
		return -1;
	}
	vk->codec_ctx = avcodec_alloc_context3(codec);
	if (vk->codec_ctx == NULL) {
		return -1;
	}

	vk->codec_ctx->width = w;
	vk->codec_ctx->height = h;
	vk->codec_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
	vk->codec_ctx->time_base = (AVRational){1, 1000};
	vk->codec_ctx->framerate = (AVRational){20, 1};
	vk->codec_ctx->gop_size = 20;
	vk->codec_ctx->max_b_frames = 0;

	if (vk->fmt_ctx->oformat->flags & AVFMT_GLOBALHEADER) {
		vk->codec_ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
	}
	(void)av_opt_set(vk->codec_ctx->priv_data, "preset", "ultrafast", 0);
	(void)av_opt_set(vk->codec_ctx->priv_data, "tune", "zerolatency", 0);
	(void)av_opt_set(vk->codec_ctx->priv_data, "crf", "20", 0);

	if (avcodec_open2(vk->codec_ctx, codec, NULL) < 0) {
		return -1;
	}
	if (avcodec_parameters_from_context(vk->stream->codecpar, vk->codec_ctx) < 0) {
		return -1;
	}
	vk->stream->time_base = vk->codec_ctx->time_base;

	if (!(vk->fmt_ctx->oformat->flags & AVFMT_NOFILE)) {
		if (avio_open(&vk->fmt_ctx->pb, dosya_yolu, AVIO_FLAG_WRITE) < 0) {
			return -1;
		}
	}
	if (avformat_write_header(vk->fmt_ctx, NULL) < 0) {
		return -1;
	}

	vk->yuv_frame = av_frame_alloc();
	vk->pkt = av_packet_alloc();
	if (vk->yuv_frame == NULL || vk->pkt == NULL) {
		return -1;
	}
	vk->yuv_frame->format = vk->codec_ctx->pix_fmt;
	vk->yuv_frame->width = w;
	vk->yuv_frame->height = h;
	if (av_frame_get_buffer(vk->yuv_frame, 32) < 0) {
		return -1;
	}
	vk->sws_ctx = sws_getContext(w, h, AV_PIX_FMT_BGRA,
				     w, h, AV_PIX_FMT_YUV420P,
				     SWS_POINT, NULL, NULL, NULL);
	if (vk->sws_ctx == NULL) {
		return -1;
	}
	return 0;
}

static int video_kare_yaz(video_kayit *vk, const uint8_t *bgra, int stride, int64_t pts_ms)
{
	const uint8_t *src_slices[1];
	int src_strides[1];

	if (av_frame_make_writable(vk->yuv_frame) < 0) {
		return -1;
	}
	src_slices[0] = bgra;
	src_strides[0] = stride;
	sws_scale(vk->sws_ctx, src_slices, src_strides, 0, vk->yukseklik,
		  vk->yuv_frame->data, vk->yuv_frame->linesize);

	vk->yuv_frame->pts = pts_ms;
	if (avcodec_send_frame(vk->codec_ctx, vk->yuv_frame) < 0) {
		return -1;
	}
	vk->kare_indeks++;
	return video_paketleri_yaz(vk);
}

static void video_bolumleri_ekle(video_kayit *vk, const bolum_listesi *bl, int64_t son_ms)
{
	size_t i;

	if (vk->fmt_ctx == NULL || bl == NULL || bl->sayi == 0u) {
		return;
	}
	vk->fmt_ctx->chapters = (AVChapter **)av_calloc(bl->sayi, sizeof(AVChapter *));
	if (vk->fmt_ctx->chapters == NULL) {
		return;
	}
	for (i = 0; i < bl->sayi; i++) {
		AVChapter *ch = (AVChapter *)av_mallocz(sizeof(AVChapter));
		int64_t bitis = (i + 1u < bl->sayi) ? bl->ogeler[i].bitis_ms : son_ms;
		if (ch == NULL) {
			break;
		}
		if (bitis <= bl->ogeler[i].baslangic_ms) {
			bitis = bl->ogeler[i].baslangic_ms + 1;
		}
		ch->id = (int64_t)(i + 1u);
		ch->time_base = (AVRational){1, 1000};
		ch->start = bl->ogeler[i].baslangic_ms;
		ch->end = bitis;
		(void)av_dict_set(&ch->metadata, "title", bl->ogeler[i].baslik, 0);
		vk->fmt_ctx->chapters[vk->fmt_ctx->nb_chapters++] = ch;
	}
}

static void video_kapat(video_kayit *vk, const bolum_listesi *bl, int64_t son_ms)
{
	if (vk->codec_ctx != NULL) {
		(void)avcodec_send_frame(vk->codec_ctx, NULL);
		(void)video_paketleri_yaz(vk);
	}
	video_bolumleri_ekle(vk, bl, son_ms);
	if (vk->fmt_ctx != NULL) {
		(void)av_write_trailer(vk->fmt_ctx);
		if (!(vk->fmt_ctx->oformat->flags & AVFMT_NOFILE) && vk->fmt_ctx->pb != NULL) {
			(void)avio_closep(&vk->fmt_ctx->pb);
		}
		avformat_free_context(vk->fmt_ctx);
	}
	if (vk->sws_ctx != NULL) sws_freeContext(vk->sws_ctx);
	if (vk->yuv_frame != NULL) av_frame_free(&vk->yuv_frame);
	if (vk->pkt != NULL) av_packet_free(&vk->pkt);
	if (vk->codec_ctx != NULL) avcodec_free_context(&vk->codec_ctx);
	memset(vk, 0, sizeof(*vk));
}

/* ------------------------------------------- X11 canlı izleme penceresi */

static void pencere_utf8_baslik_ayarla(Display *dpy, Window win, const char *baslik)
{
	Atom net_wm_name = XInternAtom(dpy, "_NET_WM_NAME", False);
	Atom utf8_string = XInternAtom(dpy, "UTF8_STRING", False);

	XStoreName(dpy, win, baslik);
	if (net_wm_name != None && utf8_string != None) {
		XChangeProperty(dpy, win, net_wm_name, utf8_string, 8,
				PropModeReplace,
				(const unsigned char *)baslik, (int)strlen(baslik));
	}
}

static void pencere_her_zaman_ustte_ozellik(Display *dpy, Window win)
{
	Atom net_wm_state = XInternAtom(dpy, "_NET_WM_STATE", False);
	Atom state_above = XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False);
	Atom kde_above = XInternAtom(dpy, "_KDE_NET_WM_STATE_STAYS_ON_TOP", False);
	Atom states[2];
	int n = 0;

	if (net_wm_state == None) return;
	if (state_above != None) states[n++] = state_above;
	if (kde_above != None) states[n++] = kde_above;
	if (n > 0) {
		XChangeProperty(dpy, win, net_wm_state, XA_ATOM, 32,
				PropModeReplace, (const unsigned char *)states, n);
	}
}

static void pencere_her_zaman_ustte_mesaj(Display *dpy, Window root, Window win)
{
	Atom net_wm_state = XInternAtom(dpy, "_NET_WM_STATE", False);
	Atom state_above = XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False);
	XEvent ev;

	if (net_wm_state == None || state_above == None) {
		return;
	}
	memset(&ev, 0, sizeof(ev));
	ev.xclient.type = ClientMessage;
	ev.xclient.window = win;
	ev.xclient.message_type = net_wm_state;
	ev.xclient.format = 32;
	ev.xclient.data.l[0] = 1;
	ev.xclient.data.l[1] = (long)state_above;
	ev.xclient.data.l[2] = 0;
	ev.xclient.data.l[3] = 1;
	XSendEvent(dpy, root, False,
		   SubstructureRedirectMask | SubstructureNotifyMask, &ev);
}

static int pencere_kok_konum(Display *dpy, Window root, Window pencere,
			     int32_t *out_x, int32_t *out_y,
			     int32_t *out_w, int32_t *out_h)
{
	Window kok_don;
	Window cocuk;
	int rx = 0, ry = 0, wx = 0, wy = 0;
	unsigned int gw = 0, gh = 0, bw = 0, depth = 0;

	if (pencere == 0) return 0;
	if (!XGetGeometry(dpy, pencere, &kok_don, &rx, &ry, &gw, &gh, &bw, &depth)) return 0;
	if (!XTranslateCoordinates(dpy, pencere, root, 0, 0, &wx, &wy, &cocuk)) return 0;
	if (out_x != NULL) *out_x = (int32_t)wx;
	if (out_y != NULL) *out_y = (int32_t)wy;
	if (out_w != NULL) *out_w = (int32_t)gw;
	if (out_h != NULL) *out_h = (int32_t)gh;
	return 1;
}

/* --------------------------------- kayıpsız RLE anı görsel arşivi (silmesiz) */

typedef struct arsiv_kare {
	uint64_t makine_ns;
	uint64_t halka_no;
	int32_t w;
	int32_t h;
	uint8_t *rle;
	size_t rle_boyut;
} arsiv_kare;

typedef struct goruntu_arsivi {
	arsiv_kare *ogeler;
	size_t sayi;
	size_t kapasite;
	uint8_t *gecici_bgra;
	size_t gecici_boyut;
} goruntu_arsivi;

static int goruntu_arsivi_baslat(goruntu_arsivi *a, int32_t w, int32_t h)
{
	memset(a, 0, sizeof(*a));
	a->gecici_boyut = (size_t)w * (size_t)h * 4u;
	a->gecici_bgra = (uint8_t *)calloc(a->gecici_boyut, 1u);
	return (a->gecici_bgra != NULL) ? 0 : -1;
}

static void goruntu_arsivi_yoket(goruntu_arsivi *a)
{
	size_t i;

	if (a == NULL) return;
	for (i = 0; i < a->sayi; i++) {
		free(a->ogeler[i].rle);
	}
	free(a->ogeler);
	free(a->gecici_bgra);
	memset(a, 0, sizeof(*a));
}

static void goruntu_arsivi_ekle(goruntu_arsivi *a,
				uint64_t makine_ns,
				uint64_t halka_no,
				const echo_kare *kare)
{
	size_t n_px;
	size_t max_bayt;
	uint8_t *buf;
	size_t out = 0u;
	size_t i = 0u;

	if (a == NULL || kare == NULL || kare->piksel == NULL) return;
	n_px = (size_t)kare->genislik * (size_t)kare->yukseklik;
	if (n_px == 0u) return;

	max_bayt = n_px * 4u;
	buf = (uint8_t *)malloc(max_bayt);
	if (buf == NULL) return;

	while (i < n_px) {
		uint8_t r = kare->piksel[i * 3u + 0u];
		uint8_t g = kare->piksel[i * 3u + 1u];
		uint8_t b = kare->piksel[i * 3u + 2u];
		size_t run = 1u;
		while (i + run < n_px && run < 255u &&
		       kare->piksel[(i + run) * 3u + 0u] == r &&
		       kare->piksel[(i + run) * 3u + 1u] == g &&
		       kare->piksel[(i + run) * 3u + 2u] == b) {
			run++;
		}
		buf[out++] = (uint8_t)run;
		buf[out++] = r;
		buf[out++] = g;
		buf[out++] = b;
		i += run;
	}

	{
		uint8_t *sikis = (uint8_t *)realloc(buf, out > 0u ? out : 1u);
		if (sikis != NULL) buf = sikis;
	}

	if (a->sayi == a->kapasite) {
		size_t yeni_kap = (a->kapasite == 0u) ? 16u : a->kapasite * 2u;
		arsiv_kare *yeni = (arsiv_kare *)realloc(
			a->ogeler, yeni_kap * sizeof(arsiv_kare));
		if (yeni == NULL) {
			free(buf);
			return;
		}
		a->ogeler = yeni;
		a->kapasite = yeni_kap;
	}
	a->ogeler[a->sayi].makine_ns = makine_ns;
	a->ogeler[a->sayi].halka_no = halka_no;
	a->ogeler[a->sayi].w = kare->genislik;
	a->ogeler[a->sayi].h = kare->yukseklik;
	a->ogeler[a->sayi].rle = buf;
	a->ogeler[a->sayi].rle_boyut = out;
	a->sayi++;
}

static int goruntu_arsivi_ac_bgra(const goruntu_arsivi *a,
				  uint64_t makine_ns,
				  uint64_t halka_no,
				  uint8_t *hedef_bgra,
				  int32_t w,
				  int32_t h)
{
	size_t i;
	const arsiv_kare *bul = NULL;

	if (a == NULL || hedef_bgra == NULL) return 0;

	/* Önce Makine zamanı ile ara (dallanma/karıştırma sonrası bile kesin eşleşir) */
	if (makine_ns != 0ULL) {
		for (i = a->sayi; i > 0u; i--) {
			if (a->ogeler[i - 1u].makine_ns == makine_ns &&
			    a->ogeler[i - 1u].w == w && a->ogeler[i - 1u].h == h) {
				bul = &a->ogeler[i - 1u];
				break;
			}
		}
	}
	if (bul == NULL && halka_no != 0ULL) {
		for (i = a->sayi; i > 0u; i--) {
			if (a->ogeler[i - 1u].halka_no == halka_no &&
			    a->ogeler[i - 1u].w == w && a->ogeler[i - 1u].h == h) {
				bul = &a->ogeler[i - 1u];
				break;
			}
		}
	}
	if (bul == NULL) return 0;

	{
		size_t pos = 0u;
		size_t px = 0u;
		size_t top_px = (size_t)w * (size_t)h;
		while (pos + 4u <= bul->rle_boyut && px < top_px) {
			uint8_t run = bul->rle[pos++];
			uint8_t r = bul->rle[pos++];
			uint8_t g = bul->rle[pos++];
			uint8_t b = bul->rle[pos++];
			size_t k;
			for (k = 0; k < (size_t)run && px < top_px; k++, px++) {
				hedef_bgra[px * 4u + 0u] = b;
				hedef_bgra[px * 4u + 1u] = g;
				hedef_bgra[px * 4u + 2u] = r;
				hedef_bgra[px * 4u + 3u] = 255u;
			}
		}
	}
	return 1;
}

static void rgb24_to_bgra32(const echo_kare *k, uint8_t *bgra)
{
	size_t n;
	size_t i;

	if (k == NULL || k->piksel == NULL || bgra == NULL) return;
	n = (size_t)k->genislik * (size_t)k->yukseklik;
	for (i = 0; i < n; i++) {
		bgra[i * 4u + 0u] = k->piksel[i * 3u + 2u];
		bgra[i * 4u + 1u] = k->piksel[i * 3u + 1u];
		bgra[i * 4u + 2u] = k->piksel[i * 3u + 0u];
		bgra[i * 4u + 3u] = 255u;
	}
}

/* --------------------------------- tamponlu Göz / Komut / El okuyucuları */

typedef struct akis_okuyucu {
	int fd;
	int acik;
	int eof;
	int veri_geldi;
	char *tampon;
	size_t kapasite;
	size_t bas;
	size_t son;
} akis_okuyucu;

static int akis_okuyucu_baslat(akis_okuyucu *ok, int fd, size_t kap)
{
	memset(ok, 0, sizeof(*ok));
	ok->fd = fd;
	ok->acik = (fd >= 0) ? 1 : 0;
	ok->eof = (fd >= 0) ? 0 : 1;
	if (fd >= 0) {
		int fl;
		ok->tampon = (char *)malloc(kap);
		if (ok->tampon == NULL) return -1;
		ok->kapasite = kap;
		fl = fcntl(fd, F_GETFL, 0);
		if (fl >= 0) (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
	}
	return 0;
}

static void akis_okuyucu_yoket(akis_okuyucu *ok)
{
	free(ok->tampon);
	memset(ok, 0, sizeof(*ok));
}

static int akis_okuyucu_satir_al(akis_okuyucu *ok, char *cikti, size_t boyut)
{
	if (!ok->acik) return -1;
	while (1) {
		size_t mevcut = ok->son - ok->bas;
		if (mevcut > 0u) {
			char *nl = (char *)memchr(ok->tampon + ok->bas, '\n', mevcut);
			if (nl != NULL) {
				size_t len = (size_t)(nl - (ok->tampon + ok->bas));
				size_t kopya = (len < boyut - 1u) ? len : (boyut - 1u);
				memcpy(cikti, ok->tampon + ok->bas, kopya);
				cikti[kopya] = '\0';
				ok->bas += len + 1u;
				if (ok->bas == ok->son) {
					ok->bas = 0u;
					ok->son = 0u;
				}
				ok->veri_geldi = 1;
				return 1;
			}
			if (ok->eof) {
				size_t kopya = (mevcut < boyut - 1u) ? mevcut : (boyut - 1u);
				memcpy(cikti, ok->tampon + ok->bas, kopya);
				cikti[kopya] = '\0';
				ok->bas = 0u;
				ok->son = 0u;
				ok->veri_geldi = 1;
				return 1;
			}
			if (ok->bas > 0u) {
				memmove(ok->tampon, ok->tampon + ok->bas, mevcut);
				ok->bas = 0u;
				ok->son = mevcut;
			}
			if (ok->son >= ok->kapasite - 1u) {
				size_t kopya = (ok->son < boyut - 1u) ? ok->son : (boyut - 1u);
				memcpy(cikti, ok->tampon, kopya);
				cikti[kopya] = '\0';
				ok->bas = 0u;
				ok->son = 0u;
				ok->veri_geldi = 1;
				return 1;
			}
		} else if (ok->eof) {
			return -1;
		}
		{
			ssize_t n = read(ok->fd, ok->tampon + ok->son,
					 ok->kapasite - 1u - ok->son);
			if (n > 0) {
				ok->son += (size_t)n;
				ok->veri_geldi = 1;
				continue;
			}
			if (n == 0) {
				ok->eof = 1;
				continue;
			}
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
				return 0;
			}
			ok->eof = 1;
			continue;
		}
	}
}

/* Gerçek zamanlı El olay kuyruğu */
typedef struct damgali_el {
	echo_el_olayi olay;
	echo_zaman zaman;
} damgali_el;

typedef struct el_kuyrugu {
	pthread_mutex_t kilit;
	damgali_el *ogeler;
	size_t sayi;
	size_t kapasite;
} el_kuyrugu;

static int el_kuyrugu_baslat(el_kuyrugu *k)
{
	memset(k, 0, sizeof(*k));
	return pthread_mutex_init(&k->kilit, NULL);
}

static void el_kuyrugu_yoket(el_kuyrugu *k)
{
	free(k->ogeler);
	pthread_mutex_destroy(&k->kilit);
	memset(k, 0, sizeof(*k));
}

static void el_kuyrugu_ekle(el_kuyrugu *k, const echo_el_olayi *olay, const echo_zaman *z)
{
	pthread_mutex_lock(&k->kilit);
	if (k->sayi == k->kapasite) {
		size_t yeni_kap = (k->kapasite == 0u) ? 64u : k->kapasite * 2u;
		damgali_el *yeni = (damgali_el *)realloc(
			k->ogeler, yeni_kap * sizeof(damgali_el));
		if (yeni == NULL) {
			pthread_mutex_unlock(&k->kilit);
			return;
		}
		k->ogeler = yeni;
		k->kapasite = yeni_kap;
	}
	k->ogeler[k->sayi].olay = *olay;
	k->ogeler[k->sayi].zaman = *z;
	k->sayi++;
	pthread_mutex_unlock(&k->kilit);
}

static size_t el_kuyrugu_cek(el_kuyrugu *k, damgali_el **cikti)
{
	size_t n;

	pthread_mutex_lock(&k->kilit);
	*cikti = k->ogeler;
	n = k->sayi;
	k->ogeler = NULL;
	k->sayi = 0u;
	k->kapasite = 0u;
	pthread_mutex_unlock(&k->kilit);
	return n;
}

typedef struct el_kanal_bg {
	int el_fd;
	el_kuyrugu *kuyruk;
	atomic_int *goz_bitti;
} el_kanal_bg;

static void *el_kanal_ip(void *arg)
{
	el_kanal_bg *bg = (el_kanal_bg *)arg;
	akis_okuyucu ok;
	char satir[512];

	if (akis_okuyucu_baslat(&ok, bg->el_fd, 4096u) != 0) {
		return NULL;
	}
	while (!atomic_load(&g_karar_durdur)) {
		int r;
		struct pollfd pfd;
		int pr;

		while ((r = akis_okuyucu_satir_al(&ok, satir, sizeof(satir))) == 1) {
			echo_el_olayi olay;
			if (echo_el_satir_ayristir(satir, &olay) == 1) {
				echo_zaman ez = echo_zaman_simdi();
				el_kuyrugu_ekle(bg->kuyruk, &olay, &ez);
			}
		}
		if (r < 0) {
			if (ok.veri_geldi || atomic_load(bg->goz_bitti)) break;
			ok.eof = 0;
			kisa_bekle_ms(10);
			continue;
		}
		if (atomic_load(bg->goz_bitti) && ok.eof) break;

		pfd.fd = ok.fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = poll(&pfd, 1, 20);
		if (pr < 0) {
			if (errno == EINTR) continue;
			break;
		}
		if (pr == 0 && atomic_load(bg->goz_bitti)) break;
	}
	akis_okuyucu_yoket(&ok);
	return NULL;
}

static void tepki_yaz_dosya(void *baglam, echo_kanal_turu hedef_kanal, const char *satir)
{
	FILE *f = (FILE *)baglam;
	(void)hedef_kanal;
	if (f != NULL && satir != NULL) {
		fprintf(f, "%s\n", satir);
		fflush(f);
	}
}

/* ------------------------------------------- Cairo görsel çizim yardımcıları */

static void kirp_baslat(cairo_t *cr, double x, double y, double w, double h)
{
	cairo_save(cr);
	cairo_rectangle(cr, x, y, w, h);
	cairo_clip(cr);
}

static void yuvarlak_kutu(cairo_t *cr, double x, double y, double w, double h, double r)
{
	const double pi = 3.14159265358979323846;
	cairo_new_sub_path(cr);
	cairo_arc(cr, x + w - r, y + r, r, -pi / 2.0, 0.0);
	cairo_arc(cr, x + w - r, y + h - r, r, 0.0, pi / 2.0);
	cairo_arc(cr, x + r, y + h - r, r, pi / 2.0, pi);
	cairo_arc(cr, x + r, y + r, r, pi, 3.0 * pi / 2.0);
	cairo_close_path(cr);
}

static void durum_rengi(echo_karar_durumu durum, double *r, double *g, double *b)
{
	switch (durum) {
	case ECHO_KARAR_HATIRLANAN_YOL:
		*r = 0.18; *g = 0.92; *b = 0.56;
		break;
	case ECHO_KARAR_KOPUS:
		*r = 1.00; *g = 0.58; *b = 0.18;
		break;
	case ECHO_KARAR_ENKAZDAN_DENEME:
		*r = 0.86; *g = 0.44; *b = 0.98;
		break;
	case ECHO_KARAR_YENI_DAL:
		*r = 0.34; *g = 0.72; *b = 1.00;
		break;
	case ECHO_KARAR_COKLU_DAL_KARISTIRMA:
		*r = 1.00; *g = 0.84; *b = 0.24;
		break;
	default: /* Keşif */
		*r = 0.26; *g = 0.80; *b = 0.96;
		break;
	}
}

static const char *koken_etiketi(echo_aday_kokeni k)
{
	switch (k) {
	case ECHO_ADAY_HATIRLANAN_YOL: return "Hatırlanan";
	case ECHO_ADAY_ENKAZDAN:       return "Enkaz";
	case ECHO_ADAY_KOPUS_TURU:     return "Kopuş";
	default:                       return "Keşif";
	}
}

static void bgra_kutuya_ciz(cairo_t *cr,
			    const uint8_t *bgra,
			    int32_t ekran_g,
			    int32_t ekran_y,
			    double x,
			    double y,
			    double w,
			    double h,
			    const echo_algi_paketi *pkt_opsiyonel,
			    int hedef_var,
			    int32_t hedef_x,
			    int32_t hedef_y)
{
	cairo_surface_t *sf;
	double sx, sy, s, dx, dy, cw, ch;

	cairo_set_source_rgb(cr, 0.04, 0.06, 0.09);
	cairo_rectangle(cr, x, y, w, h);
	cairo_fill(cr);

	if (bgra == NULL || ekran_g <= 0 || ekran_y <= 0) {
		return;
	}

	sx = w / (double)ekran_g;
	sy = h / (double)ekran_y;
	s = (sx < sy) ? sx : sy;
	cw = (double)ekran_g * s;
	ch = (double)ekran_y * s;
	dx = x + (w - cw) / 2.0;
	dy = y + (h - ch) / 2.0;

	sf = cairo_image_surface_create_for_data(
		(unsigned char *)(uintptr_t)bgra,
		CAIRO_FORMAT_ARGB32, ekran_g, ekran_y, ekran_g * 4);
	if (sf == NULL) return;

	kirp_baslat(cr, dx, dy, cw, ch);
	cairo_translate(cr, dx, dy);
	cairo_scale(cr, s, s);
	cairo_set_source_surface(cr, sf, 0.0, 0.0);
	cairo_paint(cr);

	if (pkt_opsiyonel != NULL) {
		size_t i;
		cairo_set_line_width(cr, 3.5);
		cairo_set_source_rgba(cr, 1.0, 0.84, 0.16, 0.90);
		for (i = 0; i < pkt_opsiyonel->degisen_parca_sayisi; i++) {
			const echo_degisen_parca *dp = &pkt_opsiyonel->degisen_parcalar[i];
			cairo_rectangle(cr, (double)dp->x, (double)dp->y,
					(double)dp->genislik, (double)dp->yukseklik);
			cairo_stroke(cr);
		}
	}

	if (hedef_var) {
		cairo_set_line_width(cr, 5.0);
		cairo_set_source_rgba(cr, 1.0, 0.28, 0.24, 0.95);
		cairo_arc(cr, (double)hedef_x, (double)hedef_y, 26.0, 0.0, 6.2831853);
		cairo_stroke(cr);
		cairo_move_to(cr, (double)hedef_x - 36.0, (double)hedef_y);
		cairo_line_to(cr, (double)hedef_x + 36.0, (double)hedef_y);
		cairo_move_to(cr, (double)hedef_x, (double)hedef_y - 36.0);
		cairo_line_to(cr, (double)hedef_x, (double)hedef_y + 36.0);
		cairo_stroke(cr);
	}

	cairo_restore(cr);
	cairo_surface_destroy(sf);

	cairo_set_line_width(cr, 1.0);
	cairo_set_source_rgb(cr, 0.28, 0.38, 0.50);
	cairo_rectangle(cr, dx, dy, cw, ch);
	cairo_stroke(cr);
}

static const echo_zincir_halkasi *halka_bul_no(const echo_parca2_motor *p2, uint64_t halka_no)
{
	size_t zi, hi;

	if (p2 == NULL || halka_no == 0ULL) return NULL;
	for (zi = 0; zi < p2->zincir_sayisi; zi++) {
		const echo_deneyim_zinciri *z = &p2->zincirler[zi];
		for (hi = 0; hi < z->halka_sayisi; hi++) {
			if (z->halkalar[hi].halka_no == halka_no) {
				return &z->halkalar[hi];
			}
		}
	}
	return NULL;
}

/* Belirli bir hareket halkasından hemen önceki gözlemi bulur (görsel kaynak için) */
static const echo_zincir_halkasi *onceki_gozlem_bul(const echo_parca2_motor *p2,
						    uint64_t halka_no)
{
	size_t ti;

	if (p2 == NULL || halka_no == 0ULL) return NULL;
	for (ti = 0; ti < p2->zaman_cizgisi_sayisi; ti++) {
		if (p2->zaman_cizgisi[ti].halka_no == halka_no) {
			size_t k;
			for (k = ti; k > 0u; k--) {
				const echo_zaman_cizgisi_girdisi *g = &p2->zaman_cizgisi[k - 1u];
				if (g->tur == ECHO_HALKA_GOZLEM &&
				    g->zincir_indisi < p2->zincir_sayisi &&
				    g->halka_indisi < p2->zincirler[g->zincir_indisi].halka_sayisi) {
					return &p2->zincirler[g->zincir_indisi].halkalar[g->halka_indisi];
				}
			}
			break;
		}
	}
	return NULL;
}

/* ------------------------------------------- ana canlı karar tuvali çizimi */

typedef struct son_karar_ozet {
	uint64_t karar_no;
	uint64_t dal_no;
	echo_karar_durumu durum;
	char hareket_metin[96];
} son_karar_ozet;

static void karar_ekrani_ciz(cairo_t *cr,
			     double pw,
			     double ph,
			     int32_t ekran_g,
			     int32_t ekran_y,
			     const uint8_t *canli_bgra,
			     const goruntu_arsivi *arsiv,
			     const echo_parca3_motor *p3,
			     const echo_algi_paketi *son_pkt,
			     int son_hareket_var,
			     const echo_el_olayi *son_hareket,
			     int hedef_var,
			     int32_t hedef_x,
			     int32_t hedef_y,
			     const son_karar_ozet *son_kararlar,
			     size_t son_karar_sayisi,
			     int ayrinti_acik)
{
	const echo_dal *aktif = echo_parca3_aktif_dal_salt(p3);
	const echo_karar_kaydi *son_k = echo_parca3_son_karar(p3);
	echo_zaman simdi = (son_k != NULL) ? son_k->zaman : echo_zaman_simdi();
	double dr = 0.26, dg = 0.78, db = 0.96;
	char satir[320];

	double ust_h = 64.0;
	double orta_y = ust_h + 6.0;
	double orta_h = 446.0;
	double sol_x = 16.0;
	double sol_w = 668.0;
	double sag_x = sol_x + sol_w + 12.0;
	double sag_w = pw - sag_x - 16.0;

	double alt_y = orta_y + orta_h + 10.0;
	double alt_h = ph - alt_y - 30.0;

	if (son_k != NULL) {
		durum_rengi(son_k->durum, &dr, &dg, &db);
	}

	/* Koyu arka plan */
	cairo_set_source_rgb(cr, 0.045, 0.065, 0.095);
	cairo_rectangle(cr, 0.0, 0.0, pw, ph);
	cairo_fill(cr);

	/* Karar durumuna göre renklenen dış çerçeve */
	cairo_set_line_width(cr, 2.4);
	cairo_set_source_rgb(cr, dr, dg, db);
	cairo_rectangle(cr, 2.0, 2.0, pw - 4.0, ph - 4.0);
	cairo_stroke(cr);

	/* ============================ ÜST BAŞLIK ============================ */
	kirp_baslat(cr, 14.0, 4.0, pw - 28.0, ust_h);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 16.0);
	cairo_set_source_rgb(cr, 0.92, 0.96, 1.0);
	cairo_move_to(cr, 18.0, 26.0);
	cairo_show_text(cr, "echo Parça 3 — Karar, Kopuş ve Sınırsız Dallanma Çekirdeği");

	/* Sağ üst Aktif dal rozeti */
	if (aktif != NULL) {
		double rx = pw - 420.0;
		yuvarlak_kutu(cr, rx, 8.0, 400.0, 26.0, 6.0);
		cairo_set_source_rgba(cr, dr, dg, db, 0.18);
		cairo_fill_preserve(cr);
		cairo_set_line_width(cr, 1.2);
		cairo_set_source_rgb(cr, dr, dg, db);
		cairo_stroke(cr);

		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(cr, 12.0);
		cairo_set_source_rgb(cr, 0.96, 0.98, 1.0);
		snprintf(satir, sizeof(satir), "Aktif dal: Dal #%llu — %s",
			 (unsigned long long)aktif->dal_no, aktif->ad);
		kirp_baslat(cr, rx + 8.0, 8.0, 384.0, 26.0);
		cairo_move_to(cr, rx + 10.0, 25.0);
		cairo_show_text(cr, satir);
		cairo_restore(cr);
	}

	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 12.0);
	cairo_set_source_rgb(cr, 0.78, 0.86, 0.94);
	snprintf(satir, sizeof(satir),
		 "İnsan zamanı: %s   |   Makine zamanı: %llu ns   |   Toplam dal: %zu (silme yok)",
		 simdi.insan_zamani,
		 (unsigned long long)simdi.makine_ns,
		 p3->dal_sayisi);
	cairo_move_to(cr, 18.0, 50.0);
	cairo_show_text(cr, satir);
	cairo_restore(cr);

	/* =================== SOL KUTU: CANLI EKRAN + HAREKET =================== */
	yuvarlak_kutu(cr, sol_x, orta_y, sol_w, orta_h, 8.0);
	cairo_set_source_rgb(cr, 0.075, 0.105, 0.150);
	cairo_fill_preserve(cr);
	cairo_set_line_width(cr, 1.2);
	cairo_set_source_rgb(cr, 0.24, 0.44, 0.64);
	cairo_stroke(cr);

	kirp_baslat(cr, sol_x + 8.0, orta_y + 4.0, sol_w - 16.0, orta_h - 8.0);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 13.0);
	cairo_set_source_rgb(cr, 0.62, 0.86, 1.0);
	cairo_move_to(cr, sol_x + 12.0, orta_y + 23.0);
	cairo_show_text(cr, "CANLI EKRAN VE YAPILAN HAREKET");

	/* Canlı ekran görüntüsü */
	{
		double ex = sol_x + 12.0;
		double ey = orta_y + 32.0;
		double ew = sol_w - 24.0;
		double eh = 352.0;
		bgra_kutuya_ciz(cr, canli_bgra, ekran_g, ekran_y,
				ex, ey, ew, eh, son_pkt,
				hedef_var, hedef_x, hedef_y);
	}

	/* Sol alt bilgi şeridi: Yapılan / seçilen hareket ve akış */
	{
		double by = orta_y + 406.0;
		char hmetin[96];

		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(cr, 13.0);
		cairo_set_source_rgb(cr, 1.0, 0.86, 0.36);
		if (son_k != NULL && son_k->hareket_secildi) {
			echo_el_olay_metin(&son_k->secilen_hareket, hmetin, sizeof(hmetin));
			snprintf(satir, sizeof(satir), "Seçilen hareket: %s", hmetin);
		} else if (son_hareket_var && son_hareket != NULL) {
			echo_el_olay_metin(son_hareket, hmetin, sizeof(hmetin));
			snprintf(satir, sizeof(satir), "Son el hareketi: %s", hmetin);
		} else {
			snprintf(satir, sizeof(satir), "Seçilen hareket: Göz akışı bekleniyor...");
		}
		cairo_move_to(cr, sol_x + 12.0, by);
		cairo_show_text(cr, satir);

		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
		cairo_set_font_size(cr, 11.0);
		cairo_set_source_rgb(cr, 0.64, 0.76, 0.88);
		snprintf(satir, sizeof(satir), "Akış: %s",
			 (p3->akis_modu == ECHO_AKIS_SERBEST)
				 ? "Serbest mod (her parça kendi başına akış olabilir)"
				 : "Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> Sinaps -> El");
		cairo_move_to(cr, sol_x + 12.0, by + 22.0);
		cairo_show_text(cr, satir);
	}
	cairo_restore(cr);

	/* =================== SAĞ KUTU: KARAR ÇEKİRDEĞİ =================== */
	yuvarlak_kutu(cr, sag_x, orta_y, sag_w, orta_h, 8.0);
	cairo_set_source_rgb(cr, 0.075, 0.105, 0.150);
	cairo_fill_preserve(cr);
	cairo_set_line_width(cr, 1.8);
	cairo_set_source_rgb(cr, dr, dg, db);
	cairo_stroke(cr);

	kirp_baslat(cr, sag_x + 10.0, orta_y + 6.0, sag_w - 20.0, orta_h - 12.0);

	/* Karar durumu vurgulu şerit */
	{
		double bx = sag_x + 12.0;
		double by = orta_y + 12.0;
		double bw = sag_w - 24.0;
		double bh = 38.0;

		yuvarlak_kutu(cr, bx, by, bw, bh, 6.0);
		cairo_set_source_rgba(cr, dr, dg, db, 0.22);
		cairo_fill_preserve(cr);
		cairo_set_line_width(cr, 1.6);
		cairo_set_source_rgb(cr, dr, dg, db);
		cairo_stroke(cr);

		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(cr, 15.0);
		cairo_set_source_rgb(cr, dr, dg, db);
		snprintf(satir, sizeof(satir), "Karar durumu: %s",
			 (son_k != NULL) ? echo_parca3_karar_durumu_adi(son_k->durum)
					 : "Bekleniyor");
		cairo_move_to(cr, bx + 12.0, by + 25.0);
		cairo_show_text(cr, satir);
	}

	/* Karar ayrıntı alanı */
	{
		double lx = sag_x + 14.0;
		double y_im = orta_y + 72.0;
		char hmetin[96];

		if (son_k == NULL) {
			cairo_select_font_face(cr, "DejaVu Sans",
					       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
			cairo_set_font_size(cr, 13.0);
			cairo_set_source_rgb(cr, 0.78, 0.86, 0.94);
			cairo_move_to(cr, lx, y_im);
			cairo_show_text(cr, "İlk gözlem paketi ve karar adımı bekleniyor...");
		} else {
			cairo_select_font_face(cr, "DejaVu Sans",
					       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
			cairo_set_font_size(cr, 13.5);
			cairo_set_source_rgb(cr, 1.0, 0.88, 0.42);
			if (son_k->hareket_secildi) {
				echo_el_olay_metin(&son_k->secilen_hareket, hmetin, sizeof(hmetin));
				snprintf(satir, sizeof(satir),
					 "Seçilen hareket: %s  (%%%.1f)",
					 hmetin, son_k->secilen_olasilik * 100.0);
			} else {
				snprintf(satir, sizeof(satir),
					 "Seçilen hareket: Dal ağacı işlemi");
			}
			cairo_move_to(cr, lx, y_im);
			cairo_show_text(cr, satir);
			y_im += 22.0;

			/* Aktif dal satırı */
			cairo_select_font_face(cr, "DejaVu Sans",
					       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
			cairo_set_font_size(cr, 12.0);
			cairo_set_source_rgb(cr, 0.84, 0.92, 0.98);
			if (aktif != NULL) {
				snprintf(satir, sizeof(satir),
					 "Aktif dal: Dal #%llu (%s) | %zu zincir, %zu halka",
					 (unsigned long long)aktif->dal_no,
					 aktif->ad,
					 aktif->bellek.zincir_sayisi,
					 aktif->bellek.zaman_cizgisi_sayisi);
				cairo_move_to(cr, lx, y_im);
				cairo_show_text(cr, satir);
				y_im += 20.0;
			}

			/* Kaynak açıklaması */
			cairo_set_source_rgb(cr, dr, dg, db);
			snprintf(satir, sizeof(satir), "%s", son_k->aciklama);
			cairo_move_to(cr, lx, y_im);
			cairo_show_text(cr, satir);
			y_im += 20.0;

			/* Sayısal ritim özeti (ayrıntı veya kopuşta) */
			if (ayrinti_acik || son_k->anlik_ardisik_bos_adim > 0ULL ||
			    son_k->durum == ECHO_KARAR_KOPUS ||
			    son_k->durum == ECHO_KARAR_ENKAZDAN_DENEME) {
				cairo_set_source_rgb(cr, 0.72, 0.84, 0.94);
				snprintf(satir, sizeof(satir),
					 "Durgunluk ritmi: %llu ardışık boş adım | Geçmiş ort: %.2f | Kopuş ihtimali: %%%.1f",
					 (unsigned long long)son_k->anlik_ardisik_bos_adim,
					 son_k->gecmis_ortalama_bos_adim,
					 son_k->goreli_kopma_olasiligi * 100.0);
				cairo_move_to(cr, lx, y_im);
				cairo_show_text(cr, satir);
				y_im += 20.0;
			}

			/* Uyanan zincir veya enkaz görsel önizlemesi (varsa) */
			if (aktif != NULL &&
			    (son_k->durum == ECHO_KARAR_HATIRLANAN_YOL ||
			     son_k->durum == ECHO_KARAR_ENKAZDAN_DENEME) &&
			    son_k->kaynak_halka_no > 0ULL) {
				const echo_zincir_halkasi *kaynak_g =
					onceki_gozlem_bul(&aktif->bellek, son_k->kaynak_halka_no);
				const echo_zincir_halkasi *sonuc_g =
					halka_bul_no(&aktif->bellek, son_k->sonuc_halka_no);
				double th = 112.0;
				double tw = (sag_w - 44.0) / 2.0;
				double ty = y_im + 16.0;

				cairo_select_font_face(cr, "DejaVu Sans",
						       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
				cairo_set_font_size(cr, 11.0);
				cairo_set_source_rgb(cr, 0.62, 0.88, 1.0);
				cairo_move_to(cr, lx, y_im + 11.0);
				cairo_show_text(cr,
					(son_k->durum == ECHO_KARAR_HATIRLANAN_YOL)
						? "UYANAN ZİNCİRDEKİ AN"
						: "ENKAZIN GELDİĞİ ESKİ AN");

				if (kaynak_g != NULL &&
				    goruntu_arsivi_ac_bgra(arsiv,
							   kaynak_g->zaman.makine_ns,
							   kaynak_g->halka_no,
							   arsiv->gecici_bgra,
							   ekran_g, ekran_y)) {
					bgra_kutuya_ciz(cr, arsiv->gecici_bgra,
							ekran_g, ekran_y,
							lx, ty, tw, th,
							NULL, 0, 0, 0);
				} else {
					cairo_set_source_rgb(cr, 0.05, 0.07, 0.11);
					cairo_rectangle(cr, lx, ty, tw, th);
					cairo_fill(cr);
				}

				cairo_set_source_rgb(cr, 0.36, 0.96, 0.66);
				cairo_move_to(cr, lx + tw + 14.0, y_im + 11.0);
				cairo_show_text(cr, "SONRASINDA NE OLMUŞTU?");

				if (sonuc_g != NULL &&
				    goruntu_arsivi_ac_bgra(arsiv,
							   sonuc_g->zaman.makine_ns,
							   sonuc_g->halka_no,
							   arsiv->gecici_bgra,
							   ekran_g, ekran_y)) {
					bgra_kutuya_ciz(cr, arsiv->gecici_bgra,
							ekran_g, ekran_y,
							lx + tw + 14.0, ty, tw, th,
							NULL, 0, 0, 0);
				} else {
					cairo_set_source_rgb(cr, 0.05, 0.07, 0.11);
					cairo_rectangle(cr, lx + tw + 14.0, ty, tw, th);
					cairo_fill(cr);
				}
				y_im = ty + th + 18.0;
			} else if (son_k->durum == ECHO_KARAR_COKLU_DAL_KARISTIRMA &&
				   son_k->ilgili_dal_sayisi > 0u) {
				size_t di;
				double px = lx;
				double py = y_im + 6.0;
				cairo_select_font_face(cr, "DejaVu Sans",
						       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
				cairo_set_font_size(cr, 11.5);
				cairo_set_source_rgb(cr, 1.0, 0.88, 0.38);
				cairo_move_to(cr, lx, y_im);
				cairo_show_text(cr, "Harmanlanan kaynak dallar (tümü korunuyor):");
				y_im += 12.0;
				for (di = 0; di < son_k->ilgili_dal_sayisi; di++) {
					if (px + 82.0 > sag_x + sag_w - 16.0) {
						px = lx;
						py += 30.0;
					}
					yuvarlak_kutu(cr, px, py, 76.0, 24.0, 5.0);
					cairo_set_source_rgba(cr, 1.0, 0.84, 0.24, 0.20);
					cairo_fill_preserve(cr);
					cairo_set_line_width(cr, 1.0);
					cairo_set_source_rgb(cr, 1.0, 0.84, 0.24);
					cairo_stroke(cr);
					snprintf(satir, sizeof(satir), "Dal #%llu",
						 (unsigned long long)son_k->ilgili_dal_nolari[di]);
					cairo_set_source_rgb(cr, 0.98, 0.96, 0.88);
					cairo_move_to(cr, px + 10.0, py + 16.0);
					cairo_show_text(cr, satir);
					px += 84.0;
				}
				y_im = py + 40.0;
			}

			/* Aday olasılık dağılımı çubukları */
			if (son_k->aday_sayisi > 0u && son_k->adaylar != NULL &&
			    y_im + 40.0 < orta_y + orta_h - 10.0) {
				size_t ai;
				size_t maks_goster = 5u;
				double cubuk_w = sag_w - 30.0;

				cairo_select_font_face(cr, "DejaVu Sans",
						       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
				cairo_set_font_size(cr, 11.5);
				cairo_set_source_rgb(cr, 0.70, 0.84, 0.96);
				snprintf(satir, sizeof(satir),
					 "Olasılıksal aday dağılımı (%zu aday; sıfıra kilitlenen yok):",
					 son_k->aday_sayisi);
				cairo_move_to(cr, lx, y_im);
				cairo_show_text(cr, satir);
				y_im += 10.0;

				for (ai = 0; ai < son_k->aday_sayisi && ai < maks_goster; ai++) {
					const echo_karar_adayi *a = &son_k->adaylar[ai];
					double dolgu_w;
					int secili = (son_k->hareket_secildi &&
						      a->hareket.tur == son_k->secilen_hareket.tur &&
						      a->hareket.a == son_k->secilen_hareket.a &&
						      a->hareket.b == son_k->secilen_hareket.b &&
						      a->hareket.buton == son_k->secilen_hareket.buton);

					if (y_im + 24.0 > orta_y + orta_h - 8.0) break;

					/* Arka plan çubuğu */
					yuvarlak_kutu(cr, lx, y_im, cubuk_w, 22.0, 4.0);
					cairo_set_source_rgb(cr, 0.11, 0.15, 0.21);
					cairo_fill(cr);

					dolgu_w = cubuk_w * a->secim_olasiligi;
					if (dolgu_w < 4.0) dolgu_w = 4.0;
					yuvarlak_kutu(cr, lx, y_im, dolgu_w, 22.0, 4.0);
					if (secili) {
						cairo_set_source_rgba(cr, dr, dg, db, 0.55);
					} else if (a->koken == ECHO_ADAY_HATIRLANAN_YOL) {
						cairo_set_source_rgba(cr, 0.18, 0.82, 0.52, 0.35);
					} else if (a->koken == ECHO_ADAY_ENKAZDAN) {
						cairo_set_source_rgba(cr, 0.80, 0.40, 0.94, 0.35);
					} else {
						cairo_set_source_rgba(cr, 0.34, 0.62, 0.86, 0.30);
					}
					cairo_fill(cr);

					if (secili) {
						yuvarlak_kutu(cr, lx, y_im, cubuk_w, 22.0, 4.0);
						cairo_set_line_width(cr, 1.2);
						cairo_set_source_rgb(cr, dr, dg, db);
						cairo_stroke(cr);
					}

					echo_el_olay_metin(&a->hareket, hmetin, sizeof(hmetin));
					cairo_select_font_face(cr, "DejaVu Sans",
							       CAIRO_FONT_SLANT_NORMAL,
							       secili ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
					cairo_set_font_size(cr, 11.0);
					cairo_set_source_rgb(cr, 0.95, 0.97, 1.0);
					snprintf(satir, sizeof(satir),
						 "%s[%s] %s  —  %%%.1f",
						 secili ? "► " : "  ",
						 koken_etiketi(a->koken),
						 hmetin,
						 a->secim_olasiligi * 100.0);
					cairo_move_to(cr, lx + 6.0, y_im + 15.0);
					cairo_show_text(cr, satir);
					y_im += 26.0;
				}
			}
		}
	}
	cairo_restore(cr);

	/* =================== ALT SOL: CANLI DAL AĞACI =================== */
	yuvarlak_kutu(cr, sol_x, alt_y, sol_w, alt_h, 8.0);
	cairo_set_source_rgb(cr, 0.075, 0.105, 0.150);
	cairo_fill_preserve(cr);
	cairo_set_line_width(cr, 1.2);
	cairo_set_source_rgb(cr, 0.28, 0.50, 0.72);
	cairo_stroke(cr);

	kirp_baslat(cr, sol_x + 8.0, alt_y + 4.0, sol_w - 16.0, alt_h - 8.0);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 12.0);
	cairo_set_source_rgb(cr, 0.64, 0.86, 1.0);
	snprintf(satir, sizeof(satir),
		 "DAL AĞACI (%zu canlı dal — sınırsız N-yönlü dallanma ve karıştırma, silme yok)",
		 p3->dal_sayisi);
	cairo_move_to(cr, sol_x + 12.0, alt_y + 20.0);
	cairo_show_text(cr, satir);

	/* Dal düğümleri ve soy bağları */
	if (p3->dal_sayisi > 0u) {
		size_t goster_bas = (p3->dal_sayisi > 6u) ? (p3->dal_sayisi - 6u) : 0u;
		size_t goster_sayi = p3->dal_sayisi - goster_bas;
		double dugum_w = 96.0;
		double dugum_h = 64.0;
		double bosluk = 12.0;
		double bas_x = sol_x + 14.0;
		double bas_y = alt_y + 34.0;
		size_t di;

		/* Önce kaynak dal bağlantı yaylarını çiz */
		for (di = goster_bas; di < p3->dal_sayisi; di++) {
			const echo_dal *d = &p3->dallar[di];
			double hx = bas_x + (double)(di - goster_bas) * (dugum_w + bosluk) + dugum_w / 2.0;
			double hy = bas_y + dugum_h;
			size_t ki;

			for (ki = 0; ki < d->kaynak_dal_sayisi; ki++) {
				size_t k_indis = d->kaynak_dal_indisleri[ki];
				if (k_indis >= goster_bas && k_indis < p3->dal_sayisi) {
					double kx = bas_x + (double)(k_indis - goster_bas) * (dugum_w + bosluk) + dugum_w / 2.0;
					double ky = bas_y + dugum_h;
					double yay_y = ky + 14.0 + (double)(ki % 3u) * 8.0;

					cairo_set_line_width(cr, d->karistirma_dali ? 1.8 : 1.3);
					if (d->karistirma_dali) {
						cairo_set_source_rgba(cr, 1.0, 0.84, 0.24, 0.90);
					} else {
						cairo_set_source_rgba(cr, 0.38, 0.76, 1.0, 0.70);
					}
					cairo_move_to(cr, kx, ky);
					cairo_curve_to(cr, kx, yay_y + 12.0, hx, yay_y + 12.0, hx, hy);
					cairo_stroke(cr);
				}
			}
		}

		/* Sonra dal kartlarını çiz */
		for (di = goster_bas; di < p3->dal_sayisi; di++) {
			const echo_dal *d = &p3->dallar[di];
			double dx = bas_x + (double)(di - goster_bas) * (dugum_w + bosluk);
			int etkin = (di == p3->aktif_dal_indisi);

			yuvarlak_kutu(cr, dx, bas_y, dugum_w, dugum_h, 6.0);
			if (etkin) {
				cairo_set_source_rgba(cr, 0.18, 0.92, 0.56, 0.22);
			} else if (d->karistirma_dali) {
				cairo_set_source_rgba(cr, 1.0, 0.84, 0.24, 0.16);
			} else {
				cairo_set_source_rgb(cr, 0.11, 0.16, 0.23);
			}
			cairo_fill_preserve(cr);
			cairo_set_line_width(cr, etkin ? 2.0 : 1.0);
			if (etkin) {
				cairo_set_source_rgb(cr, 0.22, 0.96, 0.60);
			} else if (d->karistirma_dali) {
				cairo_set_source_rgb(cr, 1.0, 0.84, 0.24);
			} else {
				cairo_set_source_rgb(cr, 0.34, 0.52, 0.70);
			}
			cairo_stroke(cr);

			kirp_baslat(cr, dx + 4.0, bas_y + 2.0, dugum_w - 8.0, dugum_h - 4.0);
			cairo_select_font_face(cr, "DejaVu Sans",
					       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
			cairo_set_font_size(cr, 11.0);
			cairo_set_source_rgb(cr, 0.96, 0.98, 1.0);
			snprintf(satir, sizeof(satir), "Dal #%llu%s",
				 (unsigned long long)d->dal_no, etkin ? " *" : "");
			cairo_move_to(cr, dx + 6.0, bas_y + 17.0);
			cairo_show_text(cr, satir);

			cairo_select_font_face(cr, "DejaVu Sans",
					       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
			cairo_set_font_size(cr, 9.5);
			cairo_set_source_rgb(cr, 0.76, 0.86, 0.94);
			snprintf(satir, sizeof(satir), "%zu zn / %zu hl",
				 d->bellek.zincir_sayisi, d->bellek.zaman_cizgisi_sayisi);
			cairo_move_to(cr, dx + 6.0, bas_y + 34.0);
			cairo_show_text(cr, satir);

			if (d->karistirma_dali) {
				cairo_set_source_rgb(cr, 1.0, 0.86, 0.34);
				snprintf(satir, sizeof(satir), "%zu dal karışım",
					 d->kaynak_dal_sayisi);
			} else if (d->kaynak_dal_sayisi == 0u) {
				cairo_set_source_rgb(cr, 0.62, 0.84, 1.0);
				snprintf(satir, sizeof(satir), "Kök dal");
			} else {
				cairo_set_source_rgb(cr, 0.66, 0.84, 0.96);
				snprintf(satir, sizeof(satir), "Dal #%llu'den",
					 (unsigned long long)p3->dallar[d->kaynak_dal_indisleri[0]].dal_no);
			}
			cairo_move_to(cr, dx + 6.0, bas_y + 50.0);
			cairo_show_text(cr, satir);
			cairo_restore(cr);
		}
		(void)goster_sayi;
	}
	cairo_restore(cr);

	/* =================== ALT SAĞ: SON KARARLAR ŞERİDİ =================== */
	yuvarlak_kutu(cr, sag_x, alt_y, sag_w, alt_h, 8.0);
	cairo_set_source_rgb(cr, 0.075, 0.105, 0.150);
	cairo_fill_preserve(cr);
	cairo_set_line_width(cr, 1.2);
	cairo_set_source_rgb(cr, 0.28, 0.50, 0.72);
	cairo_stroke(cr);

	kirp_baslat(cr, sag_x + 8.0, alt_y + 4.0, sag_w - 16.0, alt_h - 8.0);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 12.0);
	cairo_set_source_rgb(cr, 0.64, 0.86, 1.0);
	cairo_move_to(cr, sag_x + 12.0, alt_y + 20.0);
	cairo_show_text(cr, "SON KARARLAR ŞERİDİ");

	if (son_karar_sayisi == 0u) {
		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
		cairo_set_font_size(cr, 11.5);
		cairo_set_source_rgb(cr, 0.70, 0.78, 0.86);
		cairo_move_to(cr, sag_x + 12.0, alt_y + 46.0);
		cairo_show_text(cr, "Henüz karar kaydı oluşmadı.");
	} else {
		size_t si;
		double sy = alt_y + 30.0;
		for (si = 0; si < son_karar_sayisi && si < 4u; si++) {
			const son_karar_ozet *oz = &son_kararlar[si];
			double kr, kg, kb;
			durum_rengi(oz->durum, &kr, &kg, &kb);

			yuvarlak_kutu(cr, sag_x + 12.0, sy, sag_w - 24.0, 26.0, 4.0);
			cairo_set_source_rgba(cr, kr, kg, kb, 0.14);
			cairo_fill(cr);

			cairo_set_source_rgb(cr, kr, kg, kb);
			cairo_rectangle(cr, sag_x + 12.0, sy, 4.0, 26.0);
			cairo_fill(cr);

			cairo_select_font_face(cr, "DejaVu Sans",
					       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
			cairo_set_font_size(cr, 11.0);
			cairo_set_source_rgb(cr, kr, kg, kb);
			snprintf(satir, sizeof(satir), "#%llu [Dal #%llu] %s",
				 (unsigned long long)oz->karar_no,
				 (unsigned long long)oz->dal_no,
				 echo_parca3_karar_durumu_adi(oz->durum));
			cairo_move_to(cr, sag_x + 22.0, sy + 17.0);
			cairo_show_text(cr, satir);

			cairo_select_font_face(cr, "DejaVu Sans",
					       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
			cairo_set_source_rgb(cr, 0.90, 0.94, 0.98);
			cairo_move_to(cr, sag_x + 286.0, sy + 17.0);
			cairo_show_text(cr, oz->hareket_metin);
			sy += 30.0;
		}
	}
	cairo_restore(cr);

	/* =================== ALT KISAYOL ÇUBUĞU =================== */
	kirp_baslat(cr, 12.0, ph - 26.0, pw - 24.0, 24.0);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 11.5);
	cairo_set_source_rgb(cr, 0.64, 0.76, 0.88);
	cairo_move_to(cr, 16.0, ph - 9.0);
	cairo_show_text(cr,
		"[D] Sayısal ayrıntılar   [B] Yeni dal aç   [M] Çoklu dal karıştır   [Tab] Dal değiştir   [K] Karar ver   [Q / Esc] Kaydet ve çık");
	cairo_restore(cr);
}

static void ozet_listesine_ekle(son_karar_ozet *liste,
				size_t *sayi,
				const echo_karar_kaydi *k)
{
	son_karar_ozet oz;

	if (liste == NULL || sayi == NULL || k == NULL) return;
	memset(&oz, 0, sizeof(oz));
	oz.karar_no = k->karar_no;
	oz.dal_no = k->dal_no;
	oz.durum = k->durum;
	if (k->hareket_secildi) {
		echo_el_olay_metin(&k->secilen_hareket, oz.hareket_metin,
				   sizeof(oz.hareket_metin));
	} else {
		snprintf(oz.hareket_metin, sizeof(oz.hareket_metin),
			 "%zu kaynak dal", k->ilgili_dal_sayisi);
	}
	if (*sayi < 4u) {
		liste[(*sayi)++] = oz;
	} else {
		memmove(&liste[0], &liste[1], 3u * sizeof(son_karar_ozet));
		liste[3] = oz;
	}
}

/* Canlı kontrol komut satırı işleyicisi (--komut-kanal) */
static int komut_satiri_isle(const char *satir,
			     echo_parca1_motor *p1,
			     echo_parca3_motor *p3,
			     const echo_algi_paketi **son_pkt_ptr,
			     goruntu_arsivi *arsiv,
			     bolum_listesi *bolumler,
			     uint64_t baslangic_tekduze,
			     son_karar_ozet *ozetler,
			     size_t *ozet_sayisi,
			     int *ayrinti_acik,
			     int *hedef_var,
			     int32_t *hedef_x,
			     int32_t *hedef_y)
{
	echo_zaman simdi = echo_zaman_simdi();
	int64_t ms = (simdi.tekduze_ns >= baslangic_tekduze)
		? (int64_t)((simdi.tekduze_ns - baslangic_tekduze) / 1000000ULL) : 0;
	char bmetin[320];
	const echo_algi_paketi *son_pkt = (son_pkt_ptr != NULL) ? *son_pkt_ptr : NULL;

	if (satir == NULL || satir[0] == '\0' || satir[0] == '#') {
		return 0;
	}
	if (strncmp(satir, "GOZLEM", 6) == 0) {
		const echo_algi_paketi *pkt = echo_parca1_aktif_kareyi_degerlendir(p1, &simdi);
		if (pkt != NULL) {
			const echo_zincir_halkasi *yh = echo_parca3_gozlem_isle(p3, pkt);
			if (son_pkt_ptr != NULL) *son_pkt_ptr = pkt;
			if (yh != NULL && arsiv != NULL) {
				goruntu_arsivi_ekle(arsiv, yh->zaman.makine_ns,
						    yh->halka_no, &p1->aktif_kare);
			}
			return 1;
		}
		return 0;
	}
	if (strncmp(satir, "KARAR", 5) == 0) {
		const echo_karar_kaydi *k = echo_parca3_karar_ver(p3, son_pkt, &simdi);
		if (k != NULL) {
			ozet_listesine_ekle(ozetler, ozet_sayisi, k);
			if (k->hareket_secildi && k->secilen_hareket.tur == ECHO_EL_MOVE_ABS) {
				*hedef_var = 1;
				*hedef_x = k->secilen_hareket.a;
				*hedef_y = k->secilen_hareket.b;
			}
			snprintf(bmetin, sizeof(bmetin), "%s (Dal #%llu) — %s",
				 echo_parca3_karar_durumu_adi(k->durum),
				 (unsigned long long)k->dal_no,
				 simdi.insan_zamani);
			bolum_ekle(bolumler, ms, bmetin);
			return 1;
		}
		return 0;
	}
	if (strncmp(satir, "DAL_AC", 6) == 0) {
		const char *ad = satir + 6;
		size_t yeni_indis = 0u;
		while (*ad == ' ' || *ad == '\t') ad++;
		if (echo_parca3_dal_ac(p3, p3->aktif_dal_indisi,
				       (*ad != '\0') ? ad : NULL,
				       &simdi, &yeni_indis) == 0) {
			const echo_karar_kaydi *k = echo_parca3_son_karar(p3);
			if (k != NULL) ozet_listesine_ekle(ozetler, ozet_sayisi, k);
			snprintf(bmetin, sizeof(bmetin), "Yeni dal açıldı: Dal #%llu — %s",
				 (unsigned long long)p3->dallar[yeni_indis].dal_no,
				 simdi.insan_zamani);
			bolum_ekle(bolumler, ms, bmetin);
			return 1;
		}
		return 0;
	}
	if (strncmp(satir, "DAL_SEC", 7) == 0) {
		unsigned long no = strtoul(satir + 7, NULL, 10);
		size_t i;
		for (i = 0; i < p3->dal_sayisi; i++) {
			if (p3->dallar[i].dal_no == (uint64_t)no) {
				(void)echo_parca3_dal_sec(p3, i);
				return 1;
			}
		}
		return 0;
	}
	if (strncmp(satir, "KARISTIR", 8) == 0) {
		const char *p = satir + 8;
		size_t *indisler = NULL;
		size_t sayi = 0u;
		size_t kap = 0u;
		size_t yeni_indis = 0u;

		while (*p != '\0') {
			char *bitis = NULL;
			unsigned long no;
			size_t i;
			while (*p == ' ' || *p == '\t' || *p == ',') p++;
			if (*p == '\0') break;
			no = strtoul(p, &bitis, 10);
			if (bitis == p) break;
			p = bitis;
			for (i = 0; i < p3->dal_sayisi; i++) {
				if (p3->dallar[i].dal_no == (uint64_t)no) {
					if (sayi == kap) {
						size_t yk = (kap == 0u) ? 8u : kap * 2u;
						size_t *y = (size_t *)realloc(indisler, yk * sizeof(size_t));
						if (y == NULL) {
							free(indisler);
							return 0;
						}
						indisler = y;
						kap = yk;
					}
					indisler[sayi++] = i;
					break;
				}
			}
		}
		if (sayi < 2u && p3->dal_sayisi >= 2u) {
			/* Argüman verilmediyse mevcut tüm dalları karıştır */
			size_t i;
			free(indisler);
			indisler = (size_t *)malloc(p3->dal_sayisi * sizeof(size_t));
			if (indisler != NULL) {
				for (i = 0; i < p3->dal_sayisi; i++) indisler[i] = i;
				sayi = p3->dal_sayisi;
			}
		}
		if (indisler != NULL && sayi >= 2u &&
		    echo_parca3_dallari_karistir(p3, indisler, sayi, NULL,
						 &simdi, &yeni_indis) == 0) {
			const echo_karar_kaydi *k = echo_parca3_son_karar(p3);
			if (k != NULL) ozet_listesine_ekle(ozetler, ozet_sayisi, k);
			snprintf(bmetin, sizeof(bmetin),
				 "Çoklu dal karıştırma (%zu dal -> Dal #%llu) — %s",
				 sayi,
				 (unsigned long long)p3->dallar[yeni_indis].dal_no,
				 simdi.insan_zamani);
			bolum_ekle(bolumler, ms, bmetin);
			free(indisler);
			return 1;
		}
		free(indisler);
		return 0;
	}
	if (strncmp(satir, "AYRINTI", 7) == 0) {
		*ayrinti_acik = !(*ayrinti_acik);
		return 1;
	}
	if (strncmp(satir, "DUR", 3) == 0) {
		atomic_store(&g_karar_durdur, 1);
		return 1;
	}
	return 0;
}

static void el_kuyrugunu_tuket(el_kuyrugu *kuyruk,
			       echo_parca1_motor *p1,
			       echo_parca3_motor *p3,
			       int32_t ekran_g,
			       int32_t ekran_y,
			       int *son_har_var,
			       echo_el_olayi *son_har,
			       int *hedef_var,
			       int32_t *hedef_x,
			       int32_t *hedef_y,
			       int *degisti)
{
	damgali_el *dizi = NULL;
	size_t n = el_kuyrugu_cek(kuyruk, &dizi);
	size_t i;

	for (i = 0; i < n; i++) {
		const echo_el_olayi *olay = &dizi[i].olay;
		const echo_zaman *ez = &dizi[i].zaman;

		if (olay->tur != ECHO_EL_BTN_UP && olay->tur != ECHO_EL_KEY_UP) {
			(void)echo_parca1_el_olayi_isle(p1, olay, ez);
		}
		if (echo_parca3_el_hareketi_isle(p3, olay, ez) != NULL) {
			*degisti = 1;
			*son_har_var = 1;
			*son_har = *olay;
		}
		if (olay->tur == ECHO_EL_MOVE_ABS) {
			*hedef_var = 1;
			*hedef_x = olay->a;
			*hedef_y = olay->b;
		} else if (olay->tur == ECHO_EL_MOVE_REL) {
			if (!(*hedef_var)) {
				*hedef_var = 1;
				*hedef_x = ekran_g / 2;
				*hedef_y = ekran_y / 2;
			}
			*hedef_x += olay->a;
			*hedef_y += olay->b;
			if (*hedef_x < 0) *hedef_x = 0;
			if (*hedef_y < 0) *hedef_y = 0;
			if (*hedef_x >= ekran_g) *hedef_x = ekran_g - 1;
			if (*hedef_y >= ekran_y) *hedef_y = ekran_y - 1;
		}
	}
	free(dizi);
}

/* ------------------------------------------- ana canlı --test-karar motoru */

int echo_test_karar_calistir(const echo_test_karar_ayar *ayar)
{
	Display *dpy = NULL;
	Window root = 0;
	Window pencere = 0;
	Atom wm_delete = 0;
	cairo_surface_t *win_surface = NULL;
	cairo_t *win_cr = NULL;

	const int32_t tuval_g = 1280;
	const int32_t tuval_y = 720;
	cairo_surface_t *tuval_yuzey = NULL;
	cairo_t *tuval_cr = NULL;

	int32_t w = (ayar != NULL && ayar->ekran_genislik > 0) ? ayar->ekran_genislik : 1920;
	int32_t h = (ayar != NULL && ayar->ekran_yukseklik > 0) ? ayar->ekran_yukseklik : 1200;
	int32_t pen_x = 0, pen_y = 0, pen_w = 0, pen_h = 0;

	uint8_t *canli_bgra = NULL;
	goruntu_arsivi arsiv;
	int arsiv_hazir = 0;

	echo_parca1_motor p1;
	echo_parca3_motor p3;
	const echo_algi_paketi *son_pkt = NULL;

	video_kayit vk;
	bolum_listesi bolumler;
	int video_etkin = 0;

	int goz_fd = STDIN_FILENO;
	int goz_acildi = 0;
	int el_fd = -1;
	int komut_fd = -1;
	FILE *tepki_f = NULL;
	FILE *rapor = NULL;

	akis_okuyucu goz_ok;
	akis_okuyucu komut_ok;
	int goz_ok_hazir = 0;
	int komut_ok_hazir = 0;

	el_kuyrugu el_kuyruk;
	int kuyruk_hazir = 0;
	pthread_t el_ip;
	int el_ip_basladi = 0;
	atomic_int goz_bitti = 0;
	el_kanal_bg el_bg;

	echo_akis_modu akis_modu = (ayar != NULL) ? ayar->akis_modu : ECHO_AKIS_STANDART;
	int pencere_ac = (ayar != NULL) ? ayar->pencere_ac : 1;
	int ayrinti_acik = (ayar != NULL) ? ayar->ayrinti_acik : 0;
	int otomatik_karar = (ayar != NULL) ? ayar->otomatik_karar : 1;
	int32_t hedef_kare = (ayar != NULL) ? ayar->kare_sayisi : 0;
	const char *video_yolu = (ayar != NULL && ayar->video_yolu != NULL && ayar->video_yolu[0] != '\0')
		? ayar->video_yolu : "parca3_test_karar.mp4";
	const char *goz_yolu = (ayar != NULL && ayar->goz_kanal_yolu != NULL && ayar->goz_kanal_yolu[0] != '\0')
		? ayar->goz_kanal_yolu : NULL;
	const char *el_yolu = (ayar != NULL && ayar->el_kanal_yolu != NULL && ayar->el_kanal_yolu[0] != '\0')
		? ayar->el_kanal_yolu : NULL;
	const char *tepki_yolu = (ayar != NULL && ayar->tepki_kanal_yolu != NULL && ayar->tepki_kanal_yolu[0] != '\0')
		? ayar->tepki_kanal_yolu : NULL;
	const char *komut_yolu = (ayar != NULL && ayar->komut_kanal_yolu != NULL && ayar->komut_kanal_yolu[0] != '\0')
		? ayar->komut_kanal_yolu : NULL;

	son_karar_ozet son_kararlar[4];
	size_t son_karar_sayisi = 0u;
	int son_har_var = 0;
	echo_el_olayi son_har;
	int hedef_var = 0;
	int32_t hedef_x = 0, hedef_y = 0;

	int32_t kare_no = 0;
	uint64_t baslangic_tekduze = 0ULL;
	uint64_t son_cizim_tekduze = 0ULL;
	int64_t son_pts_ms = 0;
	uint64_t biriken_piksel = 0ULL;
	int hata = -1;
	char satir[512];
	struct sigaction sa;

	memset(&arsiv, 0, sizeof(arsiv));
	memset(&p1, 0, sizeof(p1));
	memset(&p3, 0, sizeof(p3));
	memset(&vk, 0, sizeof(vk));
	memset(&bolumler, 0, sizeof(bolumler));
	memset(&goz_ok, 0, sizeof(goz_ok));
	memset(&komut_ok, 0, sizeof(komut_ok));
	memset(&el_bg, 0, sizeof(el_bg));
	memset(son_kararlar, 0, sizeof(son_kararlar));
	memset(&son_har, 0, sizeof(son_har));

	atomic_store(&g_karar_durdur, 0);
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = karar_sinyal_yakala;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	if (goz_yolu != NULL) {
		goz_fd = open(goz_yolu, O_RDONLY | O_NONBLOCK);
		if (goz_fd < 0) {
			fprintf(stderr, "echo Parça 3: Göz kanalı açılamadı (%s): %s\n",
				goz_yolu, strerror(errno));
			return -1;
		}
		goz_acildi = 1;
	} else if (isatty(STDIN_FILENO)) {
		fprintf(stderr,
			"echo Parça 3: Göz kanalı bağlı değil (göz atlanarak ekran yakalanmaz).\n"
			"Gerçek Göz akışını --goz-kanal veya boru ile bağlayın:\n"
			"  ./goz -s 1 -i | ./echo-parca3 --test-karar --ekran 1920x1200\n");
		return -1;
	}

	if (el_yolu != NULL) {
		el_fd = open(el_yolu, O_RDONLY | O_NONBLOCK);
		if (el_fd < 0) {
			fprintf(stderr, "echo Parça 3: El kanalı açılamadı (%s): %s\n",
				el_yolu, strerror(errno));
			if (goz_acildi) close(goz_fd);
			return -1;
		}
	}

	if (komut_yolu != NULL) {
		komut_fd = open(komut_yolu, O_RDONLY | O_NONBLOCK);
		if (komut_fd < 0) {
			fprintf(stderr, "echo Parça 3: Komut kanalı açılamadı (%s): %s\n",
				komut_yolu, strerror(errno));
			if (el_fd >= 0) close(el_fd);
			if (goz_acildi) close(goz_fd);
			return -1;
		}
	}

	if (echo_parca1_baslat(&p1, w, h, akis_modu) != 0 ||
	    echo_parca3_baslat(&p3, w, h, akis_modu) != 0 ||
	    akis_okuyucu_baslat(&goz_ok, goz_fd, 65536u) != 0 ||
	    el_kuyrugu_baslat(&el_kuyruk) != 0) {
		fprintf(stderr, "echo Parça 3: motor veya akış belleği başlatılamadı\n");
		goto temizle;
	}
	goz_ok_hazir = 1;
	kuyruk_hazir = 1;

	if (komut_fd >= 0) {
		if (akis_okuyucu_baslat(&komut_ok, komut_fd, 4096u) != 0) {
			goto temizle;
		}
		komut_ok_hazir = 1;
	}

	if (tepki_yolu != NULL) {
		tepki_f = fopen(tepki_yolu, "w");
		if (tepki_f != NULL) {
			echo_parca3_tepki_kancasi_tak(&p3, tepki_yaz_dosya, tepki_f);
		}
	}

	canli_bgra = (uint8_t *)calloc((size_t)w * (size_t)h, 4u);
	if (canli_bgra == NULL || goruntu_arsivi_baslat(&arsiv, w, h) != 0) {
		goto temizle;
	}
	arsiv_hazir = 1;

	tuval_yuzey = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, tuval_g, tuval_y);
	tuval_cr = cairo_create(tuval_yuzey);
	if (tuval_yuzey == NULL || tuval_cr == NULL) {
		goto temizle;
	}

	if (ayar != NULL && ayar->rapor_yolu != NULL && ayar->rapor_yolu[0] != '\0') {
		rapor = fopen(ayar->rapor_yolu, "w");
	}

	if (pencere_ac) {
		dpy = XOpenDisplay(NULL);
		if (dpy != NULL) {
			int screen = DefaultScreen(dpy);
			XWindowAttributes attr;
			int32_t win_x = 40;
			int32_t win_y = 40;

			root = DefaultRootWindow(dpy);
			if (XGetWindowAttributes(dpy, root, &attr)) {
				win_x = attr.width - tuval_g - 24;
				win_y = attr.height - tuval_y - 48;
				if (win_x < 20) win_x = 20;
				if (win_y < 40) win_y = 40;
			}
			pencere = XCreateSimpleWindow(dpy, root, win_x, win_y,
						      (unsigned int)tuval_g,
						      (unsigned int)tuval_y,
						      1, WhitePixel(dpy, screen),
						      BlackPixel(dpy, screen));
			pencere_utf8_baslik_ayarla(dpy, pencere,
				"echo Parça 3 — Karar, Kopuş ve Sınırsız Dallanma Çekirdeği");
			pencere_her_zaman_ustte_ozellik(dpy, pencere);
			XSelectInput(dpy, pencere, ExposureMask | KeyPressMask | StructureNotifyMask);
			wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
			XSetWMProtocols(dpy, pencere, &wm_delete, 1);
			XMapWindow(dpy, pencere);
			XMoveWindow(dpy, pencere, win_x, win_y);
			pencere_her_zaman_ustte_mesaj(dpy, root, pencere);

			win_surface = cairo_xlib_surface_create(dpy, pencere,
								DefaultVisual(dpy, screen),
								tuval_g, tuval_y);
			win_cr = cairo_create(win_surface);
			XFlush(dpy);
			kisa_bekle_ms(120);
			(void)pencere_kok_konum(dpy, root, pencere, &pen_x, &pen_y, &pen_w, &pen_h);
		}
	}

	if (video_ac(&vk, video_yolu, tuval_g, tuval_y) == 0) {
		video_etkin = 1;
	}

	{
		echo_zaman bas = echo_zaman_simdi();
		char baslik[320];

		baslangic_tekduze = bas.tekduze_ns;
		son_cizim_tekduze = bas.tekduze_ns;
		snprintf(baslik, sizeof(baslik),
			 "Parça 3 canlı karar başlangıcı — %s | Makine zamanı: %llu ns",
			 bas.insan_zamani, (unsigned long long)bas.makine_ns);
		bolum_ekle(&bolumler, 0, baslik);

		if (el_fd >= 0) {
			el_bg.el_fd = el_fd;
			el_bg.kuyruk = &el_kuyruk;
			el_bg.goz_bitti = &goz_bitti;
			if (pthread_create(&el_ip, NULL, el_kanal_ip, &el_bg) == 0) {
				el_ip_basladi = 1;
			}
		}

		fprintf(stdout,
			"echo Parça 3 — Canlı Karar ve Dallanma Başladı\n"
			"  Makine zamanı: %llu ns\n"
			"  İnsan zamanı: %s\n"
			"  Aktif dal: Dal #1 (Kök dal)\n"
			"  Göz retina çözünürlüğü: %dx%d\n"
			"  Video kaydı: %s\n"
			"  Kısayollar: [D] Ayrıntı | [B] Yeni dal | [M] Çoklu karıştırma | [Tab] Dal seç | [K] Karar ver | [Q / Esc] Çık\n",
			(unsigned long long)bas.makine_ns,
			bas.insan_zamani, w, h,
			video_etkin ? video_yolu : "kapalı");
		fflush(stdout);
	}

	/* İlk kare çizimi */
	karar_ekrani_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
			 w, h, canli_bgra, &arsiv, &p3, son_pkt,
			 son_har_var, &son_har, hedef_var, hedef_x, hedef_y,
			 son_kararlar, son_karar_sayisi, ayrinti_acik);
	cairo_surface_flush(tuval_yuzey);
	if (win_cr != NULL) {
		cairo_set_source_surface(win_cr, tuval_yuzey, 0.0, 0.0);
		cairo_paint(win_cr);
		cairo_surface_flush(win_surface);
		XFlush(dpy);
	}
	if (video_etkin) {
		(void)video_kare_yaz(&vk,
				     cairo_image_surface_get_data(tuval_yuzey),
				     cairo_image_surface_get_stride(tuval_yuzey),
				     0);
	}

	while (!atomic_load(&g_karar_durdur) && (hedef_kare <= 0 || kare_no < hedef_kare)) {
		int pencere_degisti = 0;
		int kare_tetikle = 0;
		int r;

		/* X11 pencere kısayolları */
		if (dpy != NULL) {
			while (XPending(dpy) > 0) {
				XEvent ev;
				XNextEvent(dpy, &ev);
				if (pencere != 0 && ev.xany.window == pencere) {
					if (ev.type == MapNotify) {
						pencere_her_zaman_ustte_mesaj(dpy, root, pencere);
						(void)pencere_kok_konum(dpy, root, pencere,
									&pen_x, &pen_y, &pen_w, &pen_h);
						pencere_degisti = 1;
					} else if (ev.type == ConfigureNotify) {
						(void)pencere_kok_konum(dpy, root, pencere,
									&pen_x, &pen_y, &pen_w, &pen_h);
					} else if (ev.type == Expose) {
						pencere_degisti = 1;
					} else if (ev.type == ClientMessage &&
						   (Atom)ev.xclient.data.l[0] == wm_delete) {
						atomic_store(&g_karar_durdur, 1);
					} else if (ev.type == KeyPress) {
						KeySym ks = XLookupKeysym(&ev.xkey, 0);
						if (ks == XK_Escape || ks == XK_q || ks == XK_Q) {
							atomic_store(&g_karar_durdur, 1);
						} else if (ks == XK_d || ks == XK_D) {
							ayrinti_acik = !ayrinti_acik;
							pencere_degisti = 1;
						} else if (ks == XK_b || ks == XK_B) {
							pencere_degisti |= komut_satiri_isle(
								"DAL_AC", &p1, &p3, &son_pkt, &arsiv,
								&bolumler, baslangic_tekduze,
								son_kararlar, &son_karar_sayisi,
								&ayrinti_acik,
								&hedef_var, &hedef_x, &hedef_y);
						} else if (ks == XK_m || ks == XK_M) {
							pencere_degisti |= komut_satiri_isle(
								"KARISTIR", &p1, &p3, &son_pkt, &arsiv,
								&bolumler, baslangic_tekduze,
								son_kararlar, &son_karar_sayisi,
								&ayrinti_acik,
								&hedef_var, &hedef_x, &hedef_y);
						} else if (ks == XK_k || ks == XK_K) {
							pencere_degisti |= komut_satiri_isle(
								"KARAR", &p1, &p3, &son_pkt, &arsiv,
								&bolumler, baslangic_tekduze,
								son_kararlar, &son_karar_sayisi,
								&ayrinti_acik,
								&hedef_var, &hedef_x, &hedef_y);
						} else if (ks == XK_Tab) {
							if (p3.dal_sayisi > 1u) {
								size_t sonraki = (p3.aktif_dal_indisi + 1u) % p3.dal_sayisi;
								(void)echo_parca3_dal_sec(&p3, sonraki);
								pencere_degisti = 1;
							}
						}
					}
				}
			}
		}
		if (atomic_load(&g_karar_durdur)) break;

		/* Komut kanalı varsa canlı dal/karıştırma/karar komutlarını tüket */
		if (komut_ok_hazir) {
			int kr;
			while ((kr = akis_okuyucu_satir_al(&komut_ok, satir, sizeof(satir))) == 1) {
				pencere_degisti |= komut_satiri_isle(
					satir, &p1, &p3, &son_pkt, &arsiv,
					&bolumler, baslangic_tekduze,
					son_kararlar, &son_karar_sayisi,
					&ayrinti_acik,
					&hedef_var, &hedef_x, &hedef_y);
			}
			if (kr < 0 && !komut_ok.veri_geldi) {
				komut_ok.eof = 0;
			}
		}

		/* Gerçek zamanlı El kuyruğunu işle */
		el_kuyrugunu_tuket(&el_kuyruk, &p1, &p3, w, h,
				   &son_har_var, &son_har,
				   &hedef_var, &hedef_x, &hedef_y,
				   &pencere_degisti);

		/* Gerçek Göz kanalından [X, Y, R, G, B] piksellerini oku */
		while ((r = akis_okuyucu_satir_al(&goz_ok, satir, sizeof(satir))) == 1) {
			echo_goz_olayi goz_olay;
			int gr = echo_goz_satir_ayristir(satir, &goz_olay);
			if (gr == 1) {
				if (pencere != 0 && pen_w > 0 &&
				    goz_olay.x >= pen_x - 8 && goz_olay.x < pen_x + pen_w + 8 &&
				    goz_olay.y >= pen_y - 44 && goz_olay.y < pen_y + pen_h + 8) {
					continue;
				}
				if (echo_parca1_goz_piksel_isle(&p1, &goz_olay) == 0) {
					biriken_piksel++;
				}
			} else if (gr == 0 && biriken_piksel > 0ULL) {
				kare_tetikle = 1;
				break;
			}
		}

		if (r < 0) {
			if (biriken_piksel > 0ULL) {
				kare_tetikle = 1;
			} else if (goz_ok.veri_geldi || !goz_acildi) {
				break;
			} else {
				goz_ok.eof = 0;
				kisa_bekle_ms(10);
			}
		} else if (r == 0 && biriken_piksel > 0ULL) {
			struct pollfd gpfd;
			gpfd.fd = goz_ok.fd;
			gpfd.events = POLLIN;
			gpfd.revents = 0;
			if (poll(&gpfd, 1, 5) == 0) {
				kare_tetikle = 1;
			}
		}

		if (kare_tetikle) {
			echo_zaman simdi;
			int64_t pts_ms;
			const echo_zincir_halkasi *yeni_h;

			el_kuyrugunu_tuket(&el_kuyruk, &p1, &p3, w, h,
					   &son_har_var, &son_har,
					   &hedef_var, &hedef_x, &hedef_y,
					   &pencere_degisti);

			simdi = echo_zaman_simdi();
			pts_ms = (int64_t)((simdi.tekduze_ns - baslangic_tekduze) / 1000000ULL);
			if (pts_ms <= son_pts_ms) pts_ms = son_pts_ms + 1;
			son_pts_ms = pts_ms;

			son_pkt = echo_parca1_aktif_kareyi_degerlendir(&p1, &simdi);
			biriken_piksel = 0ULL;

			if (son_pkt != NULL) {
				yeni_h = echo_parca3_gozlem_isle(&p3, son_pkt);
				if (yeni_h != NULL) {
					goruntu_arsivi_ekle(&arsiv,
							    yeni_h->zaman.makine_ns,
							    yeni_h->halka_no,
							    &p1.aktif_kare);
				}
				if (otomatik_karar) {
					const echo_karar_kaydi *k =
						echo_parca3_karar_ver(&p3, son_pkt, &simdi);
					if (k != NULL) {
						char bmetin[320];
						ozet_listesine_ekle(son_kararlar, &son_karar_sayisi, k);
						if (k->hareket_secildi &&
						    k->secilen_hareket.tur == ECHO_EL_MOVE_ABS) {
							hedef_var = 1;
							hedef_x = k->secilen_hareket.a;
							hedef_y = k->secilen_hareket.b;
						}
						snprintf(bmetin, sizeof(bmetin),
							 "%s (Dal #%llu) — %s",
							 echo_parca3_karar_durumu_adi(k->durum),
							 (unsigned long long)k->dal_no,
							 simdi.insan_zamani);
						bolum_ekle(&bolumler, pts_ms, bmetin);
					}
				}
			}

			rgb24_to_bgra32(&p1.aktif_kare, canli_bgra);
			karar_ekrani_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
					 w, h, canli_bgra, &arsiv, &p3, son_pkt,
					 son_har_var, &son_har,
					 hedef_var, hedef_x, hedef_y,
					 son_kararlar, son_karar_sayisi, ayrinti_acik);
			cairo_surface_flush(tuval_yuzey);
			if (win_cr != NULL) {
				cairo_set_source_surface(win_cr, tuval_yuzey, 0.0, 0.0);
				cairo_paint(win_cr);
				cairo_surface_flush(win_surface);
				XFlush(dpy);
			}
			if (video_etkin) {
				(void)video_kare_yaz(&vk,
						     cairo_image_surface_get_data(tuval_yuzey),
						     cairo_image_surface_get_stride(tuval_yuzey),
						     pts_ms);
			}
			son_cizim_tekduze = simdi.tekduze_ns;
			kare_no++;
			if (r < 0 && goz_ok.eof) break;
			continue;
		}

		{
			echo_zaman simdi = echo_zaman_simdi();
			int sure_doldu = ((simdi.tekduze_ns - son_cizim_tekduze) >= 50000000ULL);
			if (pencere_degisti || sure_doldu) {
				int64_t pts_ms = (int64_t)((simdi.tekduze_ns - baslangic_tekduze) / 1000000ULL);
				if (pts_ms <= son_pts_ms) pts_ms = son_pts_ms + 1;
				son_pts_ms = pts_ms;

				karar_ekrani_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
						 w, h, canli_bgra, &arsiv, &p3, son_pkt,
						 son_har_var, &son_har,
						 hedef_var, hedef_x, hedef_y,
						 son_kararlar, son_karar_sayisi, ayrinti_acik);
				cairo_surface_flush(tuval_yuzey);
				if (win_cr != NULL) {
					cairo_set_source_surface(win_cr, tuval_yuzey, 0.0, 0.0);
					cairo_paint(win_cr);
					cairo_surface_flush(win_surface);
					XFlush(dpy);
				}
				if (video_etkin) {
					(void)video_kare_yaz(&vk,
							     cairo_image_surface_get_data(tuval_yuzey),
							     cairo_image_surface_get_stride(tuval_yuzey),
							     pts_ms);
				}
				son_cizim_tekduze = simdi.tekduze_ns;
			} else {
				struct pollfd pfds[3];
				nfds_t nfds = 0;
				pfds[nfds].fd = goz_ok.fd;
				pfds[nfds].events = POLLIN;
				pfds[nfds].revents = 0;
				nfds++;
				if (komut_ok_hazir) {
					pfds[nfds].fd = komut_ok.fd;
					pfds[nfds].events = POLLIN;
					pfds[nfds].revents = 0;
					nfds++;
				}
				if (dpy != NULL) {
					pfds[nfds].fd = ConnectionNumber(dpy);
					pfds[nfds].events = POLLIN;
					pfds[nfds].revents = 0;
					nfds++;
				}
				(void)poll(pfds, nfds, 15);
			}
		}
	}

	atomic_store(&goz_bitti, 1);
	atomic_store(&g_karar_durdur, 1);
	if (el_ip_basladi) {
		(void)pthread_join(el_ip, NULL);
		el_ip_basladi = 0;
	}
	{
		int dummy = 0;
		el_kuyrugunu_tuket(&el_kuyruk, &p1, &p3, w, h,
				   &son_har_var, &son_har,
				   &hedef_var, &hedef_x, &hedef_y, &dummy);
	}

	echo_parca3_durum_yazdir(&p3, stdout);
	if (rapor != NULL) {
		echo_parca3_durum_yazdir(&p3, rapor);
		fclose(rapor);
		rapor = NULL;
	}

	{
		echo_zaman bitis = echo_zaman_simdi();
		char baslik[320];
		snprintf(baslik, sizeof(baslik),
			 "Parça 3 tamamlandı (%zu dal) — %s",
			 p3.dal_sayisi, bitis.insan_zamani);
		bolum_ekle(&bolumler, son_pts_ms + 1, baslik);
	}

	if (video_etkin) {
		video_kapat(&vk, &bolumler, son_pts_ms + 500);
		fprintf(stdout, "\nCanlı doğrulama videosu kaydedildi: %s (toplam %zu zaman damgalı bölüm)\n",
			video_yolu, bolumler.sayi);
	}

	hata = 0;

temizle:
	if (el_ip_basladi) {
		atomic_store(&goz_bitti, 1);
		atomic_store(&g_karar_durdur, 1);
		(void)pthread_join(el_ip, NULL);
	}
	if (rapor != NULL) fclose(rapor);
	if (tepki_f != NULL) fclose(tepki_f);
	if (komut_ok_hazir) akis_okuyucu_yoket(&komut_ok);
	if (goz_ok_hazir) akis_okuyucu_yoket(&goz_ok);
	if (kuyruk_hazir) el_kuyrugu_yoket(&el_kuyruk);
	if (komut_fd >= 0) close(komut_fd);
	if (el_fd >= 0) close(el_fd);
	if (goz_acildi) close(goz_fd);
	if (arsiv_hazir) goruntu_arsivi_yoket(&arsiv);
	free(canli_bgra);
	free(bolumler.ogeler);
	if (win_cr != NULL) cairo_destroy(win_cr);
	if (win_surface != NULL) cairo_surface_destroy(win_surface);
	if (dpy != NULL) {
		if (pencere != 0) XDestroyWindow(dpy, pencere);
		XCloseDisplay(dpy);
	}
	if (tuval_cr != NULL) cairo_destroy(tuval_cr);
	if (tuval_yuzey != NULL) cairo_surface_destroy(tuval_yuzey);
	echo_parca3_yoket(&p3);
	echo_parca1_yoket(&p1);
	return hata;
}
