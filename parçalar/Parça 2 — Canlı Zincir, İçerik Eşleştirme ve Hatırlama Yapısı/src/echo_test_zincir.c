/*
 * echo_test_zincir.c — Parça 2 canlı biyolojik doğrulama modu (--test-zincir).
 *
 * Sıfır bypass — gerçek 0x14 ekosistemi akışı:
 *   - Görsel akış : Göz -> Sinaps -> ML (echo: Parça 1 -> Parça 2)
 *                   Yalnızca gerçek `goz` akışından (--goz-kanal veya standart
 *                   girdi) gelen "[X, Y, R, G, B]" pikselleri işlenir.
 *                   Göz organı atlanarak doğrudan ekran yakalaması yapılmaz.
 *   - Hareket akışı: El -> Sinaps -> ML (echo)
 *                   Yalnızca ayrı gerçek zamanlı `pthread` iş parçacığında
 *                   --el-kanal üzerinden gelen ham hareket komutları (MOVE_ABS,
 *                   MOVE_REL, BTN_DOWN, BTN_UP, KEY_DOWN, KEY_UP) olay anında
 *                   Makine zamanı ile damgalanarak sınırsız dinamik kuyruğa
 *                   alınır; el veya sinaps organları atlanmaz.
 *   - Canlı pencere ve MP4 kaydı: Doğrudan Parça 1'in `goz` organından topladığı
 *     gerçek piksel belleğini (p1.aktif_kare) ve Parça 2'nin canlı zincir/hatırlama
 *     durumunu tek bellek-içi Cairo yüzeyinden hem Always-On-Top X11 penceresine
 *     hem de zaman damgalı Türkçe bölüm işaretli H.264 MP4 dosyasına aktarır.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca2.h"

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
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static atomic_int g_zincir_durdur = 0;

static void zincir_sinyal_yakala(int sig)
{
	(void)sig;
	atomic_store(&g_zincir_durdur, 1);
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
		size_t kap = (bl->kapasite == 0) ? 16u : bl->kapasite * 2u;
		yeni = (bolum_isareti *)realloc(bl->ogeler, kap * sizeof(bolum_isareti));
		if (yeni == NULL) {
			return;
		}
		bl->ogeler = yeni;
		bl->kapasite = kap;
	}
	if (bl->sayi > 0) {
		int64_t bitis = ms;
		if (bitis <= bl->ogeler[bl->sayi - 1].baslangic_ms) {
			bitis = bl->ogeler[bl->sayi - 1].baslangic_ms + 1;
		}
		bl->ogeler[bl->sayi - 1].bitis_ms = bitis;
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

	if (vk->fmt_ctx == NULL || bl == NULL || bl->sayi == 0) {
		return;
	}
	vk->fmt_ctx->chapters = (AVChapter **)av_calloc(bl->sayi, sizeof(AVChapter *));
	if (vk->fmt_ctx->chapters == NULL) {
		return;
	}
	for (i = 0; i < bl->sayi; i++) {
		AVChapter *ch = (AVChapter *)av_mallocz(sizeof(AVChapter));
		int64_t bitis = (i + 1 < bl->sayi) ? bl->ogeler[i].bitis_ms : son_ms;
		if (ch == NULL) {
			break;
		}
		if (bitis <= bl->ogeler[i].baslangic_ms) {
			bitis = bl->ogeler[i].baslangic_ms + 1;
		}
		ch->id = (int64_t)(i + 1);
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
	int rx = 0;
	int ry = 0;
	unsigned int gw = 0;
	unsigned int gh = 0;
	unsigned int bw = 0;
	unsigned int depth = 0;
	int wx = 0;
	int wy = 0;

	if (pencere == 0) {
		return 0;
	}
	if (!XGetGeometry(dpy, pencere, &kok_don, &rx, &ry, &gw, &gh, &bw, &depth)) {
		return 0;
	}
	if (!XTranslateCoordinates(dpy, pencere, root, 0, 0, &wx, &wy, &cocuk)) {
		return 0;
	}
	if (out_x != NULL) *out_x = (int32_t)wx;
	if (out_y != NULL) *out_y = (int32_t)wy;
	if (out_w != NULL) *out_w = (int32_t)gw;
	if (out_h != NULL) *out_h = (int32_t)gh;
	return 1;
}

/* --------------------------------- gerçek zamanlı bağımsız El kuyruğu */

typedef struct damgali_el_olayi {
	echo_el_olayi olay;
	echo_zaman zaman;
} damgali_el_olayi;

typedef struct el_olay_kuyrugu {
	pthread_mutex_t kilit;
	damgali_el_olayi *ogeler;
	size_t sayi;
	size_t kapasite;
} el_olay_kuyrugu;

static int el_kuyruk_baslat(el_olay_kuyrugu *k)
{
	memset(k, 0, sizeof(*k));
	return pthread_mutex_init(&k->kilit, NULL);
}

static void el_kuyruk_yoket(el_olay_kuyrugu *k)
{
	pthread_mutex_destroy(&k->kilit);
	free(k->ogeler);
	memset(k, 0, sizeof(*k));
}

static void el_kuyruk_ekle(el_olay_kuyrugu *k, const echo_el_olayi *olay, const echo_zaman *zaman)
{
	pthread_mutex_lock(&k->kilit);
	if (k->sayi == k->kapasite) {
		size_t yeni_kap = (k->kapasite == 0) ? 64u : k->kapasite * 2u;
		damgali_el_olayi *yeni = (damgali_el_olayi *)realloc(
			k->ogeler, yeni_kap * sizeof(damgali_el_olayi));
		if (yeni == NULL) {
			pthread_mutex_unlock(&k->kilit);
			return;
		}
		k->ogeler = yeni;
		k->kapasite = yeni_kap;
	}
	k->ogeler[k->sayi].olay = *olay;
	k->ogeler[k->sayi].zaman = *zaman;
	k->sayi++;
	pthread_mutex_unlock(&k->kilit);
}

/* Kuyruğu mikro kilit altında tek seferde çekip boşaltır (silme/budama yok) */
static size_t el_kuyruk_cek(el_olay_kuyrugu *k, damgali_el_olayi **cikti)
{
	size_t n;

	pthread_mutex_lock(&k->kilit);
	*cikti = k->ogeler;
	n = k->sayi;
	k->ogeler = NULL;
	k->sayi = 0;
	k->kapasite = 0;
	pthread_mutex_unlock(&k->kilit);
	return n;
}

typedef struct el_kanal_baglam {
	int el_fd;
	el_olay_kuyrugu *kuyruk;
	atomic_int *goz_bitti;
} el_kanal_baglam;

/*
 * Gerçek zamanlı El -> Sinaps -> ML iş parçacığı:
 * Göz kare işlemesi, Parça 1 veya Cairo/MP4 kodlaması nedeniyle ASLA bloklanmaz;
 * her ham hareket satırı geldiği nanosaniyede Makine zamanı ile damgalanır.
 */
static void *el_kanal_is_parcacigi(void *arg)
{
	el_kanal_baglam *bg = (el_kanal_baglam *)arg;
	char tampon[4096];
	size_t uzunluk = 0;
	int veri_geldi = 0;

	while (!atomic_load(&g_zincir_durdur)) {
		struct pollfd pfd;
		int pr;

		pfd.fd = bg->el_fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = poll(&pfd, 1, 20);
		if (pr < 0) {
			if (errno == EINTR) continue;
			break;
		}
		if (pr == 0) {
			if (atomic_load(bg->goz_bitti)) {
				break;
			}
			continue;
		}
		if (pfd.revents & POLLIN) {
			ssize_t ok = read(bg->el_fd, tampon + uzunluk,
					  sizeof(tampon) - 1u - uzunluk);
			if (ok > 0) {
				char *bas = tampon;
				char *nl;
				veri_geldi = 1;
				uzunluk += (size_t)ok;
				tampon[uzunluk] = '\0';
				while ((nl = strchr(bas, '\n')) != NULL) {
					echo_el_olayi olay;
					*nl = '\0';
					if (echo_el_satir_ayristir(bas, &olay) == 1) {
						echo_zaman ez = echo_zaman_simdi();
						el_kuyruk_ekle(bg->kuyruk, &olay, &ez);
					}
					bas = nl + 1;
				}
				uzunluk = strlen(bas);
				if (uzunluk > 0 && bas != tampon) {
					memmove(tampon, bas, uzunluk);
				}
			} else if (ok == 0) {
				if (uzunluk > 0) {
					echo_el_olayi olay;
					tampon[uzunluk] = '\0';
					if (echo_el_satir_ayristir(tampon, &olay) == 1) {
						echo_zaman ez = echo_zaman_simdi();
						el_kuyruk_ekle(bg->kuyruk, &olay, &ez);
					}
					uzunluk = 0;
				}
				if (veri_geldi || atomic_load(bg->goz_bitti)) {
					break;
				}
				kisa_bekle_ms(10);
			}
		} else if (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) {
			if (veri_geldi || atomic_load(bg->goz_bitti)) {
				break;
			}
			kisa_bekle_ms(10);
		}
	}

	return NULL;
}

static int el_olayi_parca1_icin_eylem_mi(echo_el_komut_turu tur)
{
	/*
	 * Bırakma olayları (BTN_UP / KEY_UP) Parça 2'ye ham hareket olarak eklenir;
	 * fakat Parça 1'in basma anında kilitlediği referans sahneyi ezmemek için
	 * Parça 1'e yeni eylem başlangıcı olarak gönderilmez.
	 */
	return (tur != ECHO_EL_BTN_UP && tur != ECHO_EL_KEY_UP);
}

/* ------------------------------------------- hızlı Göz ham akış okuyucusu */

typedef struct goz_akis_okuyucu {
	int fd;
	int eof;
	int veri_geldi;
	char *tampon;
	size_t kapasite;
	size_t bas;
	size_t son;
} goz_akis_okuyucu;

