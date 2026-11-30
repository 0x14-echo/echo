/*
 * echo_test_zincir.c — Parça 2 canlı gerçek ekran doğrulama modu (--test-zincir).
 *
 * Gerçek 1920x1200 X11 ekranında:
 *   - MIT-SHM (XShmGetImage) + XFixesGetCursorImage ile tam çözünürlüklü canlı ekran yakalama
 *   - XInput2 (XI_RawButtonPress / XI_RawButtonRelease / XI_RawKeyPress / XI_RawKeyRelease)
 *     veya gerçek El -> Sinaps -> Parça 2 FIFO kanalı (--el-kanal) ile ayrı ham hareket akışı
 *   - Parça 1 (echo_parca1_motor) -> Parça 2 (echo_parca2_motor) canlı entegrasyonu
 *   - Ekranda her zaman üstte (Always-On-Top) canlı Türkçe Cairo/X11 penceresi:
 *     Canlı zincir ağı, Son halka olayı, Şu an uyanan zincirler, geriye dönük zenginleştirme
 *   - Zaman damgalı Türkçe bölüm işaretli H.264 MP4 video kaydı (parca2_test_zincir.mp4)
 *   - İsteğe bağlı --canli-senaryo ile ekranda gerçek X11 etkileşim tahtası üzerinde
 *     canlı doğrulama oturumu
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca2.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xfixes.h>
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
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_zincir_durdur = 0;

static void zincir_sinyal_yakala(int sig)
{
	(void)sig;
	g_zincir_durdur = 1;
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
	(void)av_opt_set(vk->codec_ctx->priv_data, "crf", "24", 0);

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

/* ------------------------------------------- hızlı MIT-SHM + XFixes yakalama */

typedef struct x11_yakalayici {
	int shm_etkin;
	XImage *shm_img;
	XShmSegmentInfo shm_info;
	int xfixes_etkin;
	int32_t w;
	int32_t h;
} x11_yakalayici;

static void x11_yakalayici_baslat(Display *dpy, x11_yakalayici *yk, int32_t w, int32_t h)
{
	int ev_base = 0;
	int err_base = 0;

	memset(yk, 0, sizeof(*yk));
	yk->w = w;
	yk->h = h;
	yk->shm_info.shmid = -1;

	if (XFixesQueryExtension(dpy, &ev_base, &err_base)) {
		yk->xfixes_etkin = 1;
	}
	if (XShmQueryExtension(dpy)) {
		int screen = DefaultScreen(dpy);
		yk->shm_img = XShmCreateImage(dpy, DefaultVisual(dpy, screen),
					      (unsigned int)DefaultDepth(dpy, screen),
					      ZPixmap, NULL, &yk->shm_info,
					      (unsigned int)w, (unsigned int)h);
		if (yk->shm_img != NULL) {
			size_t bayt = (size_t)yk->shm_img->bytes_per_line * (size_t)yk->shm_img->height;
			yk->shm_info.shmid = shmget(IPC_PRIVATE, bayt, IPC_CREAT | 0600);
			if (yk->shm_info.shmid >= 0) {
				yk->shm_info.shmaddr = (char *)shmat(yk->shm_info.shmid, NULL, 0);
				if (yk->shm_info.shmaddr != (char *)-1) {
					yk->shm_img->data = yk->shm_info.shmaddr;
					yk->shm_info.readOnly = False;
					if (XShmAttach(dpy, &yk->shm_info)) {
						XSync(dpy, False);
						yk->shm_etkin = 1;
						return;
					}
					shmdt(yk->shm_info.shmaddr);
				}
				shmctl(yk->shm_info.shmid, IPC_RMID, NULL);
				yk->shm_info.shmid = -1;
			}
			XDestroyImage(yk->shm_img);
			yk->shm_img = NULL;
		}
	}
}

static void x11_yakalayici_kapat(Display *dpy, x11_yakalayici *yk)
{
	if (yk->shm_etkin) {
		XShmDetach(dpy, &yk->shm_info);
		XSync(dpy, False);
		if (yk->shm_img != NULL) {
			yk->shm_img->data = NULL;
			XDestroyImage(yk->shm_img);
		}
		if (yk->shm_info.shmaddr != NULL && yk->shm_info.shmaddr != (char *)-1) {
			shmdt(yk->shm_info.shmaddr);
		}
		if (yk->shm_info.shmid >= 0) {
			shmctl(yk->shm_info.shmid, IPC_RMID, NULL);
		}
	}
	memset(yk, 0, sizeof(*yk));
}

static void x11_imlec_harmanla(Display *dpy, const x11_yakalayici *yk,
			       echo_kare *rgb_kare, uint8_t *bgra_tampon)
{
	XFixesCursorImage *cur;
	int32_t cx0;
	int32_t cy0;
	int32_t iy;
	int32_t ix;

	if (!yk->xfixes_etkin) {
		return;
	}
	cur = XFixesGetCursorImage(dpy);
	if (cur == NULL || cur->pixels == NULL) {
		return;
	}
	cx0 = (int32_t)cur->x - (int32_t)cur->xhot;
	cy0 = (int32_t)cur->y - (int32_t)cur->yhot;

	for (iy = 0; iy < (int32_t)cur->height; iy++) {
		int32_t sy = cy0 + iy;
		if (sy < 0 || sy >= yk->h) continue;
		for (ix = 0; ix < (int32_t)cur->width; ix++) {
			int32_t sx = cx0 + ix;
			uint32_t argb;
			uint32_t a;
			uint32_t sr;
			uint32_t sg;
			uint32_t sb;
			size_t rgb_idx;
			size_t bgra_idx;

			if (sx < 0 || sx >= yk->w) continue;
			argb = (uint32_t)cur->pixels[(size_t)iy * (size_t)cur->width + (size_t)ix];
			a = (argb >> 24) & 0xffu;
			if (a == 0u) continue;
			sr = (argb >> 16) & 0xffu;
			sg = (argb >> 8) & 0xffu;
			sb = argb & 0xffu;

			rgb_idx = ((size_t)sy * (size_t)yk->w + (size_t)sx) * 3u;
			bgra_idx = ((size_t)sy * (size_t)yk->w + (size_t)sx) * 4u;
			if (a == 255u) {
				rgb_kare->piksel[rgb_idx + 0u] = (uint8_t)sr;
				rgb_kare->piksel[rgb_idx + 1u] = (uint8_t)sg;
				rgb_kare->piksel[rgb_idx + 2u] = (uint8_t)sb;
				bgra_tampon[bgra_idx + 0u] = (uint8_t)sb;
				bgra_tampon[bgra_idx + 1u] = (uint8_t)sg;
				bgra_tampon[bgra_idx + 2u] = (uint8_t)sr;
				bgra_tampon[bgra_idx + 3u] = 255u;
			} else {
				uint32_t inv = 255u - a;
				uint32_t nr = sr + ((uint32_t)rgb_kare->piksel[rgb_idx + 0u] * inv) / 255u;
				uint32_t ng = sg + ((uint32_t)rgb_kare->piksel[rgb_idx + 1u] * inv) / 255u;
				uint32_t nb = sb + ((uint32_t)rgb_kare->piksel[rgb_idx + 2u] * inv) / 255u;
				if (nr > 255u) nr = 255u;
				if (ng > 255u) ng = 255u;
				if (nb > 255u) nb = 255u;
				rgb_kare->piksel[rgb_idx + 0u] = (uint8_t)nr;
				rgb_kare->piksel[rgb_idx + 1u] = (uint8_t)ng;
				rgb_kare->piksel[rgb_idx + 2u] = (uint8_t)nb;
				bgra_tampon[bgra_idx + 0u] = (uint8_t)nb;
				bgra_tampon[bgra_idx + 1u] = (uint8_t)ng;
				bgra_tampon[bgra_idx + 2u] = (uint8_t)nr;
				bgra_tampon[bgra_idx + 3u] = 255u;
			}
		}
	}
	XFree(cur);
}

static int x11_kare_yakala(Display *dpy, Window root, const x11_yakalayici *yk,
			   echo_kare *rgb_kare, uint8_t *bgra_tampon)
{
	XImage *img = NULL;
	int kendi_img = 0;
	int32_t y;
	int32_t x;

	if (yk->shm_etkin && yk->shm_img != NULL) {
		if (XShmGetImage(dpy, root, yk->shm_img, 0, 0, AllPlanes)) {
			img = yk->shm_img;
		}
	}
	if (img == NULL) {
		img = XGetImage(dpy, root, 0, 0, (unsigned int)yk->w, (unsigned int)yk->h,
				AllPlanes, ZPixmap);
		if (img == NULL) {
			return -1;
		}
		kendi_img = 1;
	}

	if (img->bits_per_pixel == 32 &&
	    img->red_mask == 0xff0000UL &&
	    img->green_mask == 0x00ff00UL &&
	    img->blue_mask == 0x0000ffUL) {
		for (y = 0; y < yk->h; y++) {
			const uint32_t *src = (const uint32_t *)(const void *)(img->data + (size_t)y * (size_t)img->bytes_per_line);
			uint8_t *rgb_satir = rgb_kare->piksel + (size_t)y * (size_t)yk->w * 3u;
			uint8_t *bgra_satir = bgra_tampon + (size_t)y * (size_t)yk->w * 4u;
			memcpy(bgra_satir, src, (size_t)yk->w * 4u);
			for (x = 0; x < yk->w; x++) {
				uint32_t px = src[x];
				rgb_satir[(size_t)x * 3u + 0u] = (uint8_t)((px >> 16) & 0xffu);
				rgb_satir[(size_t)x * 3u + 1u] = (uint8_t)((px >> 8) & 0xffu);
				rgb_satir[(size_t)x * 3u + 2u] = (uint8_t)(px & 0xffu);
				bgra_satir[(size_t)x * 4u + 3u] = 255u;
			}
		}
	} else {
		for (y = 0; y < yk->h; y++) {
			uint8_t *rgb_satir = rgb_kare->piksel + (size_t)y * (size_t)yk->w * 3u;
			uint8_t *bgra_satir = bgra_tampon + (size_t)y * (size_t)yk->w * 4u;
			for (x = 0; x < yk->w; x++) {
				unsigned long px = XGetPixel(img, x, y);
				uint8_t r = (uint8_t)((px & img->red_mask) >> 16);
				uint8_t g = (uint8_t)((px & img->green_mask) >> 8);
				uint8_t b = (uint8_t)(px & img->blue_mask);
				rgb_satir[(size_t)x * 3u + 0u] = r;
				rgb_satir[(size_t)x * 3u + 1u] = g;
				rgb_satir[(size_t)x * 3u + 2u] = b;
				bgra_satir[(size_t)x * 4u + 0u] = b;
				bgra_satir[(size_t)x * 4u + 1u] = g;
				bgra_satir[(size_t)x * 4u + 2u] = r;
				bgra_satir[(size_t)x * 4u + 3u] = 255u;
			}
		}
	}

	if (kendi_img) {
		XDestroyImage(img);
	}
	x11_imlec_harmanla(dpy, yk, rgb_kare, bgra_tampon);
	return 0;
}

/*
 * Kendi Parça 2 canlı gözlem penceresinin ekranda kapladığı dikdörtgeni
 * algı tamponunda nötrleştirir; böylece pencerenin kendi yazı güncellemeleri
 * sahte ekran değişimi oluşturmaz, geri kalan tüm gerçek ekran %100 saf kalır.
 */
static void kendi_pencereyi_maskele(Display *dpy, Window root, Window pencere,
				    echo_kare *kare, int32_t *out_x, int32_t *out_y,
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
	int32_t x0;
	int32_t y0;
	int32_t x1;
	int32_t y1;
	int32_t y;
	int32_t x;

	if (pencere == 0) {
		return;
	}
	if (!XGetGeometry(dpy, pencere, &kok_don, &rx, &ry, &gw, &gh, &bw, &depth)) {
		return;
	}
	if (!XTranslateCoordinates(dpy, pencere, root, 0, 0, &wx, &wy, &cocuk)) {
		return;
	}

	if (out_x != NULL) *out_x = (int32_t)wx;
	if (out_y != NULL) *out_y = (int32_t)wy;
	if (out_w != NULL) *out_w = (int32_t)gw;
	if (out_h != NULL) *out_h = (int32_t)gh;

	/* Pencere çerçevesi ve başlık çubuğu payı */
	x0 = (int32_t)wx - 24;
	y0 = (int32_t)wy - 48;
	x1 = (int32_t)wx + (int32_t)gw + 24;
	y1 = (int32_t)wy + (int32_t)gh + 24;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > kare->genislik) x1 = kare->genislik;
	if (y1 > kare->yukseklik) y1 = kare->yukseklik;

	for (y = y0; y < y1; y++) {
		uint8_t *satir = kare->piksel + ((size_t)y * (size_t)kare->genislik + (size_t)x0) * 3u;
		for (x = x0; x < x1; x++) {
			size_t p = (size_t)(x - x0) * 3u;
			satir[p + 0u] = 16u;
			satir[p + 1u] = 20u;
			satir[p + 2u] = 26u;
		}
	}
}

/* ------------------------------------------- X11 pencere yardımcı fonksiyonları */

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

static int xi2_dinleyici_baslat(Display *dpy, Window root, int *xi_opcode)
{
	int event_ret = 0;
	int err_ret = 0;
	XIEventMask mask;
	unsigned char bitler[XIMaskLen(XI_LASTEVENT)];

	if (!XQueryExtension(dpy, "XInputExtension", xi_opcode, &event_ret, &err_ret)) {
		return 0;
	}
	memset(bitler, 0, sizeof(bitler));
	XISetMask(bitler, XI_RawButtonPress);
	XISetMask(bitler, XI_RawButtonRelease);
	XISetMask(bitler, XI_RawKeyPress);
	XISetMask(bitler, XI_RawKeyRelease);

	mask.deviceid = XIAllMasterDevices;
	mask.mask_len = (int)sizeof(bitler);
	mask.mask = bitler;

	XISelectEvents(dpy, root, &mask, 1);
	XFlush(dpy);
	return 1;
}

/* ------------------------------------------- gerçek X11 canlı etkileşim tahtası */

/*
 * --canli-senaryo seçildiğinde ekranın sol tarafında açılan gerçek X11 tahta
 * penceresi: Parça 1 bu gerçek pencerenin ekrandaki piksellerini MIT-SHM ile
 * gerçek zamanlı yakalar ve Parça 2 canlı zincirlerini gözle görülür biçimde örer.
 */
typedef enum tahta_durumu {
	TAHTA_BASLANGIC = 0,     /* Sağ üst tetik + Evet / Hayır düğmeli başlangıç sahnesi */
	TAHTA_ORTA_PANEL = 1,    /* Sağ üst tık sonrası ekranın ortasında açılan yapısal panel */
	TAHTA_HAYIR_SONUC = 2,   /* Hayır düğmesi sonrası yatay şeritli ayrı sonuç paneli */
	TAHTA_GECIKMELI = 3,     /* Çok kare gecikmeli tepki için ayrı desen */
	TAHTA_YABANCI = 4        /* Tamamen yabancı düz tek renkli sahne (hatırlamama) */
} tahta_durumu;