static int goz_okuyucu_baslat(goz_akis_okuyucu *ok, int fd)
{
	int fl;

	memset(ok, 0, sizeof(*ok));
	ok->fd = fd;
	ok->kapasite = 65536u;
	ok->tampon = (char *)malloc(ok->kapasite);
	if (ok->tampon == NULL) {
		return -1;
	}
	fl = fcntl(fd, F_GETFL, 0);
	if (fl >= 0) {
		(void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
	}
	return 0;
}

static void goz_okuyucu_yoket(goz_akis_okuyucu *ok)
{
	free(ok->tampon);
	memset(ok, 0, sizeof(*ok));
}

/*
 * Dönüş: 1 satır okundu, 0 şimdilik boru boş (EAGAIN), -1 EOF/hata.
 */
static int goz_okuyucu_satir_al(goz_akis_okuyucu *ok, char *cikti, size_t boyut)
{
	while (1) {
		size_t mevcut = ok->son - ok->bas;
		if (mevcut > 0) {
			char *nl = (char *)memchr(ok->tampon + ok->bas, '\n', mevcut);
			if (nl != NULL) {
				size_t len = (size_t)(nl - (ok->tampon + ok->bas));
				size_t kopya = (len < boyut - 1u) ? len : (boyut - 1u);
				memcpy(cikti, ok->tampon + ok->bas, kopya);
				cikti[kopya] = '\0';
				ok->bas += len + 1u;
				if (ok->bas == ok->son) {
					ok->bas = 0;
					ok->son = 0;
				}
				ok->veri_geldi = 1;
				return 1;
			}
			if (ok->eof) {
				size_t kopya = (mevcut < boyut - 1u) ? mevcut : (boyut - 1u);
				memcpy(cikti, ok->tampon + ok->bas, kopya);
				cikti[kopya] = '\0';
				ok->bas = 0;
				ok->son = 0;
				ok->veri_geldi = 1;
				return 1;
			}
			if (ok->bas > 0) {
				memmove(ok->tampon, ok->tampon + ok->bas, mevcut);
				ok->bas = 0;
				ok->son = mevcut;
			}
			if (ok->son >= ok->kapasite - 1u) {
				size_t kopya = (ok->son < boyut - 1u) ? ok->son : (boyut - 1u);
				memcpy(cikti, ok->tampon, kopya);
				cikti[kopya] = '\0';
				ok->bas = 0;
				ok->son = 0;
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

/* ------------------------------------------- taşmayan canlı Parça 2 arayüzü */

static void sure_kisa_bicimle(uint64_t sure_ns, char *tampon, size_t boyut)
{
	if (tampon == NULL || boyut == 0) {
		return;
	}
	if (sure_ns < 1000ULL) {
		snprintf(tampon, boyut, "%llu ns", (unsigned long long)sure_ns);
	} else if (sure_ns < 1000000ULL) {
		snprintf(tampon, boyut, "%.1f µs", (double)sure_ns / 1000.0);
	} else if (sure_ns < 1000000000ULL) {
		snprintf(tampon, boyut, "%.1f ms", (double)sure_ns / 1000000.0);
	} else {
		snprintf(tampon, boyut, "%.2f sn", (double)sure_ns / 1000000000.0);
	}
}

static void kirp_baslat(cairo_t *cr, double x, double y, double w, double h)
{
	cairo_save(cr);
	cairo_rectangle(cr, x, y, w, h);
	cairo_clip(cr);
}

static void rgb24_to_bgra32(const echo_kare *kare, uint8_t *bgra)
{
	size_t n = (size_t)kare->genislik * (size_t)kare->yukseklik;
	size_t i;

	for (i = 0; i < n; i++) {
		bgra[i * 4u + 0u] = kare->piksel[i * 3u + 2u];
		bgra[i * 4u + 1u] = kare->piksel[i * 3u + 1u];
		bgra[i * 4u + 2u] = kare->piksel[i * 3u + 0u];
		bgra[i * 4u + 3u] = 255u;
	}
}

/* --------------------- kayıpsız tam çözünürlüklü RLE gösterim arşivi */

typedef struct rle_kare_kaydi {
	uint64_t halka_no;
	int32_t genislik;
	int32_t yukseklik;
	uint8_t *veri;       /* Her blok 4 bayt: [tekrar 1..255, R, G, B] (kayıpsız) */
	size_t bayt_uzunluk;
} rle_kare_kaydi;

typedef struct goruntu_arsivi {
	rle_kare_kaydi *kayitlar;
	size_t sayi;
	size_t kapasite;
	uint8_t *gecici_bgra;
} goruntu_arsivi;

static int goruntu_arsivi_baslat(goruntu_arsivi *ar, int32_t w, int32_t h)
{
	memset(ar, 0, sizeof(*ar));
	ar->gecici_bgra = (uint8_t *)calloc((size_t)w * (size_t)h, 4u);
	return (ar->gecici_bgra != NULL) ? 0 : -1;
}

static void goruntu_arsivi_yoket(goruntu_arsivi *ar)
{
	size_t i;
	for (i = 0; i < ar->sayi; i++) {
		free(ar->kayitlar[i].veri);
	}
	free(ar->kayitlar);
	free(ar->gecici_bgra);
	memset(ar, 0, sizeof(*ar));
}

static void goruntu_arsivi_ekle(goruntu_arsivi *ar, uint64_t halka_no, const echo_kare *kare)
{
	size_t piksel_n;
	size_t blok_kap;
	uint8_t *tampon;
	size_t yaz = 0;
	size_t i = 0;

	if (ar == NULL || kare == NULL || kare->piksel == NULL ||
	    kare->genislik <= 0 || kare->yukseklik <= 0) {
		return;
	}
	piksel_n = (size_t)kare->genislik * (size_t)kare->yukseklik;
	blok_kap = 65536u;
	tampon = (uint8_t *)malloc(blok_kap);
	if (tampon == NULL) {
		return;
	}

	while (i < piksel_n) {
		uint8_t r = kare->piksel[i * 3u + 0u];
		uint8_t g = kare->piksel[i * 3u + 1u];
		uint8_t b = kare->piksel[i * 3u + 2u];
		uint8_t tekrar = 1u;

		while (i + (size_t)tekrar < piksel_n && tekrar < 255u) {
			size_t idx = (i + (size_t)tekrar) * 3u;
			if (kare->piksel[idx + 0u] != r ||
			    kare->piksel[idx + 1u] != g ||
			    kare->piksel[idx + 2u] != b) {
				break;
			}
			tekrar++;
		}
		if (yaz + 4u > blok_kap) {
			size_t yeni_kap = blok_kap * 2u;
			uint8_t *yeni = (uint8_t *)realloc(tampon, yeni_kap);
			if (yeni == NULL) {
				free(tampon);
				return;
			}
			tampon = yeni;
			blok_kap = yeni_kap;
		}
		tampon[yaz + 0u] = tekrar;
		tampon[yaz + 1u] = r;
		tampon[yaz + 2u] = g;
		tampon[yaz + 3u] = b;
		yaz += 4u;
		i += (size_t)tekrar;
	}

	if (ar->sayi == ar->kapasite) {
		size_t yeni_kap = (ar->kapasite == 0) ? 32u : ar->kapasite * 2u;
		rle_kare_kaydi *yeni = (rle_kare_kaydi *)realloc(
			ar->kayitlar, yeni_kap * sizeof(rle_kare_kaydi));
		if (yeni == NULL) {
			free(tampon);
			return;
		}
		ar->kayitlar = yeni;
		ar->kapasite = yeni_kap;
	}

	{
		uint8_t *sikis = (uint8_t *)realloc(tampon, (yaz > 0) ? yaz : 4u);
		if (sikis != NULL) {
			tampon = sikis;
		}
	}
	ar->kayitlar[ar->sayi].halka_no = halka_no;
	ar->kayitlar[ar->sayi].genislik = kare->genislik;
	ar->kayitlar[ar->sayi].yukseklik = kare->yukseklik;
	ar->kayitlar[ar->sayi].veri = tampon;
	ar->kayitlar[ar->sayi].bayt_uzunluk = yaz;
	ar->sayi++;
}

static int goruntu_arsivi_ac_bgra(const goruntu_arsivi *ar, uint64_t halka_no,
				  uint8_t *hedef_bgra, int32_t w, int32_t h)
{
	size_t i;

	if (ar == NULL || hedef_bgra == NULL || halka_no == 0ULL) {
		return 0;
	}
	for (i = ar->sayi; i > 0; i--) {
		const rle_kare_kaydi *k = &ar->kayitlar[i - 1];
		if (k->halka_no == halka_no && k->genislik == w && k->yukseklik == h) {
			size_t pos = 0;
			size_t p = 0;
			size_t toplam = (size_t)w * (size_t)h;

			while (pos + 4u <= k->bayt_uzunluk && p < toplam) {
				uint8_t tekrar = k->veri[pos + 0u];
				uint8_t r = k->veri[pos + 1u];
				uint8_t g = k->veri[pos + 2u];
				uint8_t b = k->veri[pos + 3u];
				uint8_t t;
				for (t = 0; t < tekrar && p < toplam; t++) {
					hedef_bgra[p * 4u + 0u] = b;
					hedef_bgra[p * 4u + 1u] = g;
					hedef_bgra[p * 4u + 2u] = r;
					hedef_bgra[p * 4u + 3u] = 255u;
					p++;
				}
				pos += 4u;
			}
			return 1;
		}
	}
	return 0;
}

static void bgra_kutuya_ciz(cairo_t *cr, const uint8_t *bgra,
			    int32_t ekran_g, int32_t ekran_y,
			    double x, double y, double w, double h,
			    const echo_algi_paketi *pkt_opsiyonel,
			    int tik_var, int32_t tik_x, int32_t tik_y)
{
	cairo_surface_t *ek_yuzey;
	double sx;
	double sy;
	size_t i;

	if (bgra == NULL || ekran_g <= 0 || ekran_y <= 0) {
		return;
	}
	ek_yuzey = cairo_image_surface_create_for_data(
		(unsigned char *)(uintptr_t)bgra,
		CAIRO_FORMAT_ARGB32, ekran_g, ekran_y, ekran_g * 4);
	sx = w / (double)ekran_g;
	sy = h / (double)ekran_y;

	kirp_baslat(cr, x, y, w, h);
	cairo_translate(cr, x, y);
	cairo_scale(cr, sx, sy);
	cairo_set_source_surface(cr, ek_yuzey, 0.0, 0.0);
	cairo_paint(cr);

	if (pkt_opsiyonel != NULL) {
		cairo_set_line_width(cr, 4.0);
		cairo_set_source_rgba(cr, 1.0, 0.84, 0.16, 0.95);
		for (i = 0; i < pkt_opsiyonel->degisen_parca_sayisi; i++) {
			const echo_degisen_parca *dp = &pkt_opsiyonel->degisen_parcalar[i];
			cairo_rectangle(cr, (double)dp->x, (double)dp->y,
					(double)dp->genislik, (double)dp->yukseklik);
			cairo_stroke(cr);
		}
	}
	if (tik_var) {
		cairo_set_line_width(cr, 6.0);
		cairo_set_source_rgba(cr, 1.0, 0.24, 0.22, 0.95);
		cairo_arc(cr, (double)tik_x, (double)tik_y, 26.0, 0.0, 6.2831853);
		cairo_stroke(cr);
	}
	cairo_restore(cr);
	cairo_surface_destroy(ek_yuzey);

	cairo_set_line_width(cr, 1.0);
	cairo_set_source_rgb(cr, 0.30, 0.42, 0.54);
	cairo_rectangle(cr, x, y, w, h);
	cairo_stroke(cr);
}

static void hareket_kisa_metin(const echo_el_olayi *olay, char *tampon, size_t boyut)
{
	if (olay == NULL || tampon == NULL || boyut == 0) {
		return;
	}
	switch (olay->tur) {
	case ECHO_EL_MOVE_ABS:
		snprintf(tampon, boyut, "Fare (%d,%d)", olay->a, olay->b);
		break;
	case ECHO_EL_MOVE_REL:
		snprintf(tampon, boyut, "Kay (%+d,%+d)", olay->a, olay->b);
		break;
	case ECHO_EL_BTN_DOWN:
		snprintf(tampon, boyut, "%s bas",
			 olay->buton == ECHO_EL_BTN_SAG ? "Sağ" :
			 olay->buton == ECHO_EL_BTN_ORTA ? "Orta" : "Sol");
		break;
	case ECHO_EL_BTN_UP:
		snprintf(tampon, boyut, "%s bırak",
			 olay->buton == ECHO_EL_BTN_SAG ? "Sağ" :
			 olay->buton == ECHO_EL_BTN_ORTA ? "Orta" : "Sol");
		break;
	case ECHO_EL_KEY_DOWN:
		snprintf(tampon, boyut, "Tuş %d", olay->a);
		break;
	case ECHO_EL_KEY_UP:
		snprintf(tampon, boyut, "Bırak %d", olay->a);
		break;
	default:
		snprintf(tampon, boyut, "Hareket");
		break;
	}
}

/* --------------------- varsayılan metrik-boğuntusuz sade görsel görünüm */

static const echo_zincir_halkasi *zc_halka_getir(const echo_parca2_motor *p2, size_t ti)
{
	const echo_zaman_cizgisi_girdisi *g;

	if (p2 == NULL || ti >= p2->zaman_cizgisi_sayisi) {
		return NULL;
	}
	g = &p2->zaman_cizgisi[ti];
	if (g->zincir_indisi >= p2->zincir_sayisi ||
	    g->halka_indisi >= p2->zincirler[g->zincir_indisi].halka_sayisi) {
		return NULL;
	}
	return &p2->zincirler[g->zincir_indisi].halkalar[g->halka_indisi];
}

static const echo_zincir_halkasi *aradaki_baskin_hareketi_bul(const echo_parca2_motor *p2,
							      size_t ti_bas,
							      size_t ti_bit)
{
	const echo_zincir_halkasi *ilk = NULL;
	size_t ti;

	if (p2 == NULL || ti_bas >= ti_bit || ti_bit > p2->zaman_cizgisi_sayisi) {
		return NULL;
	}
	for (ti = ti_bas; ti < ti_bit; ti++) {
		const echo_zincir_halkasi *h = zc_halka_getir(p2, ti);
		if (h == NULL || h->tur != ECHO_HALKA_HAREKET || !h->hareket_mevcut) {
			continue;
		}
		if (ilk == NULL) {
			ilk = h;
		}
		if (h->hareket.tur == ECHO_EL_BTN_DOWN ||
		    h->hareket.tur == ECHO_EL_KEY_DOWN ||
		    h->hareket.tur == ECHO_EL_MOVE_ABS) {
			return h;
		}
	}
	return ilk;
}

static void sade_gorunum_ciz(cairo_t *cr, double pw, double ph,
			     int32_t ekran_g, int32_t ekran_y,
			     const uint8_t *onizleme_bgra,
			     goruntu_arsivi *arsiv,
			     const echo_parca2_motor *p2,
			     const echo_algi_paketi *son_pkt,
			     int son_tik_var, int32_t son_tik_x, int32_t son_tik_y)
{
	char satir[256];
	char sure_metni[64];
	const echo_zincir_halkasi *son = echo_parca2_son_halka(p2);
	echo_zaman simdi = (son != NULL) ? son->zaman : echo_zaman_simdi();
	int hatirlama_var = (p2->son_hatirlama.uyanan_sayisi > 0);

	double ust_h = 40.0;
	double alt_bar_h = 28.0;
	double serit_h = 158.0;
	double orta_y = ust_h + 10.0;
	double orta_h = ph - orta_y - serit_h - alt_bar_h - 14.0;
	double sol_x = 16.0;
	double sol_w = 608.0;
	double sag_x = sol_x + sol_w + 16.0;
	double sag_w = pw - sag_x - 16.0;
	double serit_y = orta_y + orta_h + 10.0;

	/* Koyu sade zemin */
	cairo_set_source_rgb(cr, 0.05, 0.07, 0.10);
	cairo_rectangle(cr, 0.0, 0.0, pw, ph);
	cairo_fill(cr);

	/* Dış çerçeve: hatırlama uyandığında yeşil, değilse sakin mavi */
	cairo_set_line_width(cr, 2.0);
	if (hatirlama_var) {
		cairo_set_source_rgb(cr, 0.22, 0.92, 0.56);
	} else {
		cairo_set_source_rgb(cr, 0.24, 0.46, 0.68);
	}
	cairo_rectangle(cr, 1.0, 1.0, pw - 2.0, ph - 2.0);
	cairo_stroke(cr);

	/* Üst ince başlık */
	kirp_baslat(cr, 12.0, 4.0, pw - 24.0, ust_h - 4.0);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 15.0);
	cairo_set_source_rgb(cr, 0.92, 0.96, 1.0);
	cairo_move_to(cr, 16.0, 27.0);
	cairo_show_text(cr, "echo — Canlı Hatırlama");

	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 13.0);
	cairo_set_source_rgb(cr, 0.68, 0.80, 0.90);
	snprintf(satir, sizeof(satir), "%s", simdi.insan_zamani);
	cairo_move_to(cr, 250.0, 27.0);
	cairo_show_text(cr, satir);

	cairo_set_source_rgb(cr, 0.54, 0.72, 0.86);
	cairo_move_to(cr, pw - 235.0, 27.0);
	cairo_show_text(cr, "[D] Sayısal ayrıntıları aç");
	cairo_restore(cr);

	/* ==================== SOL BLOK: ŞU AN GÖRDÜĞÜ ==================== */
	cairo_set_source_rgb(cr, 0.08, 0.11, 0.16);
	cairo_rectangle(cr, sol_x, orta_y, sol_w, orta_h);
	cairo_fill(cr);
	cairo_set_line_width(cr, 1.0);
	cairo_set_source_rgb(cr, 0.28, 0.50, 0.72);
	cairo_rectangle(cr, sol_x, orta_y, sol_w, orta_h);
	cairo_stroke(cr);

	kirp_baslat(cr, sol_x + 8.0, orta_y + 4.0, sol_w - 16.0, orta_h - 8.0);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 13.0);
	cairo_set_source_rgb(cr, 0.56, 0.86, 1.0);
	cairo_move_to(cr, sol_x + 12.0, orta_y + 24.0);
	cairo_show_text(cr, "ŞU AN GÖRDÜĞÜ");

	{
		double gx = sol_x + 12.0;
		double gy = orta_y + 34.0;
		double gw = sol_w - 24.0;
		double gh = (gw * (double)ekran_y) / (double)ekran_g;
		if (gh > orta_h - 94.0) {
			gh = orta_h - 94.0;
			gw = (gh * (double)ekran_g) / (double)ekran_y;
		}
		if (son_pkt != NULL) {
			bgra_kutuya_ciz(cr, onizleme_bgra, ekran_g, ekran_y,
					gx, gy, gw, gh, son_pkt,
					son_tik_var, son_tik_x, son_tik_y);
		} else {
			cairo_set_source_rgb(cr, 0.04, 0.06, 0.09);
			cairo_rectangle(cr, gx, gy, gw, gh);
			cairo_fill(cr);
			cairo_set_source_rgb(cr, 0.65, 0.74, 0.84);
			cairo_select_font_face(cr, "DejaVu Sans",
					       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
			cairo_set_font_size(cr, 14.0);
			cairo_move_to(cr, gx + 20.0, gy + gh / 2.0);
			cairo_show_text(cr, "Göz akışı bekleniyor...");
		}

		/* Altında tek sade durum satırı (sıfır metrik!) */
		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
		cairo_set_font_size(cr, 13.0);
		cairo_set_source_rgb(cr, 0.90, 0.94, 0.98);

		{
			const echo_zincir_halkasi *son_har = NULL;
			if (p2->aktif_zincir_var) {
				const echo_deneyim_zinciri *az = &p2->zincirler[p2->aktif_zincir_indisi];
				size_t hi;
				for (hi = az->halka_sayisi; hi > 0; hi--) {
					if (az->halkalar[hi - 1].tur == ECHO_HALKA_HAREKET &&
					    az->halkalar[hi - 1].hareket_mevcut) {
						son_har = &az->halkalar[hi - 1];
						break;
					}
				}
			}
			if (son_har != NULL) {
				char hm[96];
				echo_el_olay_metin(&son_har->hareket, hm, sizeof(hm));
				snprintf(satir, sizeof(satir), "Son yapılan hareket: %s", hm);
			} else {
				snprintf(satir, sizeof(satir), "Son yapılan hareket: Henüz yok");
			}
			cairo_move_to(cr, sol_x + 12.0, gy + gh + 24.0);
			cairo_show_text(cr, satir);
		}

		cairo_set_source_rgb(cr, 0.72, 0.84, 0.92);
		if (son_pkt != NULL && !son_pkt->durgun && son_pkt->degisen_parca_sayisi > 0) {
			snprintf(satir, sizeof(satir), "Ekranda değişen yerler sarı çerçeveyle işaretli.");
		} else if (son_pkt != NULL) {
			snprintf(satir, sizeof(satir), "Ekran şu an sakin.");
		} else {
			snprintf(satir, sizeof(satir), "Göz ve El akışı bağlandığında görüntü burada akar.");
		}
		cairo_move_to(cr, sol_x + 12.0, gy + gh + 46.0);
		cairo_show_text(cr, satir);
	}
	cairo_restore(cr);

	/* ================= SAĞ BLOK: AKLINA GELEN ESKİ AN ================= */
	cairo_set_source_rgb(cr, 0.08, 0.11, 0.16);
	cairo_rectangle(cr, sag_x, orta_y, sag_w, orta_h);
	cairo_fill(cr);
	cairo_set_line_width(cr, hatirlama_var ? 2.0 : 1.0);
	if (hatirlama_var) {
		cairo_set_source_rgb(cr, 0.24, 0.92, 0.56);
	} else {
		cairo_set_source_rgb(cr, 0.34, 0.42, 0.52);
	}
	cairo_rectangle(cr, sag_x, orta_y, sag_w, orta_h);
	cairo_stroke(cr);

	kirp_baslat(cr, sag_x + 8.0, orta_y + 4.0, sag_w - 16.0, orta_h - 8.0);
	if (!hatirlama_var) {
		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(cr, 13.0);
		cairo_set_source_rgb(cr, 0.64, 0.74, 0.84);
		cairo_move_to(cr, sag_x + 12.0, orta_y + 24.0);
		cairo_show_text(cr, "AKLINA GELEN ESKİ AN");

		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
		cairo_set_font_size(cr, 15.0);
		cairo_set_source_rgb(cr, 0.80, 0.86, 0.92);
		cairo_move_to(cr, sag_x + 28.0, orta_y + orta_h / 2.0 - 10.0);
		cairo_show_text(cr, "Buna benzer bir an daha önce yaşanmadı.");

		cairo_set_font_size(cr, 12.0);
		cairo_set_source_rgb(cr, 0.56, 0.66, 0.76);
		cairo_move_to(cr, sag_x + 28.0, orta_y + orta_h / 2.0 + 18.0);
		cairo_show_text(cr, "Zorla eşleştirme yapılmıyor; yaşanan her an hafızada saklanıyor.");
	} else {
		const echo_uyanan_zincir *u = &p2->son_hatirlama.uyananlar[0];
		const echo_zincir_halkasi *eski_h = NULL;
		const echo_zincir_halkasi *sonraki_h = NULL;
		const echo_zincir_halkasi *sonraki_har = NULL;
		const echo_zincir_halkasi *onceki_h = NULL;
		const echo_zincir_halkasi *onceki_har = NULL;
		size_t ti_eski = p2->zaman_cizgisi_sayisi;
		size_t ti_simdi = p2->zaman_cizgisi_sayisi;
		size_t ti;
		uint64_t ne_kadar_once = 0;

		/* Küresel zaman çizgisinde hatırlanan eski anı ve şimdiki son gözlemi bul */
		for (ti = p2->zaman_cizgisi_sayisi; ti > 0; ti--) {
			const echo_zincir_halkasi *th = zc_halka_getir(p2, ti - 1);
			if (th == NULL) {
				continue;
			}
			if (ti_simdi == p2->zaman_cizgisi_sayisi &&
			    th->tur == ECHO_HALKA_GOZLEM && th->gozlem_mevcut) {
				ti_simdi = ti - 1;
			}
			if (eski_h == NULL && th->halka_no == u->en_yakin_halka_no) {
				eski_h = th;
				ti_eski = ti - 1;
			}
		}

		if (eski_h != NULL && eski_h->gozlem_mevcut && ti_eski < ti_simdi) {
			/*
			 * Düzeltme 2 — SONRASINDA NE OLMUŞTU?:
			 *   Eski andan sonra (şimdiki ana girmeden) araya giren ilk bambaşka
			 *   sahne (ti_vadi) bulunur. Eğer eski an ile o bambaşka sahne arasında
			 *   (ör. A -> B -> C akışında B!) eski andan belirgin ayrışan bir ara
			 *   sahne varsa öncelikle o (B) gösterilir; yoksa doğrudan ilk farklı
			 *   devam sahnesi gösterilir.
			 */
			size_t ti_vadi = ti_simdi;
			size_t ti_sonraki = ti_simdi;
			double en_dusuk_yakinlik = 1.0;

			for (ti = ti_eski + 1; ti < ti_simdi; ti++) {
				const echo_zincir_halkasi *cand = zc_halka_getir(p2, ti);
				if (cand == NULL || cand->tur != ECHO_HALKA_GOZLEM ||
				    !cand->gozlem_mevcut) {
					continue;
				}
				if (echo_parca2_sahne_baska_baglam_mi(&eski_h->gozlem.genel_sahne,
								      &cand->gozlem.genel_sahne)) {
					ti_vadi = ti;
					break;
				}
			}

			/*
			 * Eski an ile ti_vadi arasındaki gerçek ara aşamayı (ör. A -> B -> C'de B)
			 * sabit eşik olmadan, eski an ile ti_vadi arasındaki ölçülen orta nokta
			 * üzerinden seç: A içi ufak kıpırtılar elenir, gerçek B penceresi yakalanır;
			 * B zaten tam ayrı bir sahne ise doğrudan ti_vadi (B) gösterilir.
			 */
			if (ti_vadi < ti_simdi) {
				const echo_zincir_halkasi *vadi_h = zc_halka_getir(p2, ti_vadi);
				double y_vadi = (vadi_h != NULL && vadi_h->gozlem_mevcut)
					? echo_parca2_icerik_yakinligi(&eski_h->gozlem.genel_sahne,
								       &vadi_h->gozlem.genel_sahne).ham_yakinlik_derecesi
					: 0.0;
				double orta_nokta = (1.0 + y_vadi) / 2.0;

				for (ti = ti_eski + 1; ti < ti_vadi; ti++) {
					const echo_zincir_halkasi *cand = zc_halka_getir(p2, ti);
					echo_yakinlik_olcusu yo;
					if (cand == NULL || cand->tur != ECHO_HALKA_GOZLEM ||
					    !cand->gozlem_mevcut) {
						continue;
					}
					yo = echo_parca2_icerik_yakinligi(&eski_h->gozlem.genel_sahne,
									  &cand->gozlem.genel_sahne);
					if (yo.ham_yakinlik_derecesi <= orta_nokta &&
					    yo.ham_yakinlik_derecesi < en_dusuk_yakinlik) {
						en_dusuk_yakinlik = yo.ham_yakinlik_derecesi;
						sonraki_h = cand;
						ti_sonraki = ti;
					}
				}
				if (sonraki_h == NULL && vadi_h != NULL) {
					sonraki_h = vadi_h;
					ti_sonraki = ti_vadi;
					/* Yeni bir El hareketi başlamadan önce pencere açılışı tam oturduysa onu göster */
					for (ti = ti_vadi + 1; ti < ti_simdi; ti++) {
						const echo_zincir_halkasi *nh = zc_halka_getir(p2, ti);
						if (nh == NULL) {
							continue;
						}
						if (nh->tur == ECHO_HALKA_HAREKET) {
							break;
						}
						if (nh->tur != ECHO_HALKA_GOZLEM || !nh->gozlem_mevcut) {
							continue;
						}
						if (!echo_parca2_sahne_baska_baglam_mi(
							&vadi_h->gozlem.genel_sahne,
							&nh->gozlem.genel_sahne) &&
						    echo_parca2_sahne_baska_baglam_mi(
							&eski_h->gozlem.genel_sahne,
							&nh->gozlem.genel_sahne)) {
							sonraki_h = nh;
							ti_sonraki = ti;
						} else {
							break;
						}
					}
				}
			} else {
				for (ti = ti_eski + 1; ti < ti_simdi; ti++) {
					const echo_zincir_halkasi *cand = zc_halka_getir(p2, ti);
					echo_yakinlik_olcusu yo;
					if (cand == NULL || cand->tur != ECHO_HALKA_GOZLEM ||
					    !cand->gozlem_mevcut) {
						continue;
					}
					yo = echo_parca2_icerik_yakinligi(&eski_h->gozlem.genel_sahne,
									  &cand->gozlem.genel_sahne);
					if (yo.ham_yakinlik_derecesi < en_dusuk_yakinlik) {
						en_dusuk_yakinlik = yo.ham_yakinlik_derecesi;
						sonraki_h = cand;
						ti_sonraki = ti;
					}
				}
			}

			if (sonraki_h != NULL && ti_sonraki > ti_eski) {
				sonraki_har = aradaki_baskin_hareketi_bul(p2, ti_eski + 1, ti_sonraki);
			}

			/* ÖNCESİNDE NE VARDI?: Eski andan önceki ilk farklı sahne */
			{
				size_t ti_onceki = ti_eski;
				const echo_zincir_halkasi *yedek_onceki = NULL;
				size_t ti_yedek = ti_eski;

				for (ti = ti_eski; ti > 0; ti--) {
					const echo_zincir_halkasi *cand = zc_halka_getir(p2, ti - 1);
					if (cand == NULL || cand->tur != ECHO_HALKA_GOZLEM ||
					    !cand->gozlem_mevcut) {
						continue;
					}
					if (echo_parca2_sahne_baska_baglam_mi(&eski_h->gozlem.genel_sahne,
									      &cand->gozlem.genel_sahne)) {
						onceki_h = cand;
						ti_onceki = ti - 1;
						break;
					}
					if (yedek_onceki == NULL) {
						echo_yakinlik_olcusu yo = echo_parca2_icerik_yakinligi(
							&eski_h->gozlem.genel_sahne,
							&cand->gozlem.genel_sahne);
						if (yo.ham_yakinlik_derecesi < 1.0) {
							yedek_onceki = cand;
							ti_yedek = ti - 1;
						}
					}
				}
				if (onceki_h == NULL && yedek_onceki != NULL) {
					onceki_h = yedek_onceki;
					ti_onceki = ti_yedek;
				}
				if (onceki_h != NULL && ti_onceki < ti_eski) {
					onceki_har = aradaki_baskin_hareketi_bul(p2, ti_onceki + 1, ti_eski);
				}
			}
		}

		if (simdi.tekduze_ns >= u->en_yakin_halka_zamani.tekduze_ns) {
			ne_kadar_once = simdi.tekduze_ns - u->en_yakin_halka_zamani.tekduze_ns;
		}
		sure_kisa_bicimle(ne_kadar_once, sure_metni, sizeof(sure_metni));

		/* Üst kutu: Hatırlanan eski anın GERÇEK görüntüsü */
		cairo_select_font_face(cr, "DejaVu Sans",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(cr, 13.0);
		cairo_set_source_rgb(cr, 0.34, 0.96, 0.64);
		snprintf(satir, sizeof(satir), "AKLINA GELEN ESKİ AN  (%s önce)", sure_metni);
		cairo_move_to(cr, sag_x + 12.0, orta_y + 24.0);
		cairo_show_text(cr, satir);

		{
			double kh1 = (orta_h - 102.0) / 2.0;
			double kw1 = (kh1 * (double)ekran_g) / (double)ekran_y;
			double kx1 = sag_x + (sag_w - kw1) / 2.0;
			double ky1 = orta_y + 32.0;

			if (goruntu_arsivi_ac_bgra(arsiv, u->en_yakin_halka_no,
						   arsiv->gecici_bgra, ekran_g, ekran_y)) {
				bgra_kutuya_ciz(cr, arsiv->gecici_bgra, ekran_g, ekran_y,
						kx1, ky1, kw1, kh1,
						(eski_h != NULL && eski_h->gozlem_mevcut) ? &eski_h->gozlem : NULL,
						0, 0, 0);
			} else {
				cairo_set_source_rgb(cr, 0.05, 0.07, 0.11);
				cairo_rectangle(cr, kx1, ky1, kw1, kh1);
				cairo_fill(cr);
			}

			if (onceki_h != NULL && sonraki_h != NULL) {
				/* İkisi birden varsa: Sol alt ÖNCESİNDE NE VARDI?, Sağ alt SONRASINDA NE OLMUŞTU? */
				double kart_w = (sag_w - 36.0) / 2.0;
				double sol_kx = sag_x + 12.0;
				double sag_kx = sol_kx + kart_w + 12.0;
				double bas_y = ky1 + kh1 + 22.0;
				double har_y = bas_y + 16.0;
				double img_y = har_y + 8.0;
				double img_h = orta_y + orta_h - img_y - 10.0;
				double img_w = (img_h * (double)ekran_g) / (double)ekran_y;
				if (img_w > kart_w) {
					img_w = kart_w;
					img_h = (img_w * (double)ekran_y) / (double)ekran_g;
				}

				/* Sol kart: ÖNCESİNDE NE VARDI? */
				{
					uint64_t f_ns = (eski_h->zaman.tekduze_ns >= onceki_h->zaman.tekduze_ns)
						? (eski_h->zaman.tekduze_ns - onceki_h->zaman.tekduze_ns) : 0ULL;
					sure_kisa_bicimle(f_ns, sure_metni, sizeof(sure_metni));
					kirp_baslat(cr, sol_kx, bas_y - 14.0, kart_w, img_y - bas_y + img_h + 18.0);
					cairo_select_font_face(cr, "DejaVu Sans",
							       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
					cairo_set_font_size(cr, 11.5);
					cairo_set_source_rgb(cr, 0.62, 0.84, 1.0);
					snprintf(satir, sizeof(satir), "ÖNCESİNDE NE VARDI? (%s önce)", sure_metni);
					cairo_move_to(cr, sol_kx, bas_y);
					cairo_show_text(cr, satir);

					cairo_select_font_face(cr, "DejaVu Sans",
							       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
					cairo_set_font_size(cr, 10.5);
					cairo_set_source_rgb(cr, 0.96, 0.82, 0.42);
					if (onceki_har != NULL) {
						char hm[96];
						echo_el_olay_metin(&onceki_har->hareket, hm, sizeof(hm));
						snprintf(satir, sizeof(satir), "Önceki: %s", hm);
					} else {
						snprintf(satir, sizeof(satir), "Önceki sahneden geliş:");
					}
					cairo_move_to(cr, sol_kx, har_y);
					cairo_show_text(cr, satir);

					if (goruntu_arsivi_ac_bgra(arsiv, onceki_h->halka_no,
								   arsiv->gecici_bgra, ekran_g, ekran_y)) {
						bgra_kutuya_ciz(cr, arsiv->gecici_bgra, ekran_g, ekran_y,
								sol_kx + (kart_w - img_w) / 2.0, img_y,
								img_w, img_h,
								onceki_h->gozlem_mevcut ? &onceki_h->gozlem : NULL,
								0, 0, 0);
					}
					cairo_restore(cr);
				}

				/* Sağ kart: SONRASINDA NE OLMUŞTU? */
				{
					uint64_t f_ns = (sonraki_h->zaman.tekduze_ns >= eski_h->zaman.tekduze_ns)
						? (sonraki_h->zaman.tekduze_ns - eski_h->zaman.tekduze_ns) : 0ULL;
					sure_kisa_bicimle(f_ns, sure_metni, sizeof(sure_metni));
					kirp_baslat(cr, sag_kx, bas_y - 14.0, kart_w, img_y - bas_y + img_h + 18.0);
					cairo_select_font_face(cr, "DejaVu Sans",
							       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
					cairo_set_font_size(cr, 11.5);
					cairo_set_source_rgb(cr, 0.36, 0.96, 0.66);
					snprintf(satir, sizeof(satir), "SONRASINDA NE OLMUŞTU? (%s sonra)", sure_metni);
					cairo_move_to(cr, sag_kx, bas_y);
					cairo_show_text(cr, satir);

					cairo_select_font_face(cr, "DejaVu Sans",
							       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
					cairo_set_font_size(cr, 10.5);
					cairo_set_source_rgb(cr, 1.0, 0.86, 0.38);
					if (sonraki_har != NULL) {
						char hm[96];
						echo_el_olay_metin(&sonraki_har->hareket, hm, sizeof(hm));
						snprintf(satir, sizeof(satir), "Ardından: %s", hm);
					} else if (u->hareket_ortusmesi_var) {
						char hm[96];
						echo_el_olay_metin(&u->ortusen_hareket, hm, sizeof(hm));
						snprintf(satir, sizeof(satir), "O an: %s", hm);
					} else {
						snprintf(satir, sizeof(satir), "Ardından gelen sahne:");
					}
					cairo_move_to(cr, sag_kx, har_y);
					cairo_show_text(cr, satir);

					if (goruntu_arsivi_ac_bgra(arsiv, sonraki_h->halka_no,
								   arsiv->gecici_bgra, ekran_g, ekran_y)) {
						bgra_kutuya_ciz(cr, arsiv->gecici_bgra, ekran_g, ekran_y,
								sag_kx + (kart_w - img_w) / 2.0, img_y,
								img_w, img_h,
								sonraki_h->gozlem_mevcut ? &sonraki_h->gozlem : NULL,
								0, 0, 0);
					}
					cairo_restore(cr);
				}
			} else {
				/* Tek alt kart: SONRASINDA NE OLMUŞTU? (öncelikli) veya ÖNCESİNDE NE VARDI? */
				const echo_zincir_halkasi *tek_h = (sonraki_h != NULL) ? sonraki_h : onceki_h;
				const echo_zincir_halkasi *tek_har = (sonraki_h != NULL) ? sonraki_har : onceki_har;
				int sonraki_mi = (sonraki_h != NULL);
				double ara_y = ky1 + kh1 + 22.0;
				double ky2 = ara_y + 26.0;

				cairo_select_font_face(cr, "DejaVu Sans",
						       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
				cairo_set_font_size(cr, 12.5);
				cairo_set_source_rgb(cr, 1.0, 0.84, 0.36);
				if (tek_har != NULL) {
					char hm[96];
					echo_el_olay_metin(&tek_har->hareket, hm, sizeof(hm));
					snprintf(satir, sizeof(satir),
						 sonraki_mi ? "Ardından yapılan: %s" : "Buna yol açan: %s",
						 hm);
				} else if (u->hareket_ortusmesi_var) {
					char hm[96];
					echo_el_olay_metin(&u->ortusen_hareket, hm, sizeof(hm));
					snprintf(satir, sizeof(satir), "O anki hareket: %s", hm);
				} else {
					snprintf(satir, sizeof(satir),
						 sonraki_mi ? "Ardından olan değişim:" : "Öncesindeki görüntü:");
				}
				cairo_move_to(cr, sag_x + 12.0, ara_y);
				cairo_show_text(cr, satir);

				cairo_select_font_face(cr, "DejaVu Sans",
						       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
				cairo_set_font_size(cr, 12.5);
				if (sonraki_mi) {
					cairo_set_source_rgb(cr, 0.36, 0.96, 0.66);
				} else {
					cairo_set_source_rgb(cr, 0.62, 0.86, 1.0);
				}
				if (tek_h != NULL && eski_h != NULL) {
					uint64_t fark_ns = sonraki_mi
						? (tek_h->zaman.tekduze_ns >= eski_h->zaman.tekduze_ns
							? tek_h->zaman.tekduze_ns - eski_h->zaman.tekduze_ns : 0ULL)
						: (eski_h->zaman.tekduze_ns >= tek_h->zaman.tekduze_ns
							? eski_h->zaman.tekduze_ns - tek_h->zaman.tekduze_ns : 0ULL);
					sure_kisa_bicimle(fark_ns, sure_metni, sizeof(sure_metni));
					snprintf(satir, sizeof(satir),
						 sonraki_mi ? "SONRASINDA NE OLMUŞTU?  (%s sonra)"
							    : "ÖNCESİNDE NE VARDI?  (%s önce)",
						 sure_metni);
					cairo_move_to(cr, sag_x + 12.0, ky2 - 6.0);
					cairo_show_text(cr, satir);

					if (goruntu_arsivi_ac_bgra(arsiv, tek_h->halka_no,
								   arsiv->gecici_bgra, ekran_g, ekran_y)) {
						bgra_kutuya_ciz(cr, arsiv->gecici_bgra, ekran_g, ekran_y,
								kx1, ky2, kw1, kh1,
								tek_h->gozlem_mevcut ? &tek_h->gozlem : NULL,
								0, 0, 0);
					}
				} else {
					cairo_move_to(cr, sag_x + 12.0, ky2 + 24.0);
					cairo_set_source_rgb(cr, 0.70, 0.78, 0.86);
					cairo_show_text(cr, "Bu an o deneyimin tek görsel adımıydı.");
				}
			}
		}
	}
	cairo_restore(cr);

	/* ============= ALT ŞERİT: YAŞANAN SON ANLAR (FİLM ŞERİDİ) ============= */
	cairo_set_source_rgb(cr, 0.08, 0.11, 0.16);
	cairo_rectangle(cr, 16.0, serit_y, pw - 32.0, serit_h);
	cairo_fill(cr);
	cairo_set_line_width(cr, 1.0);
	cairo_set_source_rgb(cr, 0.26, 0.44, 0.62);
	cairo_rectangle(cr, 16.0, serit_y, pw - 32.0, serit_h);
	cairo_stroke(cr);

	kirp_baslat(cr, 24.0, serit_y + 4.0, pw - 48.0, serit_h - 8.0);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 12.5);
	cairo_set_source_rgb(cr, 0.64, 0.84, 0.98);
	cairo_move_to(cr, 28.0, serit_y + 20.0);
	cairo_show_text(cr, "YAŞANAN SON ANLAR");

	if (p2->zaman_cizgisi_sayisi > 0) {
		size_t zc_indisleri[4];
		size_t g_sayi = 0;
		size_t ti;
		size_t k;

		for (ti = p2->zaman_cizgisi_sayisi; ti > 0 && g_sayi < 4u; ti--) {
			const echo_zaman_cizgisi_girdisi *g = &p2->zaman_cizgisi[ti - 1];
			if (g->tur == ECHO_HALKA_GOZLEM &&
			    g->zincir_indisi < p2->zincir_sayisi &&
			    g->halka_indisi < p2->zincirler[g->zincir_indisi].halka_sayisi &&
			    p2->zincirler[g->zincir_indisi].halkalar[g->halka_indisi].gozlem_mevcut) {
				zc_indisleri[g_sayi++] = ti - 1;
			}
		}
		/* Kronolojik sıraya çevir */
		for (k = 0; k < g_sayi / 2u; k++) {
			size_t tmp = zc_indisleri[k];
			zc_indisleri[k] = zc_indisleri[g_sayi - 1u - k];
			zc_indisleri[g_sayi - 1u - k] = tmp;
		}

		for (k = 0; k < g_sayi; k++) {
			const echo_zaman_cizgisi_girdisi *eg = &p2->zaman_cizgisi[zc_indisleri[k]];
			const echo_zincir_halkasi *gh =
				&p2->zincirler[eg->zincir_indisi].halkalar[eg->halka_indisi];
			double kw = 192.0;
			double kh = 120.0;
			double kx = 28.0 + (double)k * 310.0;
			double ky = serit_y + 28.0;

			if (goruntu_arsivi_ac_bgra(arsiv, gh->halka_no,
						   arsiv->gecici_bgra, ekran_g, ekran_y)) {
				bgra_kutuya_ciz(cr, arsiv->gecici_bgra, ekran_g, ekran_y,
						kx, ky, kw, kh, &gh->gozlem, 0, 0, 0);
			}

			/* İki kare arasında ok, hareket ve geçen süre */
			if (k + 1 < g_sayi) {
				const echo_zaman_cizgisi_girdisi *sg = &p2->zaman_cizgisi[zc_indisleri[k + 1]];
				const echo_zincir_halkasi *sonraki_g =
					&p2->zincirler[sg->zincir_indisi].halkalar[sg->halka_indisi];
				const echo_zincir_halkasi *ara_har = NULL;
				size_t ai;
				double ox0 = kx + kw + 6.0;
				double ox1 = kx + 304.0;
				double oy = ky + kh / 2.0;
				uint64_t dt = (sonraki_g->zaman.tekduze_ns >= gh->zaman.tekduze_ns)
					? (sonraki_g->zaman.tekduze_ns - gh->zaman.tekduze_ns) : 0ULL;

				for (ai = zc_indisleri[k] + 1; ai < zc_indisleri[k + 1]; ai++) {
					const echo_zaman_cizgisi_girdisi *ag = &p2->zaman_cizgisi[ai];
					if (ag->tur == ECHO_HALKA_HAREKET &&
					    ag->zincir_indisi < p2->zincir_sayisi &&
					    ag->halka_indisi < p2->zincirler[ag->zincir_indisi].halka_sayisi &&
					    p2->zincirler[ag->zincir_indisi].halkalar[ag->halka_indisi].hareket_mevcut) {
						ara_har = &p2->zincirler[ag->zincir_indisi].halkalar[ag->halka_indisi];
						break;
					}
				}

				cairo_set_line_width(cr, 2.0);
				cairo_set_source_rgb(cr, 0.50, 0.78, 0.96);
				cairo_move_to(cr, ox0, oy);
				cairo_line_to(cr, ox1, oy);
				cairo_move_to(cr, ox1 - 8.0, oy - 5.0);
				cairo_line_to(cr, ox1, oy);
				cairo_line_to(cr, ox1 - 8.0, oy + 5.0);
				cairo_stroke(cr);

				sure_kisa_bicimle(dt, sure_metni, sizeof(sure_metni));
				cairo_select_font_face(cr, "DejaVu Sans",
						       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
				cairo_set_font_size(cr, 10.0);
				cairo_set_source_rgb(cr, 0.86, 0.92, 0.98);
				cairo_move_to(cr, ox0 + 2.0, oy - 10.0);
				cairo_show_text(cr, sure_metni);

				if (ara_har != NULL) {
					char hm[64];
					hareket_kisa_metin(&ara_har->hareket, hm, sizeof(hm));
					cairo_set_source_rgb(cr, 1.0, 0.82, 0.36);
					kirp_baslat(cr, ox0, oy + 4.0, ox1 - ox0, 22.0);
					cairo_move_to(cr, ox0 + 1.0, oy + 17.0);
					cairo_show_text(cr, hm);
					cairo_restore(cr);
				}
			}
		}
	}
	cairo_restore(cr);

	/* Alt kısayol çubuğu */
	kirp_baslat(cr, 12.0, ph - alt_bar_h, pw - 24.0, alt_bar_h);
	cairo_select_font_face(cr, "DejaVu Sans",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 12.0);
	cairo_set_source_rgb(cr, 0.64, 0.76, 0.88);
	cairo_move_to(cr, 16.0, ph - 10.0);
	cairo_show_text(cr, "[D] Sayısal ayrıntıları aç/kapat   [N] Yeni zincir   [C] Anı kaydet   [Q / Esc] Kaydet ve çık");
	cairo_restore(cr);
}

static void canli_zincir_paneli_ciz(cairo_t *cr, double pw, double ph,
				    int32_t ekran_g, int32_t ekran_y,
				    const uint8_t *onizleme_bgra,
				    const echo_parca2_motor *p2,
				    const echo_algi_paketi *son_pkt,
				    int son_tik_var, int32_t son_tik_x, int32_t son_tik_y)
{
	char satir[320];
	char sure_metni[96];
	const echo_zincir_halkasi *son = echo_parca2_son_halka(p2);
	echo_zaman simdi = (son != NULL) ? son->zaman : echo_zaman_simdi();

	double ust_h = 62.0;
	double onizleme_x = 16.0;
	double onizleme_y = ust_h + 8.0;
	double onizleme_w = 480.0;
	double onizleme_h = 300.0;

	double sag_x = onizleme_x + onizleme_w + 16.0;
	double sag_w = pw - sag_x - 16.0;

	double alt_y = onizleme_y + onizleme_h + 16.0;
	double alt_h = ph - alt_y - 36.0;
	double sol_alt_w = (pw - 48.0) / 2.0;
	double sag_alt_x = 16.0 + sol_alt_w + 16.0;
	double sag_alt_w = pw - sag_alt_x - 16.0;

	double y_imlec;
	size_t i;

	/* Koyu arka plan */
	cairo_set_source_rgb(cr, 0.05, 0.07, 0.10);
	cairo_rectangle(cr, 0.0, 0.0, pw, ph);
	cairo_fill(cr);

	/* Dış çerçeve */
	cairo_set_line_width(cr, 2.0);
	if (p2->son_hatirlama.uyanan_sayisi > 0) {
		cairo_set_source_rgb(cr, 0.22, 0.92, 0.56);
	} else if (son_pkt != NULL && !son_pkt->durgun) {
		cairo_set_source_rgb(cr, 1.0, 0.52, 0.20);
	} else {
		cairo_set_source_rgb(cr, 0.26, 0.66, 0.94);
	}
	cairo_rectangle(cr, 1.0, 1.0, pw - 2.0, ph - 2.0);
	cairo_stroke(cr);

	/* Üst şerit */
	kirp_baslat(cr, 12.0, 6.0, pw - 24.0, ust_h - 6.0);
	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 15.0);
	cairo_set_source_rgb(cr, 0.36, 0.95, 0.68);
	cairo_move_to(cr, 16.0, 26.0);
	cairo_show_text(cr, "echo Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama (Göz -> Sinaps -> ML)");

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 12.0);
	cairo_set_source_rgb(cr, 0.90, 0.94, 0.98);
	snprintf(satir, sizeof(satir),
		 "İnsan zamanı: %s   |   Makine zamanı: %llu ns   |   Göz retinası: %dx%d",
		 simdi.insan_zamani, (unsigned long long)simdi.makine_ns, ekran_g, ekran_y);
	cairo_move_to(cr, 16.0, 48.0);
	cairo_show_text(cr, satir);
	cairo_restore(cr);

	/* Sol üst: Yalnızca gerçek goz organından gelen retina önizlemesi */
	if (onizleme_bgra != NULL && son_pkt != NULL) {
		cairo_surface_t *ek_yuzey = cairo_image_surface_create_for_data(
			(unsigned char *)(uintptr_t)onizleme_bgra,
			CAIRO_FORMAT_ARGB32, ekran_g, ekran_y, ekran_g * 4);
		double sx = onizleme_w / (double)ekran_g;
		double sy = onizleme_h / (double)ekran_y;

		kirp_baslat(cr, onizleme_x, onizleme_y, onizleme_w, onizleme_h);
		cairo_translate(cr, onizleme_x, onizleme_y);
		cairo_scale(cr, sx, sy);
		cairo_set_source_surface(cr, ek_yuzey, 0.0, 0.0);
		cairo_paint(cr);

		if (son_pkt != NULL) {
			cairo_set_line_width(cr, 4.0);
			cairo_set_source_rgba(cr, 1.0, 0.84, 0.16, 0.95);
			for (i = 0; i < son_pkt->degisen_parca_sayisi; i++) {
				const echo_degisen_parca *dp = &son_pkt->degisen_parcalar[i];
				cairo_rectangle(cr, (double)dp->x, (double)dp->y,
						(double)dp->genislik, (double)dp->yukseklik);
				cairo_stroke(cr);
			}
		}
		if (son_tik_var) {
			cairo_set_line_width(cr, 6.0);
			cairo_set_source_rgba(cr, 1.0, 0.24, 0.22, 0.95);
			cairo_arc(cr, (double)son_tik_x, (double)son_tik_y, 26.0, 0.0, 6.2831853);
			cairo_stroke(cr);
		}
		cairo_restore(cr);
		cairo_surface_destroy(ek_yuzey);

		cairo_set_line_width(cr, 1.0);
		cairo_set_source_rgb(cr, 0.34, 0.46, 0.58);
		cairo_rectangle(cr, onizleme_x, onizleme_y, onizleme_w, onizleme_h);
		cairo_stroke(cr);
	}

	/* Sağ üst: Canlı zincir ağı (tam kırpmalı) */
	cairo_set_source_rgb(cr, 0.08, 0.11, 0.16);
	cairo_rectangle(cr, sag_x, onizleme_y, sag_w, onizleme_h);
	cairo_fill(cr);
	cairo_set_line_width(cr, 1.0);
	cairo_set_source_rgb(cr, 0.28, 0.54, 0.80);
	cairo_rectangle(cr, sag_x, onizleme_y, sag_w, onizleme_h);
	cairo_stroke(cr);

	kirp_baslat(cr, sag_x + 8.0, onizleme_y + 4.0, sag_w - 16.0, onizleme_h - 8.0);
	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 13.0);
	cairo_set_source_rgb(cr, 0.52, 0.84, 1.0);
	snprintf(satir, sizeof(satir),
		 "Canlı zincir ağı (%zu zincir, %zu halka — silme/budama yok)",
		 p2->zincir_sayisi, p2->zaman_cizgisi_sayisi);
	cairo_move_to(cr, sag_x + 12.0, onizleme_y + 24.0);
	cairo_show_text(cr, satir);

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 12.0);
	y_imlec = onizleme_y + 48.0;
	{
		size_t bas = (p2->zincir_sayisi > 5u) ? (p2->zincir_sayisi - 5u) : 0u;
		for (i = bas; i < p2->zincir_sayisi; i++) {
			const echo_deneyim_zinciri *z = &p2->zincirler[i];
			int etkin = (p2->aktif_zincir_var && i == p2->aktif_zincir_indisi);
			if (etkin) {
				cairo_set_source_rgb(cr, 0.42, 0.98, 0.66);
			} else {
				cairo_set_source_rgb(cr, 0.84, 0.88, 0.94);
			}
			snprintf(satir, sizeof(satir),
				 "Zincir #%llu: %zu halka (%zu gözlem, %zu hareket, %zu zenginleştirme)%s",
				 (unsigned long long)z->zincir_no,
				 z->halka_sayisi, z->gozlem_sayisi, z->hareket_sayisi,
				 z->toplam_zenginlestirme,
				 etkin ? " [Etkin]" : "");
			cairo_move_to(cr, sag_x + 12.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 21.0;
		}
	}

	/* Etkin zincirdeki son halkalar */
	if (p2->aktif_zincir_var) {
		const echo_deneyim_zinciri *az = &p2->zincirler[p2->aktif_zincir_indisi];
		size_t h_bas = (az->halka_sayisi > 5u) ? (az->halka_sayisi - 5u) : 0u;
		double ky = onizleme_y + 186.0;

		cairo_set_source_rgb(cr, 0.66, 0.80, 0.94);
		cairo_move_to(cr, sag_x + 12.0, ky - 8.0);
		cairo_show_text(cr, "Etkin zincirdeki son halkalar:");

		for (i = h_bas; i < az->halka_sayisi; i++) {
			const echo_zincir_halkasi *hh = &az->halkalar[i];
			double kx = sag_x + 12.0 + (double)(i - h_bas) * 142.0;
			if (kx + 132.0 > sag_x + sag_w - 8.0) break;

			if (hh->tur == ECHO_HALKA_HAREKET) {
				cairo_set_source_rgb(cr, 0.78, 0.28, 0.16);
			} else if (hh->gozlem_mevcut && !hh->gozlem.durgun) {
				cairo_set_source_rgb(cr, 0.14, 0.44, 0.68);
			} else {
				cairo_set_source_rgb(cr, 0.18, 0.24, 0.32);
			}
			cairo_rectangle(cr, kx, ky, 132.0, 96.0);
			cairo_fill(cr);

			kirp_baslat(cr, kx + 4.0, ky + 4.0, 124.0, 88.0);
			cairo_set_font_size(cr, 11.0);
			cairo_set_source_rgb(cr, 0.98, 0.99, 1.0);
			snprintf(satir, sizeof(satir), "#%llu %s",
				 (unsigned long long)hh->halka_no,
				 hh->tur == ECHO_HALKA_HAREKET ? "El" : "Göz");
			cairo_move_to(cr, kx + 8.0, ky + 20.0);
			cairo_show_text(cr, satir);

			if (hh->onceki_halka_var) {
				sure_kisa_bicimle(hh->onceki_halkadan_gecen_ns,
						  sure_metni, sizeof(sure_metni));
				snprintf(satir, sizeof(satir), "+%s", sure_metni);
			} else {
				snprintf(satir, sizeof(satir), "Başlangıç");
			}
			cairo_move_to(cr, kx + 8.0, ky + 42.0);
			cairo_show_text(cr, satir);

			if (hh->zenginlestirme_sayisi > 0) {
				cairo_set_source_rgb(cr, 1.0, 0.92, 0.36);
				snprintf(satir, sizeof(satir), "Zeng: %zu", hh->zenginlestirme_sayisi);
				cairo_move_to(cr, kx + 8.0, ky + 66.0);
				cairo_show_text(cr, satir);
			} else if (hh->tur == ECHO_HALKA_GOZLEM && hh->gozlem_mevcut) {
				snprintf(satir, sizeof(satir), "Parça: %zu",
					 hh->gozlem.degisen_parca_sayisi);
				cairo_move_to(cr, kx + 8.0, ky + 66.0);
				cairo_show_text(cr, satir);
			}
			cairo_restore(cr);
		}
	}
	cairo_restore(cr);

	/* Alt sol: Son halka olayı (tam kırpmalı) */
	cairo_set_source_rgb(cr, 0.08, 0.11, 0.16);
	cairo_rectangle(cr, 16.0, alt_y, sol_alt_w, alt_h);
	cairo_fill(cr);
	cairo_set_line_width(cr, 1.0);
	cairo_set_source_rgb(cr, 0.32, 0.56, 0.78);
	cairo_rectangle(cr, 16.0, alt_y, sol_alt_w, alt_h);
	cairo_stroke(cr);

	kirp_baslat(cr, 24.0, alt_y + 4.0, sol_alt_w - 16.0, alt_h - 8.0);
	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 13.0);
	cairo_set_source_rgb(cr, 1.0, 0.80, 0.34);
	cairo_move_to(cr, 28.0, alt_y + 24.0);
	cairo_show_text(cr, "Son halka olayı");

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 12.0);
	cairo_set_source_rgb(cr, 0.92, 0.95, 0.98);
	y_imlec = alt_y + 48.0;

	if (son == NULL) {
		cairo_move_to(cr, 28.0, y_imlec);
		cairo_show_text(cr, "Göz akışı bekleniyor...");
	} else {
		snprintf(satir, sizeof(satir), "Halka #%llu (Zincir #%zu, sıra %zu) — %s",
			 (unsigned long long)son->halka_no,
			 son->zincir_indisi + 1,
			 son->zincir_ici_indis + 1,
			 son->tur == ECHO_HALKA_GOZLEM ? "Görsel gözlem" : "Ham el hareketi");
		cairo_move_to(cr, 28.0, y_imlec);
		cairo_show_text(cr, satir);
		y_imlec += 22.0;

		if (son->tur == ECHO_HALKA_HAREKET && son->hareket_mevcut) {
			char hm[96];
			echo_el_olay_metin(&son->hareket, hm, sizeof(hm));
			snprintf(satir, sizeof(satir), "Ham hareket: %s", hm);
			cairo_move_to(cr, 28.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 22.0;
		} else if (son->tur == ECHO_HALKA_GOZLEM && son->gozlem_mevcut) {
			const echo_algi_paketi *gp = &son->gozlem;

			if (son->ilgili_hareket_var) {
				echo_parca2_sure_bicimle(son->son_hareketten_gecen_ns,
							 sure_metni, sizeof(sure_metni));
				snprintf(satir, sizeof(satir),
					 "Hareketten geçen gerçek süre: %s", sure_metni);
			} else {
				snprintf(satir, sizeof(satir),
					 "Hareketten geçen gerçek süre: Öncesinde hareket yok");
			}
			cairo_move_to(cr, 28.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 22.0;

			snprintf(satir, sizeof(satir),
				 "Değişen parçalar: %zu | Değişen piksel: %llu | Şiddet: %.2f",
				 gp->degisen_parca_sayisi,
				 (unsigned long long)gp->toplam_degisen_piksel,
				 gp->genel_degisim_siddeti);
			cairo_move_to(cr, 28.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 22.0;

			snprintf(satir, sizeof(satir),
				 "Genel sahne: kenar=%.2f | anahtar=%zu | kıyaslanan=%zu",
				 gp->genel_sahne.kenar_enerjisi,
				 gp->genel_sahne.anahtar_nokta_sayisi,
				 son->eslesme_sayisi);
			cairo_move_to(cr, 28.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 22.0;

			if (gp->eylem_karsilastirma.mevcut) {
				const echo_eylem_karsilastirma *ek = &gp->eylem_karsilastirma;
				cairo_set_source_rgb(cr, 0.56, 0.94, 0.72);
				snprintf(satir, sizeof(satir),
					 "İlk sahneye göre: yeni=%zu | kaybolan=%zu | sabit=%zu",
					 ek->sahne_farki.yeni_beliren_yapi,
					 ek->sahne_farki.kaybolan_yapi,
					 ek->sahne_farki.sabit_kalan_yapi);
				cairo_move_to(cr, 28.0, y_imlec);
				cairo_show_text(cr, satir);
				y_imlec += 22.0;
			}
		}

		/* Etkin zincirdeki geriye dönük zenginleştirilmiş son hareket halkası */
		if (p2->aktif_zincir_var) {
			const echo_deneyim_zinciri *az = &p2->zincirler[p2->aktif_zincir_indisi];
			size_t hi_t;
			for (hi_t = az->halka_sayisi; hi_t > 0; hi_t--) {
				const echo_zincir_halkasi *zh = &az->halkalar[hi_t - 1];
				if (zh->tur == ECHO_HALKA_HAREKET && zh->zenginlestirme_sayisi > 0) {
					const echo_zenginlestirme_kaydi *zk =
						&zh->zenginlestirmeler[zh->zenginlestirme_sayisi - 1];
					cairo_set_source_rgb(cr, 1.0, 0.92, 0.42);
					snprintf(satir, sizeof(satir),
						 "Geriye dönük zenginleştirme (Halka #%llu, %zu kayıt):",
						 (unsigned long long)zh->halka_no,
						 zh->zenginlestirme_sayisi);
					cairo_move_to(cr, 28.0, y_imlec);
					cairo_show_text(cr, satir);
					y_imlec += 21.0;

					snprintf(satir, sizeof(satir),
						 "  yeni=%zu, kaybolan=%zu, sabit=%zu (piksel=%llu)",
						 zk->ilk_sahneye_gore_fark.yeni_beliren_yapi,
						 zk->ilk_sahneye_gore_fark.kaybolan_yapi,
						 zk->ilk_sahneye_gore_fark.sabit_kalan_yapi,
						 (unsigned long long)zk->referansa_gore_degisen_px);
					cairo_move_to(cr, 28.0, y_imlec);
					cairo_show_text(cr, satir);
					break;
				}
			}
		}
	}
	cairo_restore(cr);

	/* Alt sağ: Şu an uyanan zincirler (tam kırpmalı) */
	cairo_set_source_rgb(cr, 0.08, 0.11, 0.16);
	cairo_rectangle(cr, sag_alt_x, alt_y, sag_alt_w, alt_h);
	cairo_fill(cr);
	cairo_set_line_width(cr, 1.0);
	if (p2->son_hatirlama.uyanan_sayisi > 0) {
		cairo_set_source_rgb(cr, 0.24, 0.92, 0.56);
	} else {
		cairo_set_source_rgb(cr, 0.42, 0.50, 0.60);
	}
	cairo_rectangle(cr, sag_alt_x, alt_y, sag_alt_w, alt_h);
	cairo_stroke(cr);

	kirp_baslat(cr, sag_alt_x + 8.0, alt_y + 4.0, sag_alt_w - 16.0, alt_h - 8.0);
	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 13.0);
	cairo_set_source_rgb(cr, 0.36, 0.96, 0.64);
	snprintf(satir, sizeof(satir), "Şu an uyanan zincirler (%zu adet)",
		 p2->son_hatirlama.uyanan_sayisi);
	cairo_move_to(cr, sag_alt_x + 12.0, alt_y + 24.0);
	cairo_show_text(cr, satir);

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 12.0);
	y_imlec = alt_y + 48.0;

	if (p2->son_hatirlama.uyanan_sayisi == 0) {
		cairo_set_source_rgb(cr, 0.78, 0.84, 0.90);
		cairo_move_to(cr, sag_alt_x + 12.0, y_imlec);
		cairo_show_text(cr, "Örtüşen geçmiş zincir yok (hatırlamama korundu).");
		y_imlec += 22.0;
		cairo_move_to(cr, sag_alt_x + 12.0, y_imlec);
		cairo_show_text(cr, "Zorla eşleştirme yapılmadı, hiçbir kayıt silinmedi.");
	} else {
		for (i = 0; i < p2->son_hatirlama.uyanan_sayisi && i < 4u; i++) {
			const echo_uyanan_zincir *u = &p2->son_hatirlama.uyananlar[i];
			cairo_set_source_rgb(cr, 0.94, 0.98, 1.0);
			snprintf(satir, sizeof(satir),
				 "%zu. Zincir #%llu (Halka #%llu) | Ham yakınlık: %.4f",
				 i + 1,
				 (unsigned long long)u->zincir_no,
				 (unsigned long long)u->en_yakin_halka_no,
				 u->ham_yakinlik_derecesi);
			cairo_move_to(cr, sag_alt_x + 12.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 20.0;

			cairo_set_source_rgb(cr, 0.64, 0.84, 0.94);
			snprintf(satir, sizeof(satir),
				 "   yön=%.3f | sabit=%zu | hareket=%s",
				 u->genel_sahne_olcusu.ham_fark.yon_benzerligi,
				 u->genel_sahne_olcusu.ham_fark.sabit_kalan_yapi,
				 u->hareket_ortusmesi_var ? "örtüştü" : "yok");
			cairo_move_to(cr, sag_alt_x + 12.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 24.0;
		}
	}
	cairo_restore(cr);

	/* Alt kısayol çubuğu */
	kirp_baslat(cr, 12.0, ph - 30.0, pw - 24.0, 26.0);
	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 12.0);
	cairo_set_source_rgb(cr, 0.68, 0.80, 0.92);
	cairo_move_to(cr, 16.0, ph - 12.0);
	cairo_show_text(cr, "[D] Sade görünüme dön   [N] Yeni zincir başlat   [C] Anlık sahneyi kaydet   [Q / Esc] Videoyu kaydet ve çık");
	cairo_restore(cr);
}

static void el_kuyrugunu_isle(el_olay_kuyrugu *kuyruk,
			      echo_parca1_motor *p1,
			      echo_parca2_motor *p2,
			      bolum_listesi *bolumler,
			      uint64_t baslangic_tekduze,
			      int32_t ekran_g,
			      int32_t ekran_y,
			      int *son_tik_var,
			      int32_t *son_tik_x,
			      int32_t *son_tik_y,
			      int *degisti)
{
	damgali_el_olayi *dizi = NULL;
	size_t n = el_kuyruk_cek(kuyruk, &dizi);
	size_t i;

	for (i = 0; i < n; i++) {
		const echo_el_olayi *olay = &dizi[i].olay;
		const echo_zaman *ez = &dizi[i].zaman;

		if (el_olayi_parca1_icin_eylem_mi(olay->tur)) {
			(void)echo_parca1_el_olayi_isle(p1, olay, ez);
		}
		if (echo_parca2_el_hareketi_ekle(p2, olay, ez) != NULL) {
			*degisti = 1;
		}

		if (olay->tur == ECHO_EL_MOVE_ABS) {
			*son_tik_var = 1;
			*son_tik_x = olay->a;
			*son_tik_y = olay->b;
		} else if (olay->tur == ECHO_EL_MOVE_REL) {
			if (!(*son_tik_var)) {
				*son_tik_var = 1;
				*son_tik_x = ekran_g / 2;
				*son_tik_y = ekran_y / 2;
			}
			*son_tik_x += olay->a;
			*son_tik_y += olay->b;
			if (*son_tik_x < 0) *son_tik_x = 0;
			if (*son_tik_y < 0) *son_tik_y = 0;
			if (*son_tik_x >= ekran_g) *son_tik_x = ekran_g - 1;
			if (*son_tik_y >= ekran_y) *son_tik_y = ekran_y - 1;
		} else if (olay->tur == ECHO_EL_BTN_DOWN || olay->tur == ECHO_EL_KEY_DOWN) {
			int64_t ms = 0;
			char hmetin[96];
			char bmetin[320];

			if (ez->tekduze_ns >= baslangic_tekduze) {
				ms = (int64_t)((ez->tekduze_ns - baslangic_tekduze) / 1000000ULL);
			}
			echo_el_olay_metin(olay, hmetin, sizeof(hmetin));
			snprintf(bmetin, sizeof(bmetin),
				 "El hareketi (%s) — %s | Makine zamanı: %llu ns",
				 hmetin, ez->insan_zamani, (unsigned long long)ez->makine_ns);
			bolum_ekle(bolumler, ms, bmetin);
		}
	}

	free(dizi);
}

/* ------------------------------------------- ana canlı --test-zincir motoru */

int echo_test_zincir_calistir(const echo_test_zincir_ayar *ayar)
{
	Display *dpy = NULL;
	Window root = 0;
	Window pencere = 0;
	Atom wm_delete = 0;
	cairo_surface_t *win_surface = NULL;
	cairo_t *win_cr = NULL;

	/* Bellek-içi tek çizim yüzeyi (hem canlı pencere hem MP4 kaydı için; sıfır siyah kare) */
	const int32_t tuval_g = 1280;
	const int32_t tuval_y = 720;
	cairo_surface_t *tuval_yuzey = NULL;
	cairo_t *tuval_cr = NULL;

	int32_t w = (ayar != NULL && ayar->ekran_genislik > 0) ? ayar->ekran_genislik : 1920;
	int32_t h = (ayar != NULL && ayar->ekran_yukseklik > 0) ? ayar->ekran_yukseklik : 1200;
	int32_t pen_x = 0;
	int32_t pen_y = 0;
	int32_t pen_w = 0;
	int32_t pen_h = 0;

	uint8_t *onizleme_bgra = NULL;
	goruntu_arsivi arsiv;
	int arsiv_hazir = 0;
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	const echo_algi_paketi *son_pkt = NULL;

	video_kayit vk;
	bolum_listesi bolumler;
	int video_etkin = 0;

	int goz_fd = STDIN_FILENO;
	int goz_acildi = 0;
	int el_fd = -1;
	goz_akis_okuyucu goz_ok;
	int goz_ok_hazir = 0;

	el_olay_kuyrugu el_kuyruk;
	int kuyruk_hazir = 0;
	pthread_t el_ip;
	int el_ip_basladi = 0;
	atomic_int goz_bitti = 0;
	el_kanal_baglam el_bg;

	FILE *rapor = NULL;
	echo_akis_modu akis_modu = (ayar != NULL) ? ayar->akis_modu : ECHO_AKIS_STANDART;
	int pencere_ac = (ayar != NULL) ? ayar->pencere_ac : 1;
	int ayrinti_acik = (ayar != NULL) ? ayar->ayrinti_acik : 0;
	int32_t hedef_kare = (ayar != NULL) ? ayar->kare_sayisi : 0;
	const char *video_yolu = (ayar != NULL && ayar->video_yolu != NULL && ayar->video_yolu[0] != '\0')
		? ayar->video_yolu : "parca2_test_zincir.mp4";
	const char *goz_yolu = (ayar != NULL && ayar->goz_kanal_yolu != NULL && ayar->goz_kanal_yolu[0] != '\0')
		? ayar->goz_kanal_yolu : NULL;
	const char *el_yolu = (ayar != NULL && ayar->el_kanal_yolu != NULL && ayar->el_kanal_yolu[0] != '\0')
		? ayar->el_kanal_yolu : NULL;

	int32_t kare_no = 0;
	uint64_t baslangic_tekduze = 0;
	uint64_t son_cizim_tekduze = 0;
	int64_t son_pts_ms = 0;
	uint64_t biriken_piksel = 0;
	int son_tik_var = 0;
	int32_t son_tik_x = 0;
	int32_t son_tik_y = 0;
	int elle_kaydet = 0;
	int hata = -1;
	char satir[512];
	struct sigaction sa;

	memset(&arsiv, 0, sizeof(arsiv));
	memset(&p1, 0, sizeof(p1));
	memset(&p2, 0, sizeof(p2));
	memset(&vk, 0, sizeof(vk));
	memset(&bolumler, 0, sizeof(bolumler));
	memset(&goz_ok, 0, sizeof(goz_ok));
	memset(&el_bg, 0, sizeof(el_bg));

	atomic_store(&g_zincir_durdur, 0);
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = zincir_sinyal_yakala;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	/* Biyolojiyi bypasslama yok: Göz akışı mutlaka gerçek goz kanalından gelmelidir */
	if (goz_yolu != NULL) {
		goz_fd = open(goz_yolu, O_RDONLY | O_NONBLOCK);
		if (goz_fd < 0) {
			fprintf(stderr, "echo Parça 2: Göz kanalı açılamadı (%s): %s\n",
				goz_yolu, strerror(errno));
			return -1;
		}
		goz_acildi = 1;
	} else if (isatty(STDIN_FILENO)) {
		fprintf(stderr,
			"echo Parça 2: Göz kanalı bağlı değil (göz atlanarak ekran yakalanmaz).\n"
			"Gerçek Göz akışını --goz-kanal veya boru ile bağlayın:\n"
			"  ./goz -s 1 -i | ./echo-parca2 --test-zincir --ekran 1920x1200 --el-kanal /yol/el.fifo\n");
		return -1;
	}

	if (el_yolu != NULL) {
		el_fd = open(el_yolu, O_RDONLY | O_NONBLOCK);
		if (el_fd < 0) {
			fprintf(stderr, "echo Parça 2: El kanalı açılamadı (%s): %s\n",
				el_yolu, strerror(errno));
			if (goz_acildi) close(goz_fd);
			return -1;
		}
	}

	if (echo_parca1_baslat(&p1, w, h, akis_modu) != 0 ||
	    echo_parca2_baslat(&p2, akis_modu) != 0 ||
	    goz_okuyucu_baslat(&goz_ok, goz_fd) != 0 ||
	    el_kuyruk_baslat(&el_kuyruk) != 0) {
		fprintf(stderr, "echo Parça 2: motor veya akış belleği başlatılamadı\n");
		goto temizle;
	}
	goz_ok_hazir = 1;
	kuyruk_hazir = 1;

	onizleme_bgra = (uint8_t *)calloc((size_t)w * (size_t)h, 4u);
	if (onizleme_bgra == NULL || goruntu_arsivi_baslat(&arsiv, w, h) != 0) {
		fprintf(stderr, "echo Parça 2: önizleme veya anı arşivi belleği ayrılamadı\n");
		goto temizle;
	}
	arsiv_hazir = 1;

	tuval_yuzey = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, tuval_g, tuval_y);
	tuval_cr = cairo_create(tuval_yuzey);
	if (tuval_yuzey == NULL || tuval_cr == NULL) {
		fprintf(stderr, "echo Parça 2: çizim yüzeyi oluşturulamadı\n");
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
						      1,
						      WhitePixel(dpy, screen),
						      BlackPixel(dpy, screen));
			pencere_utf8_baslik_ayarla(dpy, pencere,
						   "echo Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama");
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
			 "Canlı zincir başlangıcı — %s | Makine zamanı: %llu ns",
			 bas.insan_zamani, (unsigned long long)bas.makine_ns);
		bolum_ekle(&bolumler, 0, baslik);

		if (el_fd >= 0) {
			el_bg.el_fd = el_fd;
			el_bg.kuyruk = &el_kuyruk;
			el_bg.goz_bitti = &goz_bitti;
			if (pthread_create(&el_ip, NULL, el_kanal_is_parcacigi, &el_bg) == 0) {
				el_ip_basladi = 1;
			}
		}

		fprintf(stdout,
			"echo Parça 2 — Canlı Hatırlama Başladı\n"
			"  Makine zamanı: %llu ns\n"
			"  İnsan zamanı: %s\n"
			"  Göz retina çözünürlüğü: %dx%d (Göz kanalı: %s)\n"
			"  El hareket kanalı: %s\n"
			"  Görünüm: %s\n"
			"  Video kaydı: %s\n"
			"  Kısayollar: [D] Sayısal ayrıntılar | [N] Yeni zincir | [C] Anı kaydet | [Q / Esc / Ctrl+C] Çık\n",
			(unsigned long long)bas.makine_ns,
			bas.insan_zamani, w, h,
			(goz_yolu != NULL) ? goz_yolu : "standart girdi (gerçek goz akışı)",
			(el_yolu != NULL) ? el_yolu : "bağlı değil",
			ayrinti_acik ? "Sayısal ayrıntı paneli" : "Sade görsel görünüm",
			video_etkin ? video_yolu : "kapalı");
		fflush(stdout);
	}

	/* İlk kareden itibaren temiz çizim */
	if (ayrinti_acik) {
		canli_zincir_paneli_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
					w, h, onizleme_bgra, &p2, son_pkt,
					son_tik_var, son_tik_x, son_tik_y);
	} else {
		sade_gorunum_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
				 w, h, onizleme_bgra, &arsiv, &p2, son_pkt,
				 son_tik_var, son_tik_x, son_tik_y);
	}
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

	while (!atomic_load(&g_zincir_durdur) && (hedef_kare <= 0 || kare_no < hedef_kare)) {
		int pencere_degisti = 0;
		int kare_tetikle = 0;
		int r;

		/* Yalnızca kendi gözlem penceresinin kısayol ve yeniden çizim olayları */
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
						atomic_store(&g_zincir_durdur, 1);
					} else if (ev.type == KeyPress) {
						KeySym ks = XLookupKeysym(&ev.xkey, 0);
						if (ks == XK_Escape || ks == XK_q || ks == XK_Q) {
							atomic_store(&g_zincir_durdur, 1);
						} else if (ks == XK_d || ks == XK_D) {
							ayrinti_acik = !ayrinti_acik;
							pencere_degisti = 1;
						} else if (ks == XK_n || ks == XK_N) {
							echo_zaman nz = echo_zaman_simdi();
							(void)echo_parca2_yeni_zincir_baslat(&p2, "Elle başlatılan zincir", &nz);
							elle_kaydet = 1;
							kare_tetikle = 1;
						} else if (ks == XK_c || ks == XK_C) {
							elle_kaydet = 1;
							kare_tetikle = 1;
						}
					}
				}
			}
		}
		if (atomic_load(&g_zincir_durdur)) {
			break;
		}

		/* Gerçek zamanlı El kuyruğundaki damgalı hareketleri kendi Makine zamanıyla işle */
		el_kuyrugunu_isle(&el_kuyruk, &p1, &p2, &bolumler, baslangic_tekduze,
				  w, h, &son_tik_var, &son_tik_x, &son_tik_y, &pencere_degisti);

		/* Gerçek Göz kanalından hazır tüm [X, Y, R, G, B] piksel satırlarını tüket */
		while ((r = goz_okuyucu_satir_al(&goz_ok, satir, sizeof(satir))) == 1) {
			echo_goz_olayi goz_olay;
			int gr = echo_goz_satir_ayristir(satir, &goz_olay);
			if (gr == 1) {
				/* Kendi canlı penceresi açıksa kendi çiziminin ayna döngüsünü önle */
				if (pencere != 0 && pen_w > 0 &&
				    goz_olay.x >= pen_x - 8 && goz_olay.x < pen_x + pen_w + 8 &&
				    goz_olay.y >= pen_y - 44 && goz_olay.y < pen_y + pen_h + 8) {
					continue;
				}
				if (echo_parca1_goz_piksel_isle(&p1, &goz_olay) == 0) {
					biriken_piksel++;
				}
			} else if (gr == 0 && biriken_piksel > 0) {
				kare_tetikle = 1;
				break;
			}
		}

		if (r < 0) {
			if (biriken_piksel > 0) {
				kare_tetikle = 1;
			} else if (goz_ok.veri_geldi || !goz_acildi) {
				break;
			} else {
				goz_ok.eof = 0;
				kisa_bekle_ms(10);
			}
		} else if (r == 0 && biriken_piksel > 0) {
			/* Boruda hâlâ aralıksız akış yoksa goz hasar paketi tamamlandı demektir */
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

			/* Göz karesini değerlendirmeden hemen önce gelen son El olaylarını da işle */
			el_kuyrugunu_isle(&el_kuyruk, &p1, &p2, &bolumler, baslangic_tekduze,
					  w, h, &son_tik_var, &son_tik_x, &son_tik_y, &pencere_degisti);

			simdi = echo_zaman_simdi();
			pts_ms = (int64_t)((simdi.tekduze_ns - baslangic_tekduze) / 1000000ULL);
			if (pts_ms <= son_pts_ms) {
				pts_ms = son_pts_ms + 1;
			}
			son_pts_ms = pts_ms;

			son_pkt = echo_parca1_aktif_kareyi_degerlendir(&p1, &simdi);
			biriken_piksel = 0;

			if (son_pkt != NULL && (kare_no == 0 || !son_pkt->durgun || elle_kaydet)) {
				const echo_zincir_halkasi *yeni_h = echo_parca2_gozlem_ekle(&p2, son_pkt);
				elle_kaydet = 0;

				if (yeni_h != NULL) {
					char bmetin[320];
					goruntu_arsivi_ekle(&arsiv, yeni_h->halka_no, &p1.aktif_kare);
					if (p2.son_hatirlama.uyanan_sayisi > 0) {
						snprintf(bmetin, sizeof(bmetin),
							 "Hatırlama: Zincir #%llu uyandı (yakınlık %.3f) — %s",
							 (unsigned long long)p2.son_hatirlama.uyananlar[0].zincir_no,
							 p2.son_hatirlama.uyananlar[0].ham_yakinlik_derecesi,
							 simdi.insan_zamani);
						bolum_ekle(&bolumler, pts_ms, bmetin);
					} else if (!son_pkt->durgun) {
						snprintf(bmetin, sizeof(bmetin),
							 "Halka #%llu (%zu değişen parça) — %s",
							 (unsigned long long)yeni_h->halka_no,
							 son_pkt->degisen_parca_sayisi,
							 simdi.insan_zamani);
						bolum_ekle(&bolumler, pts_ms, bmetin);
					}
				}
			}

			rgb24_to_bgra32(&p1.aktif_kare, onizleme_bgra);
			if (ayrinti_acik) {
				canli_zincir_paneli_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
							w, h, onizleme_bgra, &p2, son_pkt,
							son_tik_var, son_tik_x, son_tik_y);
			} else {
				sade_gorunum_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
						 w, h, onizleme_bgra, &arsiv, &p2, son_pkt,
						 son_tik_var, son_tik_x, son_tik_y);
			}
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
			if (r < 0 && goz_ok.eof) {
				break;
			}
			continue;
		}

		/* Göz durgunken El hareketi veya pencere olayı geldiyse arayüzü ve videoyu yenile */
		{
			echo_zaman simdi = echo_zaman_simdi();
			int sure_doldu = ((simdi.tekduze_ns - son_cizim_tekduze) >= 50000000ULL);
			if (pencere_degisti || sure_doldu) {
				int64_t pts_ms = (int64_t)((simdi.tekduze_ns - baslangic_tekduze) / 1000000ULL);
				if (pts_ms <= son_pts_ms) {
					pts_ms = son_pts_ms + 1;
				}
				son_pts_ms = pts_ms;

				if (ayrinti_acik) {
					canli_zincir_paneli_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
								w, h, onizleme_bgra, &p2, son_pkt,
								son_tik_var, son_tik_x, son_tik_y);
				} else {
					sade_gorunum_ciz(tuval_cr, (double)tuval_g, (double)tuval_y,
							 w, h, onizleme_bgra, &arsiv, &p2, son_pkt,
							 son_tik_var, son_tik_x, son_tik_y);
				}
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
				struct pollfd pfds[2];
				nfds_t nfds = 0;
				pfds[nfds].fd = goz_ok.fd;
				pfds[nfds].events = POLLIN;
				pfds[nfds].revents = 0;
				nfds++;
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

	/* Önce gerçek zamanlı El iş parçacığını temizce durdur ve kalan son hareketleri işle */
	atomic_store(&goz_bitti, 1);
	atomic_store(&g_zincir_durdur, 1);
	if (el_ip_basladi) {
		(void)pthread_join(el_ip, NULL);
		el_ip_basladi = 0;
	}
	{
		int dummy = 0;
		el_kuyrugunu_isle(&el_kuyruk, &p1, &p2, &bolumler, baslangic_tekduze,
				  w, h, &son_tik_var, &son_tik_x, &son_tik_y, &dummy);
	}

	/* Oturum sonu Türkçe özet */
	echo_parca2_durum_yazdir(&p2, stdout);
	if (rapor != NULL) {
		echo_parca2_durum_yazdir(&p2, rapor);
		fclose(rapor);
		rapor = NULL;
	}

	{
		echo_zaman bitis = echo_zaman_simdi();
		char baslik[320];
		snprintf(baslik, sizeof(baslik),
			 "Canlı zincir tamamlandı (%zu zincir, %zu halka) — %s",
			 p2.zincir_sayisi, p2.zaman_cizgisi_sayisi, bitis.insan_zamani);
		bolum_ekle(&bolumler, son_pts_ms + 1, baslik);
	}

	if (video_etkin) {
		video_kapat(&vk, &bolumler, son_pts_ms + 500);
		fprintf(stdout, "\nCanlı doğrulama videosu kaydedildi: %s (toplam %zu zaman damgalı bölüm)\n",
			video_yolu, bolumler.sayi);
	}
	hata = 0;

temizle:
	atomic_store(&goz_bitti, 1);
	atomic_store(&g_zincir_durdur, 1);
	if (el_ip_basladi) {
		(void)pthread_join(el_ip, NULL);
	}
	if (kuyruk_hazir) {
		el_kuyruk_yoket(&el_kuyruk);
	}
	if (goz_ok_hazir) {
		goz_okuyucu_yoket(&goz_ok);
	}
	if (rapor != NULL) fclose(rapor);
	if (el_fd >= 0) close(el_fd);
	if (goz_acildi) close(goz_fd);
	if (tuval_cr != NULL) cairo_destroy(tuval_cr);
	if (tuval_yuzey != NULL) cairo_surface_destroy(tuval_yuzey);
	if (win_cr != NULL) cairo_destroy(win_cr);
	if (win_surface != NULL) cairo_surface_destroy(win_surface);
	if (pencere != 0 && dpy != NULL) XDestroyWindow(dpy, pencere);
	if (arsiv_hazir) {
		goruntu_arsivi_yoket(&arsiv);
	}
	free(bolumler.ogeler);
	free(onizleme_bgra);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
	if (dpy != NULL) {
		XCloseDisplay(dpy);
	}
	return hata;
}