static void tahta_ciz(cairo_t *cr, int32_t tw, int32_t th,
		      tahta_durumu durum, const char *asama_notu)
{
	int32_t x;
	int32_t y;

	if (durum == TAHTA_YABANCI) {
		/* Yabancı bağlam: kenarsız, köşesiz düz tek renkli yüzey */
		cairo_set_source_rgb(cr, 0.56, 0.43, 0.33);
		cairo_rectangle(cr, 0.0, 0.0, (double)tw, (double)th);
		cairo_fill(cr);
		return;
	}

	/* Koyu taban */
	cairo_set_source_rgb(cr, 0.11, 0.13, 0.16);
	cairo_rectangle(cr, 0.0, 0.0, (double)tw, (double)th);
	cairo_fill(cr);

	if (durum == TAHTA_GECIKMELI) {
		/* Yatay şerit dokulu ayrı bağlam */
		for (y = 0; y < th; y += 16) {
			if (((y / 16) % 2) == 0) {
				cairo_set_source_rgb(cr, 0.82, 0.76, 0.88);
			} else {
				cairo_set_source_rgb(cr, 0.24, 0.20, 0.30);
			}
			cairo_rectangle(cr, 0.0, (double)y, (double)tw, 16.0);
			cairo_fill(cr);
		}
		return;
	}

	/* Sol üstte sabit köşe/dama imzası */
	for (y = 0; y < 96; y += 12) {
		for (x = 0; x < 96; x += 12) {
			if ((((x / 12) + (y / 12)) % 2) == 0) {
				cairo_set_source_rgb(cr, 0.92, 0.94, 0.96);
			} else {
				cairo_set_source_rgb(cr, 0.10, 0.12, 0.14);
			}
			cairo_rectangle(cr, 24.0 + (double)x, 24.0 + (double)y, 12.0, 12.0);
			cairo_fill(cr);
		}
	}

	/* Sağ üst köşe tetik düğmesi */
	cairo_set_source_rgb(cr, 0.18, 0.56, 0.86);
	cairo_rectangle(cr, (double)(tw - 130), 24.0, 106.0, 42.0);
	cairo_fill(cr);

	/* Alt kısımda Evet ve Hayır düğmeleri */
	cairo_set_source_rgb(cr, 0.14, 0.68, 0.42);
	cairo_rectangle(cr, 40.0, (double)(th - 76), 140.0, 44.0);
	cairo_fill(cr);

	cairo_set_source_rgb(cr, 0.82, 0.24, 0.24);
	cairo_rectangle(cr, (double)(tw - 180), (double)(th - 76), 140.0, 44.0);
	cairo_fill(cr);

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 13.0);
	cairo_set_source_rgb(cr, 0.98, 0.99, 1.0);
	cairo_move_to(cr, (double)(tw - 118), 50.0);
	cairo_show_text(cr, "Panel Aç");
	cairo_move_to(cr, 90.0, (double)(th - 49));
	cairo_show_text(cr, "EVET");
	cairo_move_to(cr, (double)(tw - 134), (double)(th - 49));
	cairo_show_text(cr, "HAYIR");

	if (asama_notu != NULL) {
		cairo_set_font_size(cr, 12.0);
		cairo_set_source_rgb(cr, 0.72, 0.84, 0.95);
		cairo_move_to(cr, 136.0, 50.0);
		cairo_show_text(cr, asama_notu);
	}

	if (durum == TAHTA_ORTA_PANEL) {
		/* Ekran ortasında beliren dama dokulu yapısal panel */
		int32_t ox = tw / 2 - 64;
		int32_t oy = th / 2 - 48;
		for (y = 0; y < 96; y += 8) {
			for (x = 0; x < 128; x += 8) {
				if ((((x / 8) + (y / 8)) % 2) == 0) {
					cairo_set_source_rgb(cr, 0.96, 0.82, 0.24);
				} else {
					cairo_set_source_rgb(cr, 0.14, 0.16, 0.20);
				}
				cairo_rectangle(cr, (double)(ox + x), (double)(oy + y), 8.0, 8.0);
				cairo_fill(cr);
			}
		}
	} else if (durum == TAHTA_HAYIR_SONUC) {
		/* Hayır sonrası farklı bölgede beliren yatay şerit sonuç paneli */
		int32_t ox = tw / 2 + 40;
		int32_t oy = th / 2 - 36;
		for (y = 0; y < 84; y += 6) {
			if (((y / 6) % 2) == 0) {
				cairo_set_source_rgb(cr, 0.94, 0.34, 0.28);
			} else {
				cairo_set_source_rgb(cr, 0.22, 0.10, 0.12);
			}
			cairo_rectangle(cr, (double)ox, (double)(oy + y), 144.0, 6.0);
			cairo_fill(cr);
		}
	}
}

/* ------------------------------------------- canlı Parça 2 penceresi çizimi */

static void canli_zincir_paneli_ciz(cairo_t *cr, double px, double py, double pw, double ph,
				    int32_t ekran_g, int32_t ekran_y,
				    const uint8_t *ekran_bgra,
				    const echo_parca2_motor *p2,
				    const echo_algi_paketi *son_pkt,
				    int son_tik_var, int32_t son_tik_x, int32_t son_tik_y,
				    int kisayol_goster)
{
	char satir[320];
	char sure_metni[96];
	const echo_zincir_halkasi *son = echo_parca2_son_halka(p2);
	echo_zaman simdi = (son != NULL) ? son->zaman : echo_zaman_simdi();
	double onizleme_w = 400.0;
	double onizleme_h = 250.0;
	double sag_x = px + onizleme_w + 28.0;
	double sag_w = pw - onizleme_w - 44.0;
	double alt_y = py + onizleme_h + 74.0;
	double y_imlec;
	size_t i;

	/* Koyu ana arka plan */
	cairo_set_source_rgba(cr, 0.05, 0.07, 0.10, 0.96);
	cairo_rectangle(cr, px, py, pw, ph);
	cairo_fill(cr);

	/* Dış çerçeve: hatırlama uyandıysa parlak yeşil, değişim varsa turuncu, durgunsa mavi */
	cairo_set_line_width(cr, 2.0);
	if (p2->son_hatirlama.uyanan_sayisi > 0) {
		cairo_set_source_rgba(cr, 0.22, 0.92, 0.56, 0.95);
	} else if (son_pkt != NULL && !son_pkt->durgun) {
		cairo_set_source_rgba(cr, 1.0, 0.48, 0.18, 0.95);
	} else {
		cairo_set_source_rgba(cr, 0.26, 0.66, 0.94, 0.90);
	}
	cairo_rectangle(cr, px + 1.0, py + 1.0, pw - 2.0, ph - 2.0);
	cairo_stroke(cr);

	/* Üst başlık ve ikili zaman */
	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 14.0);
	cairo_set_source_rgba(cr, 0.36, 0.95, 0.68, 1.0);
	cairo_move_to(cr, px + 16.0, py + 24.0);
	cairo_show_text(cr, "echo Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama");

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 11.0);
	cairo_set_source_rgba(cr, 0.90, 0.94, 0.98, 1.0);
	snprintf(satir, sizeof(satir),
		 "İnsan zamanı: %s   |   Makine zamanı: %llu ns   |   Çözünürlük: %dx%d",
		 simdi.insan_zamani, (unsigned long long)simdi.makine_ns, ekran_g, ekran_y);
	cairo_move_to(cr, px + 16.0, py + 44.0);
	cairo_show_text(cr, satir);

	/* Sol üst: Gerçek ekran canlı önizlemesi (sadece gösterim içindir, algı 1920x1200'dür) */
	if (ekran_bgra != NULL) {
		cairo_surface_t *ek_yuzey = cairo_image_surface_create_for_data(
			(unsigned char *)(uintptr_t)ekran_bgra,
			CAIRO_FORMAT_ARGB32, ekran_g, ekran_y, ekran_g * 4);
		double sx = onizleme_w / (double)ekran_g;
		double sy = onizleme_h / (double)ekran_y;

		cairo_save(cr);
		cairo_translate(cr, px + 16.0, py + 58.0);
		cairo_scale(cr, sx, sy);
		cairo_set_source_surface(cr, ek_yuzey, 0.0, 0.0);
		cairo_paint(cr);

		/* Gerçek değişen parçaları önizleme üstünde sarı çerçeveyle işaretle */
		if (son_pkt != NULL) {
			cairo_set_line_width(cr, 4.0);
			cairo_set_source_rgba(cr, 1.0, 0.84, 0.16, 0.95);
			for (i = 0; i < son_pkt->degisen_parca_sayisi && i < 32u; i++) {
				const echo_degisen_parca *dp = &son_pkt->degisen_parcalar[i];
				cairo_rectangle(cr, (double)dp->x, (double)dp->y,
						(double)dp->genislik, (double)dp->yukseklik);
				cairo_stroke(cr);
			}
		}

		/* Son fare tıklama konumunu kırmızı halka ile işaretle */
		if (son_tik_var) {
			cairo_set_line_width(cr, 6.0);
			cairo_set_source_rgba(cr, 1.0, 0.24, 0.22, 0.95);
			cairo_arc(cr, (double)son_tik_x, (double)son_tik_y, 26.0, 0.0, 6.2831853);
			cairo_stroke(cr);
		}
		cairo_restore(cr);
		cairo_surface_destroy(ek_yuzey);

		cairo_set_line_width(cr, 1.0);
		cairo_set_source_rgba(cr, 0.35, 0.45, 0.56, 0.90);
		cairo_rectangle(cr, px + 16.0, py + 58.0, onizleme_w, onizleme_h);
		cairo_stroke(cr);
	}

	/* Sağ üst: Canlı zincir ağı kutusu */
	cairo_set_source_rgba(cr, 0.08, 0.11, 0.16, 0.95);
	cairo_rectangle(cr, sag_x, py + 58.0, sag_w, onizleme_h);
	cairo_fill(cr);
	cairo_set_line_width(cr, 1.0);
	cairo_set_source_rgba(cr, 0.28, 0.54, 0.80, 0.86);
	cairo_rectangle(cr, sag_x, py + 58.0, sag_w, onizleme_h);
	cairo_stroke(cr);

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 12.0);
	cairo_set_source_rgba(cr, 0.52, 0.84, 1.0, 1.0);
	snprintf(satir, sizeof(satir),
		 "Canlı zincir ağı (%zu zincir, %zu halka — silme/budama yok)",
		 p2->zincir_sayisi, p2->zaman_cizgisi_sayisi);
	cairo_move_to(cr, sag_x + 12.0, py + 78.0);
	cairo_show_text(cr, satir);

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 11.0);
	y_imlec = py + 98.0;
	{
		size_t bas = (p2->zincir_sayisi > 5u) ? (p2->zincir_sayisi - 5u) : 0u;
		for (i = bas; i < p2->zincir_sayisi; i++) {
			const echo_deneyim_zinciri *z = &p2->zincirler[i];
			int etkin = (p2->aktif_zincir_var && i == p2->aktif_zincir_indisi);
			if (etkin) {
				cairo_set_source_rgba(cr, 0.42, 0.98, 0.66, 1.0);
			} else {
				cairo_set_source_rgba(cr, 0.84, 0.88, 0.94, 0.95);
			}
			snprintf(satir, sizeof(satir),
				 "Zincir #%llu: %zu halka (%zu gözlem, %zu hareket, %zu zeng.)%s",
				 (unsigned long long)z->zincir_no,
				 z->halka_sayisi, z->gozlem_sayisi, z->hareket_sayisi,
				 z->toplam_zenginlestirme,
				 etkin ? " [Etkin]" : "");
			cairo_move_to(cr, sag_x + 12.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 18.0;
		}
	}

	/* Etkin zincirin son halkalarını görsel akış olarak çiz */
	if (p2->aktif_zincir_var) {
		const echo_deneyim_zinciri *az = &p2->zincirler[p2->aktif_zincir_indisi];
		size_t h_bas = (az->halka_sayisi > 5u) ? (az->halka_sayisi - 5u) : 0u;
		double ky = py + 206.0;

		cairo_set_source_rgba(cr, 0.65, 0.78, 0.92, 1.0);
		cairo_move_to(cr, sag_x + 12.0, ky - 6.0);
		cairo_show_text(cr, "Etkin zincirdeki son halkalar:");

		for (i = h_bas; i < az->halka_sayisi; i++) {
			const echo_zincir_halkasi *hh = &az->halkalar[i];
			double kx = sag_x + 12.0 + (double)(i - h_bas) * 100.0;
			if (kx + 92.0 > sag_x + sag_w) break;

			if (hh->tur == ECHO_HALKA_HAREKET) {
				cairo_set_source_rgba(cr, 0.86, 0.34, 0.20, 0.90);
			} else if (hh->gozlem_mevcut && !hh->gozlem.durgun) {
				cairo_set_source_rgba(cr, 0.16, 0.52, 0.78, 0.90);
			} else {
				cairo_set_source_rgba(cr, 0.18, 0.24, 0.32, 0.90);
			}
			cairo_rectangle(cr, kx, ky + 4.0, 90.0, 82.0);
			cairo_fill(cr);

			cairo_set_source_rgba(cr, 0.96, 0.98, 1.0, 1.0);
			snprintf(satir, sizeof(satir), "#%llu %s",
				 (unsigned long long)hh->halka_no,
				 hh->tur == ECHO_HALKA_HAREKET ? "El" : "Göz");
			cairo_move_to(cr, kx + 6.0, ky + 22.0);
			cairo_show_text(cr, satir);

			if (hh->onceki_halka_var) {
				echo_parca2_sure_bicimle(hh->onceki_halkadan_gecen_ns,
							 sure_metni, sizeof(sure_metni));
				snprintf(satir, sizeof(satir), "+%.10s", sure_metni);
			} else {
				snprintf(satir, sizeof(satir), "Başlangıç");
			}
			cairo_move_to(cr, kx + 6.0, ky + 42.0);
			cairo_show_text(cr, satir);

			if (hh->zenginlestirme_sayisi > 0) {
				cairo_set_source_rgba(cr, 1.0, 0.92, 0.36, 1.0);
				snprintf(satir, sizeof(satir), "Zeng: %zu", hh->zenginlestirme_sayisi);
				cairo_move_to(cr, kx + 6.0, ky + 62.0);
				cairo_show_text(cr, satir);
			} else if (hh->tur == ECHO_HALKA_GOZLEM && hh->gozlem_mevcut) {
				snprintf(satir, sizeof(satir), "Parça: %zu",
					 hh->gozlem.degisen_parca_sayisi);
				cairo_move_to(cr, kx + 6.0, ky + 62.0);
				cairo_show_text(cr, satir);
			}
		}
	}

	/* Alt sol: Son halka olayı */
	{
		double kutu_w = (pw - 44.0) / 2.0;
		double kutu_h = ph - (alt_y - py) - (kisayol_goster ? 36.0 : 16.0);
		double sag_alt_x = px + 16.0 + kutu_w + 12.0;

		cairo_set_source_rgba(cr, 0.08, 0.11, 0.16, 0.95);
		cairo_rectangle(cr, px + 16.0, alt_y, kutu_w, kutu_h);
		cairo_fill(cr);
		cairo_set_line_width(cr, 1.0);
		cairo_set_source_rgba(cr, 0.32, 0.56, 0.78, 0.86);
		cairo_rectangle(cr, px + 16.0, alt_y, kutu_w, kutu_h);
		cairo_stroke(cr);

		cairo_select_font_face(cr, "DejaVu Sans Mono",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(cr, 12.0);
		cairo_set_source_rgba(cr, 1.0, 0.78, 0.34, 1.0);
		cairo_move_to(cr, px + 28.0, alt_y + 20.0);
		cairo_show_text(cr, "Son halka olayı");

		cairo_select_font_face(cr, "DejaVu Sans Mono",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
		cairo_set_font_size(cr, 11.0);
		cairo_set_source_rgba(cr, 0.92, 0.95, 0.98, 1.0);

		y_imlec = alt_y + 42.0;
		if (son == NULL) {
			cairo_move_to(cr, px + 28.0, y_imlec);
			cairo_show_text(cr, "Henüz halka kaydedilmedi.");
		} else {
			snprintf(satir, sizeof(satir), "Halka #%llu (Zincir #%zu, sıra %zu) — %s",
				 (unsigned long long)son->halka_no,
				 son->zincir_indisi + 1,
				 son->zincir_ici_indis + 1,
				 son->tur == ECHO_HALKA_GOZLEM ? "Görsel gözlem" : "Ham el hareketi");
			cairo_move_to(cr, px + 28.0, y_imlec);
			cairo_show_text(cr, satir);
			y_imlec += 19.0;

			if (son->tur == ECHO_HALKA_HAREKET && son->hareket_mevcut) {
				char hm[96];
				echo_el_olay_metin(&son->hareket, hm, sizeof(hm));
				snprintf(satir, sizeof(satir), "Ham hareket: %s", hm);
				cairo_move_to(cr, px + 28.0, y_imlec);
				cairo_show_text(cr, satir);
				y_imlec += 19.0;
			} else if (son->tur == ECHO_HALKA_GOZLEM && son->gozlem_mevcut) {
				const echo_algi_paketi *gp = &son->gozlem;
				if (son->ilgili_hareket_var) {
					echo_parca2_sure_bicimle(son->son_hareketten_gecen_ns,
								 sure_metni, sizeof(sure_metni));
					snprintf(satir, sizeof(satir),
						 "Hareketten geçen süre: %s", sure_metni);
				} else {
					snprintf(satir, sizeof(satir),
						 "Hareketten geçen süre: Öncesinde hareket yok");
				}
				cairo_move_to(cr, px + 28.0, y_imlec);
				cairo_show_text(cr, satir);
				y_imlec += 19.0;

				snprintf(satir, sizeof(satir),
					 "Değişen parçalar: %zu | Değişen piksel: %llu | Şiddet: %.2f",
					 gp->degisen_parca_sayisi,
					 (unsigned long long)gp->toplam_degisen_piksel,
					 gp->genel_degisim_siddeti);
				cairo_move_to(cr, px + 28.0, y_imlec);
				cairo_show_text(cr, satir);
				y_imlec += 19.0;

				snprintf(satir, sizeof(satir),
					 "Genel sahne: kenar=%.2f | anahtar=%zu | kıyaslanan halka=%zu",
					 gp->genel_sahne.kenar_enerjisi,
					 gp->genel_sahne.anahtar_nokta_sayisi,
					 son->eslesme_sayisi);
				cairo_move_to(cr, px + 28.0, y_imlec);
				cairo_show_text(cr, satir);
				y_imlec += 19.0;

				if (gp->eylem_karsilastirma.mevcut) {
					const echo_eylem_karsilastirma *ek = &gp->eylem_karsilastirma;
					cairo_set_source_rgba(cr, 0.56, 0.94, 0.72, 1.0);
					snprintf(satir, sizeof(satir),
						 "İlk sahneye göre: yeni=%zu kaybolan=%zu sabit=%zu yön=%.3f",
						 ek->sahne_farki.yeni_beliren_yapi,
						 ek->sahne_farki.kaybolan_yapi,
						 ek->sahne_farki.sabit_kalan_yapi,
						 ek->sahne_farki.yon_benzerligi);
					cairo_move_to(cr, px + 28.0, y_imlec);
					cairo_show_text(cr, satir);
					y_imlec += 19.0;
				}
			}

			/* Etkin zincirde geriye dönük zenginleştirilmiş son hareket halkasını göster */
			if (p2->aktif_zincir_var) {
				const echo_deneyim_zinciri *az = &p2->zincirler[p2->aktif_zincir_indisi];
				size_t hi_t;
				for (hi_t = az->halka_sayisi; hi_t > 0; hi_t--) {
					const echo_zincir_halkasi *zh = &az->halkalar[hi_t - 1];
					if (zh->tur == ECHO_HALKA_HAREKET && zh->zenginlestirme_sayisi > 0) {
						const echo_zenginlestirme_kaydi *zk =
							&zh->zenginlestirmeler[zh->zenginlestirme_sayisi - 1];
						cairo_set_source_rgba(cr, 1.0, 0.92, 0.42, 1.0);
						snprintf(satir, sizeof(satir),
							 "Geriye dönük zenginleştirme (Halka #%llu, %zu kayıt):",
							 (unsigned long long)zh->halka_no,
							 zh->zenginlestirme_sayisi);
						cairo_move_to(cr, px + 28.0, y_imlec);
						cairo_show_text(cr, satir);
						y_imlec += 18.0;

						snprintf(satir, sizeof(satir),
							 "  yeni=%zu, kaybolan=%zu, sabit=%zu (px=%llu)",
							 zk->ilk_sahneye_gore_fark.yeni_beliren_yapi,
							 zk->ilk_sahneye_gore_fark.kaybolan_yapi,
							 zk->ilk_sahneye_gore_fark.sabit_kalan_yapi,
							 (unsigned long long)zk->referansa_gore_degisen_px);
						cairo_move_to(cr, px + 28.0, y_imlec);
						cairo_show_text(cr, satir);
						break;
					}
				}
			}
		}

		/* Alt sağ: Şu an uyanan zincirler */
		cairo_set_source_rgba(cr, 0.08, 0.11, 0.16, 0.95);
		cairo_rectangle(cr, sag_alt_x, alt_y, kutu_w, kutu_h);
		cairo_fill(cr);
		cairo_set_line_width(cr, 1.0);
		if (p2->son_hatirlama.uyanan_sayisi > 0) {
			cairo_set_source_rgba(cr, 0.24, 0.92, 0.56, 0.95);
		} else {
			cairo_set_source_rgba(cr, 0.42, 0.50, 0.60, 0.86);
		}
		cairo_rectangle(cr, sag_alt_x, alt_y, kutu_w, kutu_h);
		cairo_stroke(cr);

		cairo_select_font_face(cr, "DejaVu Sans Mono",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(cr, 12.0);
		cairo_set_source_rgba(cr, 0.36, 0.96, 0.64, 1.0);
		snprintf(satir, sizeof(satir), "Şu an uyanan zincirler (%zu adet)",
			 p2->son_hatirlama.uyanan_sayisi);
		cairo_move_to(cr, sag_alt_x + 12.0, alt_y + 20.0);
		cairo_show_text(cr, satir);

		cairo_select_font_face(cr, "DejaVu Sans Mono",
				       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
		cairo_set_font_size(cr, 11.0);
		y_imlec = alt_y + 42.0;

		if (p2->son_hatirlama.uyanan_sayisi == 0) {
			cairo_set_source_rgba(cr, 0.78, 0.84, 0.90, 1.0);
			cairo_move_to(cr, sag_alt_x + 12.0, y_imlec);
			cairo_show_text(cr, "Örtüşen geçmiş zincir yok (hatırlamama korundu).");
			y_imlec += 19.0;
			cairo_move_to(cr, sag_alt_x + 12.0, y_imlec);
			cairo_show_text(cr, "Zorla eşleştirme yapılmadı, hiçbir kayıt silinmedi.");
		} else {
			for (i = 0; i < p2->son_hatirlama.uyanan_sayisi && i < 4u; i++) {
				const echo_uyanan_zincir *u = &p2->son_hatirlama.uyananlar[i];
				cairo_set_source_rgba(cr, 0.94, 0.98, 1.0, 1.0);
				snprintf(satir, sizeof(satir),
					 "%zu. Zincir #%llu (Halka #%llu) | Yakınlık: %.4f",
					 i + 1,
					 (unsigned long long)u->zincir_no,
					 (unsigned long long)u->en_yakin_halka_no,
					 u->ham_yakinlik_derecesi);
				cairo_move_to(cr, sag_alt_x + 12.0, y_imlec);
				cairo_show_text(cr, satir);
				y_imlec += 18.0;

				cairo_set_source_rgba(cr, 0.64, 0.84, 0.94, 1.0);
				snprintf(satir, sizeof(satir),
					 "   yön=%.3f sabit=%zu hareket=%s",
					 u->genel_sahne_olcusu.ham_fark.yon_benzerligi,
					 u->genel_sahne_olcusu.ham_fark.sabit_kalan_yapi,
					 u->hareket_ortusmesi_var ? "örtüştü" : "yok");
				cairo_move_to(cr, sag_alt_x + 12.0, y_imlec);
				cairo_show_text(cr, satir);
				y_imlec += 21.0;
			}
		}
	}

	if (kisayol_goster) {
		cairo_set_source_rgba(cr, 0.65, 0.78, 0.90, 1.0);
		cairo_move_to(cr, px + 16.0, py + ph - 12.0);
		cairo_show_text(cr, "[N] Yeni zincir başlat   [C] Anlık sahneyi kaydet   [Q / Esc] Videoyu kaydet ve çık");
	}
}

/* ------------------------------------------- ana canlı --test-zincir motoru */

static void kisa_bekle_ms(long ms)
{
	struct timespec ts;
	ts.tv_sec = ms / 1000L;
	ts.tv_nsec = (ms % 1000L) * 1000000L;
	nanosleep(&ts, NULL);
}

static echo_el_buton x11_buton_cevir(int detail)
{
	if (detail == 3) return ECHO_EL_BTN_SAG;
	if (detail == 2) return ECHO_EL_BTN_ORTA;
	return ECHO_EL_BTN_SOL;
}

int echo_test_zincir_calistir(const echo_test_zincir_ayar *ayar)
{
	Display *dpy = NULL;
	Window root = 0;
	Window pencere = 0;
	Window tahta_pencere = 0;
	Atom wm_delete = 0;
	cairo_surface_t *win_surface = NULL;
	cairo_t *win_cr = NULL;
	cairo_surface_t *tahta_surface = NULL;
	cairo_t *tahta_cr = NULL;
	XWindowAttributes attr;
	x11_yakalayici yakalayici;
	int xi_etkin = 0;
	int xi_opcode = 0;

	int32_t w = 0;
	int32_t h = 0;
	int32_t pencere_g = 980;
	int32_t pencere_y = 600;
	int32_t tahta_x = 40;
	int32_t tahta_y = 60;
	int32_t tahta_g = 560;
	int32_t tahta_y_boy = 420;
	int32_t pen_x = 0;
	int32_t pen_y = 0;
	int32_t pen_w = 0;
	int32_t pen_h = 0;

	echo_kare tam_kare;
	uint8_t *bgra = NULL;
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	const echo_algi_paketi *son_pkt = NULL;

	video_kayit vk;
	bolum_listesi bolumler;
	int video_etkin = 0;
	int el_fd = -1;
	char el_tampon[1024];
	size_t el_tampon_uzun = 0;

	FILE *rapor = NULL;
	echo_akis_modu akis_modu = (ayar != NULL) ? ayar->akis_modu : ECHO_AKIS_STANDART;
	int pencere_ac = (ayar != NULL) ? ayar->pencere_ac : 1;
	int canli_senaryo = (ayar != NULL) ? ayar->canli_senaryo : 0;
	int32_t hedef_kare = (ayar != NULL) ? ayar->kare_sayisi : 0;
	const char *video_yolu = (ayar != NULL && ayar->video_yolu != NULL && ayar->video_yolu[0] != '\0')
		? ayar->video_yolu : "parca2_test_zincir.mp4";

	int32_t kare_no = 0;
	uint64_t baslangic_tekduze = 0;
	int64_t son_pts_ms = 0;
	int son_tik_var = 0;
	int32_t son_tik_x = 0;
	int32_t son_tik_y = 0;
	int elle_kaydet = 0;
	struct sigaction sa;

	memset(&yakalayici, 0, sizeof(yakalayici));
	memset(&tam_kare, 0, sizeof(tam_kare));
	memset(&p1, 0, sizeof(p1));
	memset(&p2, 0, sizeof(p2));
	memset(&vk, 0, sizeof(vk));
	memset(&bolumler, 0, sizeof(bolumler));

	g_zincir_durdur = 0;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = zincir_sinyal_yakala;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	dpy = XOpenDisplay(NULL);
	if (dpy == NULL) {
		fprintf(stderr, "echo Parça 2: X11 ekranına bağlanılamadı (DISPLAY erişilemiyor)\n");
		return -1;
	}
	root = DefaultRootWindow(dpy);
	if (!XGetWindowAttributes(dpy, root, &attr) || attr.width < 64 || attr.height < 64) {
		fprintf(stderr, "echo Parça 2: gerçek ekran boyutları okunamadı\n");
		XCloseDisplay(dpy);
		return -1;
	}
	w = attr.width;
	h = attr.height;

	if (echo_kare_olustur(&tam_kare, w, h) != 0 ||
	    echo_parca1_baslat(&p1, w, h, akis_modu) != 0 ||
	    echo_parca2_baslat(&p2, akis_modu) != 0) {
		fprintf(stderr, "echo Parça 2: bellek veya motor başlatılamadı\n");
		goto temizle;
	}
	bgra = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
	if (bgra == NULL) {
		fprintf(stderr, "echo Parça 2: görüntü katmanı belleği ayrılamadı\n");
		goto temizle;
	}

	if (ayar != NULL && ayar->rapor_yolu != NULL && ayar->rapor_yolu[0] != '\0') {
		rapor = fopen(ayar->rapor_yolu, "w");
	}

	x11_yakalayici_baslat(dpy, &yakalayici, w, h);

	if (ayar != NULL && ayar->el_kanal_yolu != NULL && ayar->el_kanal_yolu[0] != '\0') {
		el_fd = open(ayar->el_kanal_yolu, O_RDONLY | O_NONBLOCK);
		if (el_fd < 0) {
			fprintf(stderr, "echo Parça 2: El kanalı açılamadı (%s): %s\n",
				ayar->el_kanal_yolu, strerror(errno));
			goto temizle;
		}
	} else {
		xi_etkin = xi2_dinleyici_baslat(dpy, root, &xi_opcode);
	}

	if (pencere_ac) {
		int screen = DefaultScreen(dpy);
		int32_t win_x;
		int32_t win_y;

		if (pencere_g > w - 40) pencere_g = w - 40;
		if (pencere_y > h - 80) pencere_y = h - 80;
		win_x = w - pencere_g - 24;
		win_y = h - pencere_y - 60;
		if (win_x < 20) win_x = 20;
		if (win_y < 40) win_y = 40;

		pencere = XCreateSimpleWindow(dpy, root, win_x, win_y,
					      (unsigned int)pencere_g,
					      (unsigned int)pencere_y,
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
							pencere_g, pencere_y);
		win_cr = cairo_create(win_surface);
	}

	if (canli_senaryo) {
		int screen = DefaultScreen(dpy);
		tahta_pencere = XCreateSimpleWindow(dpy, root, tahta_x, tahta_y,
						    (unsigned int)tahta_g,
						    (unsigned int)tahta_y_boy,
						    1,
						    WhitePixel(dpy, screen),
						    BlackPixel(dpy, screen));
		pencere_utf8_baslik_ayarla(dpy, tahta_pencere,
					   "echo Parça 2 — Gerçek Ekran Etkileşim Tahtası");
		pencere_her_zaman_ustte_ozellik(dpy, tahta_pencere);
		XMapWindow(dpy, tahta_pencere);
		XMoveWindow(dpy, tahta_pencere, tahta_x, tahta_y);
		pencere_her_zaman_ustte_mesaj(dpy, root, tahta_pencere);

		tahta_surface = cairo_xlib_surface_create(dpy, tahta_pencere,
							  DefaultVisual(dpy, screen),
							  tahta_g, tahta_y_boy);
		tahta_cr = cairo_create(tahta_surface);
		tahta_ciz(tahta_cr, tahta_g, tahta_y_boy, TAHTA_BASLANGIC, "Başlangıç sahnesi");
		cairo_surface_flush(tahta_surface);
		XFlush(dpy);
		kisa_bekle_ms(220);
		if (hedef_kare <= 0) {
			hedef_kare = 95;
		}
	} else {
		XFlush(dpy);
		kisa_bekle_ms(120);
	}

	if (video_ac(&vk, video_yolu, w, h) == 0) {
		video_etkin = 1;
	}

	{
		echo_zaman bas = echo_zaman_simdi();
		char baslik[320];
		baslangic_tekduze = bas.tekduze_ns;
		fprintf(stdout,
			"echo Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Başladı\n"
			"  Makine zamanı: %llu ns\n"
			"  İnsan zamanı: %s\n"
			"  Gerçek ekran çözünürlüğü: %dx%d (MIT-SHM: %s, İmleç: %s)\n"
			"  El hareket kaynağı: %s\n"
			"  Video kaydı: %s\n"
			"  Kısayollar: [N] Yeni zincir başlat | [C] Anlık sahneyi kaydet | [Q / Esc / Ctrl+C] Kaydet ve çık\n",
			(unsigned long long)bas.makine_ns,
			bas.insan_zamani, w, h,
			yakalayici.shm_etkin ? "açık" : "kapalı",
			yakalayici.xfixes_etkin ? "açık" : "kapalı",
			(el_fd >= 0) ? ayar->el_kanal_yolu : (xi_etkin ? "Gerçek XInput2 ham fare/klavye" : "kapalı"),
			video_etkin ? video_yolu : "kapalı");
		fflush(stdout);

		snprintf(baslik, sizeof(baslik),
			 "Canlı zincir başlangıcı — %s | Makine zamanı: %llu ns",
			 bas.insan_zamani, (unsigned long long)bas.makine_ns);
		bolum_ekle(&bolumler, 0, baslik);
	}

	while (!g_zincir_durdur && (hedef_kare <= 0 || kare_no < hedef_kare)) {
		echo_zaman simdi;
		int64_t pts_ms;
		int bu_karede_hareket_geldi = 0;

		/* X11 pencere ve gerçek XInput2 ham hareket olaylarını işle */
		while (XPending(dpy) > 0) {
			XEvent ev;
			XNextEvent(dpy, &ev);

			if (ev.type == GenericEvent && xi_etkin &&
			    ev.xcookie.extension == xi_opcode &&
			    XGetEventData(dpy, &ev.xcookie)) {
				XIRawEvent *raw = (XIRawEvent *)ev.xcookie.data;
				echo_zaman hz = echo_zaman_simdi();
				int evtype = ev.xcookie.evtype;

				if (evtype == XI_RawButtonPress || evtype == XI_RawButtonRelease) {
					Window r_ret;
					Window c_ret;
					int rx = 0;
					int ry = 0;
					int wx = 0;
					int wy = 0;
					unsigned int mask_ret = 0;
					int icinde = 0;

					if (XQueryPointer(dpy, root, &r_ret, &c_ret,
							  &rx, &ry, &wx, &wy, &mask_ret)) {
						if (pencere != 0 && pen_w > 0 &&
						    rx >= pen_x && rx <= pen_x + pen_w &&
						    ry >= pen_y && ry <= pen_y + pen_h) {
							icinde = 1;
						}
						if (!icinde && raw->detail >= 1 && raw->detail <= 3) {
							echo_el_olayi mov;
							echo_el_olayi btn;
							char bsatir[64];

							snprintf(bsatir, sizeof(bsatir), "MOVE_ABS %d %d", rx, ry);
							if (echo_el_satir_ayristir(bsatir, &mov) == 1) {
								(void)echo_parca1_el_olayi_isle(&p1, &mov, &hz);
								(void)echo_parca2_el_hareketi_ekle(&p2, &mov, &hz);
							}
							memset(&btn, 0, sizeof(btn));
							btn.tur = (evtype == XI_RawButtonPress)
								? ECHO_EL_BTN_DOWN : ECHO_EL_BTN_UP;
							btn.buton = x11_buton_cevir(raw->detail);
							echo_el_olay_metin(&btn, btn.ham_metin, sizeof(btn.ham_metin));
							(void)echo_parca1_el_olayi_isle(&p1, &btn, &hz);
							(void)echo_parca2_el_hareketi_ekle(&p2, &btn, &hz);
							son_tik_var = 1;
							son_tik_x = (int32_t)rx;
							son_tik_y = (int32_t)ry;
							bu_karede_hareket_geldi = 1;
						}
					}
				} else if (evtype == XI_RawKeyPress || evtype == XI_RawKeyRelease) {
					int kod = raw->detail;
					if (kod >= 1 && kod <= 248) {
						echo_el_olayi tus;
						memset(&tus, 0, sizeof(tus));
						tus.tur = (evtype == XI_RawKeyPress)
							? ECHO_EL_KEY_DOWN : ECHO_EL_KEY_UP;
						tus.a = kod;
						echo_el_olay_metin(&tus, tus.ham_metin, sizeof(tus.ham_metin));
						(void)echo_parca1_el_olayi_isle(&p1, &tus, &hz);
						(void)echo_parca2_el_hareketi_ekle(&p2, &tus, &hz);
						bu_karede_hareket_geldi = 1;
					}
				}
				XFreeEventData(dpy, &ev.xcookie);
				continue;
			}

			if (pencere != 0 && ev.xany.window == pencere) {
				if (ev.type == MapNotify) {
					pencere_her_zaman_ustte_mesaj(dpy, root, pencere);
				} else if (ev.type == ClientMessage &&
					   (Atom)ev.xclient.data.l[0] == wm_delete) {
					g_zincir_durdur = 1;
				} else if (ev.type == KeyPress) {
					KeySym ks = XLookupKeysym(&ev.xkey, 0);
					if (ks == XK_Escape || ks == XK_q || ks == XK_Q) {
						g_zincir_durdur = 1;
					} else if (ks == XK_n || ks == XK_N) {
						echo_zaman nz = echo_zaman_simdi();
						(void)echo_parca2_yeni_zincir_baslat(&p2, "Elle başlatılan zincir", &nz);
						elle_kaydet = 1;
					} else if (ks == XK_c || ks == XK_C) {
						elle_kaydet = 1;
					}
				}
			}
		}
		if (g_zincir_durdur) {
			break;
		}

		/* İsteğe bağlı --canli-senaryo: gerçek X11 tahta penceresinde canlı adımlar */
		if (canli_senaryo && tahta_cr != NULL) {
			echo_zaman sz = echo_zaman_simdi();
			echo_el_olayi el;

			if (kare_no == 6) {
				/* Sağ üst köşeye tıklama -> ortada panel açılması */
				char mstr[64];
				snprintf(mstr, sizeof(mstr), "MOVE_ABS %d %d", tahta_x + tahta_g - 75, tahta_y + 45);
				(void)echo_el_satir_ayristir(mstr, &el);
				(void)echo_parca1_el_olayi_isle(&p1, &el, &sz);
				(void)echo_parca2_el_hareketi_ekle(&p2, &el, &sz);

				(void)echo_el_satir_ayristir("BTN_DOWN L", &el);
				(void)echo_parca1_el_olayi_isle(&p1, &el, &sz);
				(void)echo_parca2_el_hareketi_ekle(&p2, &el, &sz);
				son_tik_var = 1;
				son_tik_x = tahta_x + tahta_g - 75;
				son_tik_y = tahta_y + 45;
				bu_karede_hareket_geldi = 1;
			} else if (kare_no == 10) {
				tahta_ciz(tahta_cr, tahta_g, tahta_y_boy, TAHTA_ORTA_PANEL,
					  "Senaryo 1: Ortada panel belirdi");
				cairo_surface_flush(tahta_surface);
				XFlush(dpy);
			} else if (kare_no == 20) {
				tahta_ciz(tahta_cr, tahta_g, tahta_y_boy, TAHTA_BASLANGIC,
					  "Senaryo 1: Ortadaki panel kayboldu");
				cairo_surface_flush(tahta_surface);
				XFlush(dpy);
			} else if (kare_no == 28) {
				/* Aynı başlangıç sahnesinde Hayır düğmesine farklı hareket -> otomatik Zincir #2 */
				char mstr[64];
				snprintf(mstr, sizeof(mstr), "MOVE_ABS %d %d", tahta_x + tahta_g - 110, tahta_y + tahta_y_boy - 54);
				(void)echo_el_satir_ayristir(mstr, &el);
				(void)echo_parca1_el_olayi_isle(&p1, &el, &sz);
				(void)echo_parca2_el_hareketi_ekle(&p2, &el, &sz);

				(void)echo_el_satir_ayristir("BTN_DOWN R", &el);
				(void)echo_parca1_el_olayi_isle(&p1, &el, &sz);
				(void)echo_parca2_el_hareketi_ekle(&p2, &el, &sz);
				son_tik_var = 1;
				son_tik_x = tahta_x + tahta_g - 110;
				son_tik_y = tahta_y + tahta_y_boy - 54;
				bu_karede_hareket_geldi = 1;
			} else if (kare_no == 32) {
				tahta_ciz(tahta_cr, tahta_g, tahta_y_boy, TAHTA_HAYIR_SONUC,
					  "Senaryo 2: Hayır dalı ayrı zincirde");
				cairo_surface_flush(tahta_surface);
				XFlush(dpy);
			} else if (kare_no == 42) {
				/* Hatırlama testi: tekrar 1. bağlama dön */
				(void)echo_parca2_yeni_zincir_baslat(&p2, "Yeniden karşılaşılan ilk bağlam", &sz);
				tahta_ciz(tahta_cr, tahta_g, tahta_y_boy, TAHTA_BASLANGIC,
					  "Senaryo 3: İlk sahneye dönüş");
				cairo_surface_flush(tahta_surface);
				XFlush(dpy);
				elle_kaydet = 1;
			} else if (kare_no == 50) {
				char mstr[64];
				snprintf(mstr, sizeof(mstr), "MOVE_ABS %d %d", tahta_x + tahta_g - 75, tahta_y + 45);
				(void)echo_el_satir_ayristir(mstr, &el);
				(void)echo_parca1_el_olayi_isle(&p1, &el, &sz);
				(void)echo_parca2_el_hareketi_ekle(&p2, &el, &sz);

				(void)echo_el_satir_ayristir("BTN_DOWN L", &el);
				(void)echo_parca1_el_olayi_isle(&p1, &el, &sz);
				(void)echo_parca2_el_hareketi_ekle(&p2, &el, &sz);
				son_tik_var = 1;
				son_tik_x = tahta_x + tahta_g - 75;
				son_tik_y = tahta_y + 45;
				bu_karede_hareket_geldi = 1;
			} else if (kare_no == 56) {
				tahta_ciz(tahta_cr, tahta_g, tahta_y_boy, TAHTA_ORTA_PANEL,
					  "Senaryo 3: Hatırlama — Zincir #1 uyanıyor");
				cairo_surface_flush(tahta_surface);
				XFlush(dpy);
			} else if (kare_no == 72) {
				/* Hatırlamama testi: tamamen yabancı düz tek renkli sahne */
				(void)echo_parca2_yeni_zincir_baslat(&p2, "Tamamen yabancı düz yüzey", &sz);
				(void)echo_el_satir_ayristir("KEY_DOWN 65", &el);
				(void)echo_parca1_el_olayi_isle(&p1, &el, &sz);
				(void)echo_parca2_el_hareketi_ekle(&p2, &el, &sz);
				tahta_ciz(tahta_cr, tahta_g, tahta_y_boy, TAHTA_YABANCI, NULL);
				cairo_surface_flush(tahta_surface);
				XFlush(dpy);
				bu_karede_hareket_geldi = 1;
			}
		}

		/* Gerçek El -> Sinaps -> Parça 2 FIFO kanalı bağlıysa ham sinyalleri oku */
		if (el_fd >= 0) {
			ssize_t ok = read(el_fd, el_tampon + el_tampon_uzun,
					  sizeof(el_tampon) - 1u - el_tampon_uzun);
			if (ok > 0) {
				char *satir_bas = el_tampon;
				char *nl;
				el_tampon_uzun += (size_t)ok;
				el_tampon[el_tampon_uzun] = '\0';
				while ((nl = strchr(satir_bas, '\n')) != NULL) {
					echo_el_olayi el_olay;
					*nl = '\0';
					if (echo_el_satir_ayristir(satir_bas, &el_olay) == 1) {
						echo_zaman ez = echo_zaman_simdi();
						(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &ez);
						(void)echo_parca2_el_hareketi_ekle(&p2, &el_olay, &ez);
						if (el_olay.tur == ECHO_EL_MOVE_ABS) {
							son_tik_var = 1;
							son_tik_x = el_olay.a;
							son_tik_y = el_olay.b;
						}
						bu_karede_hareket_geldi = 1;
					}
					satir_bas = nl + 1;
				}
				el_tampon_uzun = strlen(satir_bas);
				if (el_tampon_uzun > 0 && satir_bas != el_tampon) {
					memmove(el_tampon, satir_bas, el_tampon_uzun);
				}
			}
		}

		if (x11_kare_yakala(dpy, root, &yakalayici, &tam_kare, bgra) != 0) {
			fprintf(stderr, "echo Parça 2: ekran karesi okunamadı\n");
			break;
		}
		kendi_pencereyi_maskele(dpy, root, pencere, &tam_kare,
					&pen_x, &pen_y, &pen_w, &pen_h);
		simdi = echo_zaman_simdi();

		pts_ms = (int64_t)((simdi.tekduze_ns - baslangic_tekduze) / 1000000ULL);
		if (kare_no > 0 && pts_ms <= son_pts_ms) {
			pts_ms = son_pts_ms + 1;
		}
		son_pts_ms = pts_ms;

		/* Parça 1: gerçek 1920x1200 kareyi değerlendir */
		son_pkt = echo_parca1_kare_degerlendir(&p1, &tam_kare, &simdi);

		/*
		 * Parça 2: ilk sahne, gerçek görsel değişim, hareket veya elle kayıt
		 * anında gerçek algı paketini canlı zincire ekle (sabit süre penceresi yok).
		 */
		if (son_pkt != NULL &&
		    (kare_no == 0 || !son_pkt->durgun || elle_kaydet)) {
			const echo_zincir_halkasi *yeni_h = echo_parca2_gozlem_ekle(&p2, son_pkt);
			elle_kaydet = 0;

			if (yeni_h != NULL) {
				char bmetin[320];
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
		} else if (bu_karede_hareket_geldi) {
			char bmetin[320];
			snprintf(bmetin, sizeof(bmetin),
				 "El hareketi kaydedildi — %s | Makine zamanı: %llu ns",
				 simdi.insan_zamani, (unsigned long long)simdi.makine_ns);
			bolum_ekle(&bolumler, pts_ms, bmetin);
		}

		if (win_cr != NULL) {
			canli_zincir_paneli_ciz(win_cr, 0.0, 0.0,
						(double)pencere_g, (double)pencere_y,
						w, h, bgra, &p2, son_pkt,
						son_tik_var, son_tik_x, son_tik_y, 1);
			cairo_surface_flush(win_surface);
			XFlush(dpy);
		}

		if (video_etkin) {
			(void)video_kare_yaz(&vk, bgra, w * 4, pts_ms);
		}

		kare_no++;
		kisa_bekle_ms(35);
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

temizle:
	if (rapor != NULL) fclose(rapor);
	if (el_fd >= 0) close(el_fd);
	x11_yakalayici_kapat(dpy, &yakalayici);
	if (tahta_cr != NULL) cairo_destroy(tahta_cr);
	if (tahta_surface != NULL) cairo_surface_destroy(tahta_surface);
	if (tahta_pencere != 0 && dpy != NULL) XDestroyWindow(dpy, tahta_pencere);
	if (win_cr != NULL) cairo_destroy(win_cr);
	if (win_surface != NULL) cairo_surface_destroy(win_surface);
	if (pencere != 0 && dpy != NULL) XDestroyWindow(dpy, pencere);
	free(bolumler.ogeler);
	free(bgra);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
	echo_kare_yoket(&tam_kare);
	if (dpy != NULL) {
		XCloseDisplay(dpy);
	}
	return 0;
}
