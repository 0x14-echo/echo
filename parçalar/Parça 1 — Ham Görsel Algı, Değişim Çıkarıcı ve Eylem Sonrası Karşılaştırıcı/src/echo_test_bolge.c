/*
 * echo_test_bolge.c — Parça 1 etkileşimli canlı doğrulama modu (--test-bolge).
 *
 * Gerçek 1920x1200 X11 ekranında:
 *   - MIT-SHM (XShmGetImage) + doğrudan piksel belleğiyle yüksek hızlı yakalama
 *   - XFixesGetCursorImage ile donanım fare imlecini kareye harmanlama
 *   - Seçili kare bölgenin 3 px DIŞINA 4 ince sınır çubuğu (kutu içi saf kalır)
 *   - Always-On-Top (_NET_WM_STATE_ABOVE) + UTF-8 Türkçe başlıklı canlı pencere
 *   - Gerçek El -> Sinaps -> ML kanalı (--el-kanal) veya ilk sahne referansı ile
 *     kılçıksız "Eylem öncesiyle karşılaştırma"
 *   - Zaman damgalı Türkçe bölüm işaretli H.264 MP4 kaydı
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca1.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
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
#include <unistd.h>

static volatile sig_atomic_t g_test_durdur = 0;

static void test_sinyal_yakala(int sig)
{
	(void)sig;
	g_test_durdur = 1;
}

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
	vk->codec_ctx->framerate = (AVRational){30, 1};
	vk->codec_ctx->gop_size = 30;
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
	if (vk->sws_ctx != NULL) {
		sws_freeContext(vk->sws_ctx);
	}
	if (vk->yuv_frame != NULL) {
		av_frame_free(&vk->yuv_frame);
	}
	if (vk->pkt != NULL) {
		av_packet_free(&vk->pkt);
	}
	if (vk->codec_ctx != NULL) {
		avcodec_free_context(&vk->codec_ctx);
	}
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

/* Donanım fare imlecini (premultiplied ARGB) kare ve BGRA üzerine harmanlar */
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
		if (sy < 0 || sy >= yk->h) {
			continue;
		}
		for (ix = 0; ix < (int32_t)cur->width; ix++) {
			int32_t sx = cx0 + ix;
			uint32_t argb;
			uint32_t a;
			uint32_t sr;
			uint32_t sg;
			uint32_t sb;
			size_t rgb_idx;
			size_t bgra_idx;

			if (sx < 0 || sx >= yk->w) {
				continue;
			}
			argb = (uint32_t)cur->pixels[(size_t)iy * (size_t)cur->width + (size_t)ix];
			a = (argb >> 24) & 0xffu;
			if (a == 0u) {
				continue;
			}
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
		/* Hızlı doğrudan 32-bit bellek yolu (XGetPixel çağrısı yok) */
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

	/* Donanım fare imlecini gerçek konumunda kareye harmanla */
	x11_imlec_harmanla(dpy, yk, rgb_kare, bgra_tampon);
	return 0;
}

static void kare_bolge_kopyala(const echo_kare *tam, int32_t bx, int32_t by,
			       int32_t kenar, echo_kare *bolge)
{
	int32_t y;

	for (y = 0; y < kenar; y++) {
		const uint8_t *src = tam->piksel +
			((size_t)(by + y) * (size_t)tam->genislik + (size_t)bx) * 3u;
		uint8_t *dst = bolge->piksel + (size_t)y * (size_t)kenar * 3u;
		memcpy(dst, src, (size_t)kenar * 3u);
	}
}

static void rastgele_bolge_sec(int32_t ekran_g, int32_t ekran_y, int32_t kenar,
			       int32_t *bx, int32_t *by)
{
	echo_zaman z0 = echo_zaman_simdi();
	uint64_t tohum = z0.makine_ns ^ (z0.tekduze_ns << 13);
	int32_t max_x = ekran_g - kenar;
	int32_t max_y = ekran_y - kenar;

	*bx = (max_x > 0) ? (int32_t)(tohum % (uint64_t)(max_x + 1)) : 0;
	tohum = tohum * 6364136223846793005ULL + 1442695040888963407ULL;
	*by = (max_y > 0) ? (int32_t)(tohum % (uint64_t)(max_y + 1)) : 0;
}

/*
 * Sabit genişlikli (monospace) bilgi paneli çizer:
 * Kare bölgede değişim olmadığında hiçbir satır veya hizalama oynamaz.
 */
static void bilgi_paneli_ciz(cairo_t *cr, double px, double py, double pw, double ph,
			     int32_t ekran_g, int32_t ekran_y,
			     int32_t bx, int32_t by, int32_t kenar,
			     const echo_algi_paketi *bolge_paket,
			     const echo_algi_paketi *genel_paket,
			     int kisayol_goster)
{
	char satir[256];

	cairo_set_source_rgba(cr, 0.06, 0.08, 0.11, 0.94);
	cairo_rectangle(cr, px, py, pw, ph);
	cairo_fill(cr);

	cairo_set_line_width(cr, 1.5);
	if (bolge_paket != NULL && !bolge_paket->durgun) {
		cairo_set_source_rgba(cr, 1.0, 0.40, 0.18, 0.95);
	} else {
		cairo_set_source_rgba(cr, 0.20, 0.82, 0.50, 0.90);
	}
	cairo_rectangle(cr, px, py, pw, ph);
	cairo_stroke(cr);

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size(cr, 14.0);
	cairo_set_source_rgba(cr, 0.35, 0.95, 0.65, 1.0);
	cairo_move_to(cr, px + 16.0, py + 26.0);
	cairo_show_text(cr, "echo Parça 1 — Canlı Bölge Doğrulaması");

	cairo_select_font_face(cr, "DejaVu Sans Mono",
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_font_size(cr, 12.5);
	cairo_set_source_rgba(cr, 0.94, 0.96, 0.98, 1.0);

	if (bolge_paket == NULL) {
		return;
	}

	snprintf(satir, sizeof(satir), "İnsan zamanı             : %s",
		 bolge_paket->zaman.insan_zamani);
	cairo_move_to(cr, px + 16.0, py + 52.0);
	cairo_show_text(cr, satir);

	snprintf(satir, sizeof(satir), "Makine zamanı            : %20llu ns",
		 (unsigned long long)bolge_paket->zaman.makine_ns);
	cairo_move_to(cr, px + 16.0, py + 72.0);
	cairo_show_text(cr, satir);

	snprintf(satir, sizeof(satir),
		 "Ekrandaki yeri ve boyutu : x=%4d, y=%4d, %3dx%3d (ekran %dx%d)",
		 bx, by, kenar, kenar, ekran_g, ekran_y);
	cairo_move_to(cr, px + 16.0, py + 96.0);
	cairo_show_text(cr, satir);

	snprintf(satir, sizeof(satir),
		 "Durum                    : %-18s | Değişen piksel: %7llu",
		 bolge_paket->durgun ? "Durgunluk korundu" : "Değişim algılandı",
		 (unsigned long long)bolge_paket->toplam_degisen_piksel);
	cairo_move_to(cr, px + 16.0, py + 118.0);
	cairo_show_text(cr, satir);

	snprintf(satir, sizeof(satir),
		 "Değişim şiddeti          : %6.2f | Değişen parçalar: %4zu adet",
		 bolge_paket->genel_degisim_siddeti,
		 bolge_paket->degisen_parca_sayisi);
	cairo_move_to(cr, px + 16.0, py + 140.0);
	cairo_show_text(cr, satir);

	if (bolge_paket->degisen_parca_sayisi > 0) {
		const echo_degisen_parca *ilk = &bolge_paket->degisen_parcalar[0];
		snprintf(satir, sizeof(satir),
			 "İlk değişen parça yeri   : x=%4d, y=%4d, %3dx%3d (şiddet=%6.2f)",
			 bx + ilk->x, by + ilk->y,
			 ilk->genislik, ilk->yukseklik, ilk->degisim_siddeti);
		cairo_move_to(cr, px + 16.0, py + 164.0);
		cairo_show_text(cr, satir);

		snprintf(satir, sizeof(satir),
			 "Değişmeden önceki içerik : kenar=%6.2f | anahtar=%5zu (%dx%d)",
			 ilk->onceki_icerik.kenar_enerjisi,
			 ilk->onceki_icerik.anahtar_nokta_sayisi,
			 ilk->onceki_icerik.genislik, ilk->onceki_icerik.yukseklik);
		cairo_move_to(cr, px + 16.0, py + 188.0);
		cairo_show_text(cr, satir);

		snprintf(satir, sizeof(satir),
			 "Değiştikten sonraki içerik: kenar=%6.2f | yeni=%4zu kaybolan=%4zu",
			 ilk->sonraki_icerik.kenar_enerjisi,
			 ilk->icerik_farki.yeni_beliren_yapi,
			 ilk->icerik_farki.kaybolan_yapi);
		cairo_move_to(cr, px + 16.0, py + 208.0);
		cairo_show_text(cr, satir);
	} else {
		if (genel_paket != NULL) {
			snprintf(satir, sizeof(satir),
				 "Genel sahne içeriği      : kenar=%6.2f | anahtar nokta=%6zu",
				 genel_paket->genel_sahne.kenar_enerjisi,
				 genel_paket->genel_sahne.anahtar_nokta_sayisi);
			cairo_move_to(cr, px + 16.0, py + 164.0);
			cairo_show_text(cr, satir);
		}
		cairo_move_to(cr, px + 16.0, py + 188.0);
		cairo_show_text(cr, "Değişmeden önceki içerik : (değişim yok, durgunluk korundu)");
		cairo_move_to(cr, px + 16.0, py + 208.0);
		cairo_show_text(cr, "Değiştikten sonraki içerik: (değişim yok, durgunluk korundu)");
	}

	if (bolge_paket->eylem_karsilastirma.mevcut) {
		const echo_eylem_karsilastirma *ek = &bolge_paket->eylem_karsilastirma;
		const char *durum_etiketi;
		if (ek->referansa_gore_degisen_px == 0) {
			durum_etiketi = "İlk sahneye döndü / birebir aynı";
		} else if (!bolge_paket->durgun) {
			durum_etiketi = "Yeni beliren içerik var";
		} else {
			durum_etiketi = "İlk sahneye göre farklı — sabit duruyor";
		}
		snprintf(satir, sizeof(satir),
			 "Eylem öncesiyle karşılaştırma: %s (%s)",
			 ek->eylem.ham_metin, durum_etiketi);
		cairo_move_to(cr, px + 16.0, py + 234.0);
		cairo_show_text(cr, satir);

		snprintf(satir, sizeof(satir),
			 "  İlk sahneye göre: px=%7llu | şiddet=%6.2f | yeni=%4zu kayb=%4zu sabit=%5zu",
			 (unsigned long long)ek->referansa_gore_degisen_px,
			 ek->referansa_gore_siddet,
			 ek->sahne_farki.yeni_beliren_yapi,
			 ek->sahne_farki.kaybolan_yapi,
			 ek->sahne_farki.sabit_kalan_yapi);
		cairo_move_to(cr, px + 16.0, py + 254.0);
		cairo_show_text(cr, satir);
	} else {
		cairo_move_to(cr, px + 16.0, py + 234.0);
		cairo_show_text(cr, "Eylem öncesiyle karşılaştırma: Referans sahne bekleniyor");
		cairo_move_to(cr, px + 16.0, py + 254.0);
		cairo_show_text(cr, "  İlk sahneye göre: —");
	}

	if (kisayol_goster) {
		cairo_set_source_rgba(cr, 0.65, 0.78, 0.88, 1.0);
		cairo_move_to(cr, px + 16.0, py + ph - 16.0);
		cairo_show_text(cr, "[R] Yeni rastgele bölge   [Space] Referansı yenile   [Q / Esc] Kaydet ve çık");
	}
}

static void video_katman_ciz(uint8_t *bgra, int32_t w, int32_t h,
			     int32_t bx, int32_t by, int32_t kenar,
			     const echo_algi_paketi *bolge_paket,
			     const echo_algi_paketi *genel_paket,
			     int panel_ciz)
{
	cairo_surface_t *yuzey = cairo_image_surface_create_for_data(
		bgra, CAIRO_FORMAT_ARGB32, w, h, w * 4);
	cairo_t *cr = cairo_create(yuzey);
	size_t i;
	double panel_x = 24.0;
	double panel_y = 24.0;
	double panel_w = 720.0;
	double panel_h = 276.0;

	/* Seçilen kare gözlem bölgesi sınırı */
	cairo_set_line_width(cr, 3.0);
	if (bolge_paket != NULL && !bolge_paket->durgun) {
		cairo_set_source_rgba(cr, 1.0, 0.35, 0.15, 0.95);
	} else {
		cairo_set_source_rgba(cr, 0.12, 0.90, 0.45, 0.95);
	}
	cairo_rectangle(cr, (double)bx + 1.5, (double)by + 1.5,
			(double)kenar - 3.0, (double)kenar - 3.0);
	cairo_stroke(cr);

	/* Bölge içindeki ayrışmış Değişen parçalar */
	if (bolge_paket != NULL) {
		cairo_set_line_width(cr, 2.0);
		cairo_set_source_rgba(cr, 1.0, 0.82, 0.15, 0.95);
		for (i = 0; i < bolge_paket->degisen_parca_sayisi; i++) {
			const echo_degisen_parca *p = &bolge_paket->degisen_parcalar[i];
			cairo_rectangle(cr,
					(double)(bx + p->x),
					(double)(by + p->y),
					(double)p->genislik,
					(double)p->yukseklik);
			cairo_stroke(cr);
		}
	}

	if (panel_ciz) {
		if (bx < (int32_t)(panel_x + panel_w + 16.0) &&
		    by < (int32_t)(panel_y + panel_h + 16.0)) {
			panel_x = (double)w - panel_w - 24.0;
			panel_y = (double)h - panel_h - 24.0;
		}
		bilgi_paneli_ciz(cr, panel_x, panel_y, panel_w, panel_h,
				 w, h, bx, by, kenar, bolge_paket, genel_paket, 0);
	}

	cairo_destroy(cr);
	cairo_surface_destroy(yuzey);
}

static void canli_pencere_ciz(cairo_t *win_cr, int32_t pencere_g, int32_t pencere_y,
			      int32_t ekran_g, int32_t ekran_y,
			      int32_t bx, int32_t by, int32_t kenar,
			      const echo_kare *bolge_kare, uint8_t *bolge_bgra,
			      const echo_algi_paketi *bolge_paket,
			      const echo_algi_paketi *genel_paket)
{
	int32_t y;
	int32_t x;
	size_t i;
	cairo_surface_t *bolge_yuzey;

	cairo_set_source_rgb(win_cr, 0.04, 0.05, 0.07);
	cairo_rectangle(win_cr, 0.0, 0.0, (double)pencere_g, (double)pencere_y);
	cairo_fill(win_cr);

	for (y = 0; y < kenar; y++) {
		const uint8_t *rgb = bolge_kare->piksel + (size_t)y * (size_t)kenar * 3u;
		uint8_t *dst = bolge_bgra + (size_t)y * (size_t)kenar * 4u;
		for (x = 0; x < kenar; x++) {
			dst[(size_t)x * 4u + 0u] = rgb[(size_t)x * 3u + 2u];
			dst[(size_t)x * 4u + 1u] = rgb[(size_t)x * 3u + 1u];
			dst[(size_t)x * 4u + 2u] = rgb[(size_t)x * 3u + 0u];
			dst[(size_t)x * 4u + 3u] = 255u;
		}
	}

	bolge_yuzey = cairo_image_surface_create_for_data(
		bolge_bgra, CAIRO_FORMAT_ARGB32, kenar, kenar, kenar * 4);
	cairo_set_source_surface(win_cr, bolge_yuzey, 16.0, 16.0);
	cairo_paint(win_cr);
	cairo_surface_destroy(bolge_yuzey);

	cairo_set_line_width(win_cr, 2.5);
	if (bolge_paket != NULL && !bolge_paket->durgun) {
		cairo_set_source_rgba(win_cr, 1.0, 0.35, 0.15, 0.95);
	} else {
		cairo_set_source_rgba(win_cr, 0.15, 0.90, 0.45, 0.95);
	}
	cairo_rectangle(win_cr, 16.0, 16.0, (double)kenar, (double)kenar);
	cairo_stroke(win_cr);

	if (bolge_paket != NULL) {
		cairo_set_line_width(win_cr, 2.0);
		cairo_set_source_rgba(win_cr, 1.0, 0.82, 0.15, 0.95);
		for (i = 0; i < bolge_paket->degisen_parca_sayisi; i++) {
			const echo_degisen_parca *p = &bolge_paket->degisen_parcalar[i];
			cairo_rectangle(win_cr,
					16.0 + (double)p->x,
					16.0 + (double)p->y,
					(double)p->genislik,
					(double)p->yukseklik);
			cairo_stroke(win_cr);
		}
	}

	bilgi_paneli_ciz(win_cr, (double)kenar + 32.0, 16.0,
			 (double)(pencere_g - kenar - 48), (double)(pencere_y - 32),
			 ekran_g, ekran_y, bx, by, kenar, bolge_paket, genel_paket, 1);
}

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
	ev.xclient.data.l[0] = 1; /* _NET_WM_STATE_ADD */
	ev.xclient.data.l[1] = (long)state_above;
	ev.xclient.data.l[2] = 0;
	ev.xclient.data.l[3] = 1;
	XSendEvent(dpy, root, False,
		   SubstructureRedirectMask | SubstructureNotifyMask, &ev);
}

typedef struct ekran_cerceve {
	Window cubuk[4]; /* 0: üst, 1: alt, 2: sol, 3: sağ */
	int etkin;
} ekran_cerceve;

static void ekran_cerceve_konumla(Display *dpy, ekran_cerceve *ec,
				  int32_t bx, int32_t by, int32_t kenar,
				  int32_t ekran_g, int32_t ekran_y)
{
	int32_t kal = 3;
	int32_t ux = bx - kal;
	int32_t uy = by - kal;
	int32_t uw = kenar + 2 * kal;
	int32_t ay = by + kenar;
	int32_t lx = bx - kal;
	int32_t rx = bx + kenar;
	int i;

	if (!ec->etkin) return;
	if (ux < 0) ux = 0;
	if (uy < 0) uy = 0;
	if (lx < 0) lx = 0;
	if (ay > ekran_y - kal) ay = ekran_y - kal;
	if (rx > ekran_g - kal) rx = ekran_g - kal;

	XMoveResizeWindow(dpy, ec->cubuk[0], ux, uy, (unsigned int)uw, (unsigned int)kal);
	XMoveResizeWindow(dpy, ec->cubuk[1], ux, ay, (unsigned int)uw, (unsigned int)kal);
	XMoveResizeWindow(dpy, ec->cubuk[2], lx, by, (unsigned int)kal, (unsigned int)kenar);
	XMoveResizeWindow(dpy, ec->cubuk[3], rx, by, (unsigned int)kal, (unsigned int)kenar);
	for (i = 0; i < 4; i++) {
		XRaiseWindow(dpy, ec->cubuk[i]);
	}
}

static void ekran_cerceve_ac(Display *dpy, Window root, ekran_cerceve *ec,
			     int32_t bx, int32_t by, int32_t kenar,
			     int32_t ekran_g, int32_t ekran_y)
{
	XSetWindowAttributes swa;
	int i;

	memset(ec, 0, sizeof(*ec));
	memset(&swa, 0, sizeof(swa));
	swa.override_redirect = True;
	swa.background_pixel = 0x22E574UL;

	for (i = 0; i < 4; i++) {
		ec->cubuk[i] = XCreateWindow(dpy, root, 0, 0, 3, 3, 0,
					     CopyFromParent, InputOutput,
					     CopyFromParent,
					     CWOverrideRedirect | CWBackPixel, &swa);
		XMapRaised(dpy, ec->cubuk[i]);
	}
	ec->etkin = 1;
	ekran_cerceve_konumla(dpy, ec, bx, by, kenar, ekran_g, ekran_y);
}

static void ekran_cerceve_kapat(Display *dpy, ekran_cerceve *ec)
{
	int i;
	if (!ec->etkin || dpy == NULL) return;
	for (i = 0; i < 4; i++) {
		if (ec->cubuk[i] != 0) {
			XDestroyWindow(dpy, ec->cubuk[i]);
			ec->cubuk[i] = 0;
		}
	}
	ec->etkin = 0;
}

int echo_test_bolge_calistir(const echo_test_bolge_ayar *ayar)
{
	Display *dpy = NULL;
	Window root;
	Window pencere = 0;
	ekran_cerceve cerceve;
	x11_yakalayici yakalayici;
	Atom wm_delete = 0;
	cairo_surface_t *win_surface = NULL;
	cairo_t *win_cr = NULL;
	XWindowAttributes attr;
	int32_t w;
	int32_t h;
	int32_t kenar;
	int32_t bx;
	int32_t by;
	int32_t pencere_g = 0;
	int32_t pencere_y = 0;
	echo_kare tam_kare;
	echo_kare bolge_kare;
	uint8_t *bgra = NULL;
	uint8_t *bolge_bgra = NULL;
	echo_parca1_motor genel_motor;
	echo_parca1_motor bolge_motor;
	const echo_algi_paketi *son_genel_paket = NULL;
	video_kayit vk;
	bolum_listesi bolumler;
	int video_etkin = 0;
	int32_t kare_no = 0;
	int32_t hedef_kare;
	int ilk_degisim_isaretlendi = 0;
	int eylem_sonrasi_isaretlendi = 0;
	int el_fd = -1;
	char el_tampon[1024];
	size_t el_tampon_uzun = 0;
	uint64_t baslangic_tekduze = 0;
	int64_t son_pts_ms = 0;
	const char *video_yolu;
	struct sigaction sa;

	if (ayar == NULL) {
		return -1;
	}

	memset(&cerceve, 0, sizeof(cerceve));
	memset(&yakalayici, 0, sizeof(yakalayici));
	memset(&tam_kare, 0, sizeof(tam_kare));
	memset(&bolge_kare, 0, sizeof(bolge_kare));
	memset(&genel_motor, 0, sizeof(genel_motor));
	memset(&bolge_motor, 0, sizeof(bolge_motor));
	memset(&vk, 0, sizeof(vk));
	memset(&bolumler, 0, sizeof(bolumler));

	g_test_durdur = 0;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = test_sinyal_yakala;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	dpy = XOpenDisplay(NULL);
	if (dpy == NULL) {
		fprintf(stderr, "echo: X11 ekranına bağlanılamadı (DISPLAY erişilemiyor)\n");
		return -1;
	}
	root = DefaultRootWindow(dpy);
	if (!XGetWindowAttributes(dpy, root, &attr) || attr.width < 64 || attr.height < 64) {
		fprintf(stderr, "echo: gerçek ekran boyutları okunamadı\n");
		XCloseDisplay(dpy);
		return -1;
	}

	w = attr.width;
	h = attr.height;
	kenar = (ayar->kenar > 0) ? ayar->kenar : 320;
	if (kenar > w) kenar = w;
	if (kenar > h) kenar = h;

	if (ayar->rastgele_konum) {
		rastgele_bolge_sec(w, h, kenar, &bx, &by);
	} else {
		bx = ayar->x;
		by = ayar->y;
		if (bx < 0) bx = 0;
		if (by < 0) by = 0;
		if (bx + kenar > w) bx = w - kenar;
		if (by + kenar > h) by = h - kenar;
	}

	if (echo_kare_olustur(&tam_kare, w, h) != 0 ||
	    echo_kare_olustur(&bolge_kare, kenar, kenar) != 0 ||
	    echo_parca1_baslat(&genel_motor, w, h, ECHO_AKIS_STANDART) != 0 ||
	    echo_parca1_baslat(&bolge_motor, kenar, kenar, ECHO_AKIS_STANDART) != 0) {
		fprintf(stderr, "echo: bellek ayrılamadı\n");
		goto temizle;
	}

	bgra = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
	bolge_bgra = (uint8_t *)malloc((size_t)kenar * (size_t)kenar * 4u);
	if (bgra == NULL || bolge_bgra == NULL) {
		fprintf(stderr, "echo: görüntü katmanı belleği ayrılamadı\n");
		goto temizle;
	}

	x11_yakalayici_baslat(dpy, &yakalayici, w, h);

	if (ayar->pencere_ac) {
		int screen = DefaultScreen(dpy);
		int32_t win_x;
		int32_t win_y;

		pencere_g = kenar + 720 + 48;
		pencere_y = (kenar > 312 ? kenar : 312) + 32;
		if (pencere_g > w - 40) pencere_g = w - 40;
		if (pencere_y > h - 40) pencere_y = h - 40;

		/* Pencereyi ve gölgesini gözlenen kare bölgeden uzağa yerleştir */
		win_x = (bx + kenar / 2 < w / 2) ? (w - pencere_g - 20) : 20;
		win_y = (by + kenar / 2 < h / 2) ? (h - pencere_y - 60) : 60;

		pencere = XCreateSimpleWindow(dpy, root, win_x, win_y,
					      (unsigned int)pencere_g,
					      (unsigned int)pencere_y,
					      1,
					      WhitePixel(dpy, screen),
					      BlackPixel(dpy, screen));
		pencere_utf8_baslik_ayarla(dpy, pencere, "echo Parça 1 — Canlı Bölge Doğrulaması");
		pencere_her_zaman_ustte_ozellik(dpy, pencere);
		XSelectInput(dpy, pencere, ExposureMask | KeyPressMask | StructureNotifyMask);
		wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
		XSetWMProtocols(dpy, pencere, &wm_delete, 1);
		XMapWindow(dpy, pencere);
		XMoveWindow(dpy, pencere, win_x, win_y);
		pencere_her_zaman_ustte_mesaj(dpy, root, pencere);
		ekran_cerceve_ac(dpy, root, &cerceve, bx, by, kenar, w, h);
		XFlush(dpy);

		win_surface = cairo_xlib_surface_create(dpy, pencere,
							DefaultVisual(dpy, screen),
							pencere_g, pencere_y);
		win_cr = cairo_create(win_surface);
	}

	if (ayar->el_kanal_yolu != NULL && ayar->el_kanal_yolu[0] != '\0') {
		el_fd = open(ayar->el_kanal_yolu, O_RDONLY | O_NONBLOCK);
		if (el_fd < 0) {
			fprintf(stderr, "echo: El kanalı açılamadı (%s): %s\n",
				ayar->el_kanal_yolu, strerror(errno));
			goto temizle;
		}
	}

	video_yolu = (ayar->video_yolu != NULL && ayar->video_yolu[0] != '\0')
		? ayar->video_yolu
		: "parca1_test_bolge.mp4";
	if (video_ac(&vk, video_yolu, w, h) == 0) {
		video_etkin = 1;
	} else {
		fprintf(stderr, "echo: uyarı — MP4 video kaydedici açılamadı (%s)\n", video_yolu);
	}

	hedef_kare = ayar->kare_sayisi;

	{
		echo_zaman bas = echo_zaman_simdi();
		char baslik[320];
		baslangic_tekduze = bas.tekduze_ns;
		fprintf(stdout,
			"echo Parça 1 — Canlı Bölge Doğrulaması Başladı\n"
			"  Makine zamanı: %llu ns\n"
			"  İnsan zamanı: %s\n"
			"  Gerçek ekran çözünürlüğü: %dx%d (MIT-SHM: %s, İmleç: %s)\n"
			"  Ekrandaki yeri ve boyutu (kare gözlem bölgesi): x=%d, y=%d, %dx%d\n"
			"  Video kaydı: %s\n"
			"  El kanalı: %s\n"
			"  Kısayollar: [R] Yeni rastgele bölge | [Space] Referansı yenile | [Q / Esc / Ctrl+C] Kaydet ve çık\n",
			(unsigned long long)bas.makine_ns,
			bas.insan_zamani, w, h,
			yakalayici.shm_etkin ? "açık" : "kapalı",
			yakalayici.xfixes_etkin ? "açık" : "kapalı",
			bx, by, kenar, kenar,
			video_etkin ? video_yolu : "kapalı",
			(el_fd >= 0) ? ayar->el_kanal_yolu : "bağlı değil (ilk sahne referans alınır)");
		fflush(stdout);

		snprintf(baslik, sizeof(baslik),
			 "Gözlem başlangıcı — %s | Makine zamanı: %llu ns",
			 bas.insan_zamani, (unsigned long long)bas.makine_ns);
		bolum_ekle(&bolumler, 0, baslik);
	}

	while (!g_test_durdur && (hedef_kare <= 0 || kare_no < hedef_kare)) {
		echo_zaman simdi;
		const echo_algi_paketi *bolge_paket;
		int64_t pts_ms;

		/* Canlı pencere olaylarını işle */
		while (pencere != 0 && XPending(dpy) > 0) {
			XEvent ev;
			XNextEvent(dpy, &ev);
			if (ev.type == MapNotify) {
				/* KWin pencereyi yönettiği anda Always-On-Top kilidini tekrar ilet */
				pencere_her_zaman_ustte_mesaj(dpy, root, pencere);
			} else if (ev.type == ClientMessage &&
				   (Atom)ev.xclient.data.l[0] == wm_delete) {
				g_test_durdur = 1;
			} else if (ev.type == KeyPress) {
				KeySym ks = XLookupKeysym(&ev.xkey, 0);
				if (ks == XK_Escape || ks == XK_q || ks == XK_Q) {
					g_test_durdur = 1;
				} else if (ks == XK_r || ks == XK_R) {
					rastgele_bolge_sec(w, h, kenar, &bx, &by);
					ekran_cerceve_konumla(dpy, &cerceve, bx, by, kenar, w, h);
					echo_parca1_yoket(&bolge_motor);
					(void)echo_parca1_baslat(&bolge_motor, kenar, kenar,
								 ECHO_AKIS_STANDART);
					ilk_degisim_isaretlendi = 0;
				} else if (ks == XK_space) {
					echo_zaman rz = echo_zaman_simdi();
					(void)echo_parca1_referans_kilitle(&bolge_motor,
									   "İlk sahne referansı", &rz);
					eylem_sonrasi_isaretlendi = 0;
				}
			}
		}
		if (g_test_durdur) {
			break;
		}

		if (x11_kare_yakala(dpy, root, &yakalayici, &tam_kare, bgra) != 0) {
			fprintf(stderr, "echo: ekran karesi okunamadı\n");
			break;
		}
		kare_bolge_kopyala(&tam_kare, bx, by, kenar, &bolge_kare);
		simdi = echo_zaman_simdi();

		pts_ms = (int64_t)((simdi.tekduze_ns - baslangic_tekduze) / 1000000ULL);
		if (kare_no > 0 && pts_ms <= son_pts_ms) {
			pts_ms = son_pts_ms + 1;
		}
		son_pts_ms = pts_ms;

		/* Gerçek El -> Sinaps -> ML kanalından gelen ham hareket sinyallerini oku */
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
						char baslik[320];
						(void)echo_parca1_el_olayi_isle(&genel_motor, &el_olay, &simdi);
						(void)echo_parca1_el_olayi_isle(&bolge_motor, &el_olay, &simdi);
						eylem_sonrasi_isaretlendi = 0;
						snprintf(baslik, sizeof(baslik),
							 "El sinyali (%s) — %s | Makine zamanı: %llu ns",
							 el_olay.ham_metin, simdi.insan_zamani,
							 (unsigned long long)simdi.makine_ns);
						bolum_ekle(&bolumler, pts_ms, baslik);
					}
					satir_bas = nl + 1;
				}
				el_tampon_uzun = strlen(satir_bas);
				if (el_tampon_uzun > 0 && satir_bas != el_tampon) {
					memmove(el_tampon, satir_bas, el_tampon_uzun);
				}
			}
		}

		/*
		 * Yüksek kare hızı: 320x320 gözlem bölgesi her karede (<1 ms) tam
		 * çözünürlükte değerlendirilir; tam 1920x1200 genel sahne ilk karede
		 * çıkarılır ve sonraki karelerde hızlı tepkiyi yavaşlatmaz.
		 */
		if (kare_no == 0) {
			son_genel_paket = echo_parca1_kare_degerlendir(&genel_motor, &tam_kare, &simdi);
		}
		bolge_paket = echo_parca1_kare_degerlendir(&bolge_motor, &bolge_kare, &simdi);

		/*
		 * El kanalı bağlı değilse ilk yerleşmiş durgun kareyi (kare_no >= 2,
		 * açılış/fontconfig satırları bittikten sonra) başlangıç referansı
		 * olarak kilitle.
		 */
		if (el_fd < 0 && kare_no >= 2 && bolge_motor.ilk_sahne_alindi &&
		    !bolge_motor.eylem_bekleniyor && bolge_paket != NULL && bolge_paket->durgun) {
			(void)echo_parca1_referans_kilitle(&bolge_motor, "İlk sahne referansı", &simdi);
		}

		if (bolge_paket != NULL) {
			if (!ilk_degisim_isaretlendi && !bolge_paket->durgun) {
				char baslik[320];
				ilk_degisim_isaretlendi = 1;
				snprintf(baslik, sizeof(baslik),
					 "Bölgede değişim algılandı (%zu parça, şiddet %.2f) — %s | Makine zamanı: %llu ns",
					 bolge_paket->degisen_parca_sayisi,
					 bolge_paket->genel_degisim_siddeti,
					 simdi.insan_zamani,
					 (unsigned long long)simdi.makine_ns);
				bolum_ekle(&bolumler, pts_ms, baslik);
			}
			if (!eylem_sonrasi_isaretlendi && bolge_paket->eylem_karsilastirma.mevcut &&
			    bolge_paket->eylem_karsilastirma.referansa_gore_degisen_px > 0) {
				char baslik[320];
				eylem_sonrasi_isaretlendi = 1;
				snprintf(baslik, sizeof(baslik),
					 "Eylem öncesiyle karşılaştırma (%llu px fark) — %s | Makine zamanı: %llu ns",
					 (unsigned long long)bolge_paket->eylem_karsilastirma.referansa_gore_degisen_px,
					 simdi.insan_zamani,
					 (unsigned long long)simdi.makine_ns);
				bolum_ekle(&bolumler, pts_ms, baslik);
			}

			if (win_cr == NULL && (kare_no == 0 || !bolge_paket->durgun)) {
				fprintf(stdout,
					"\n[Kare %d] İnsan zamanı: %s | Makine zamanı: %llu ns\n"
					"  Ekrandaki yeri ve boyutu: x=%d, y=%d, %dx%d\n"
					"  Durum: %s | Değişen piksel: %llu | Değişim şiddeti: %.2f | Değişen parçalar: %zu\n",
					kare_no + 1,
					bolge_paket->zaman.insan_zamani,
					(unsigned long long)bolge_paket->zaman.makine_ns,
					bx, by, kenar, kenar,
					bolge_paket->durgun ? "Durgunluk korundu" : "Değişim algılandı",
					(unsigned long long)bolge_paket->toplam_degisen_piksel,
					bolge_paket->genel_degisim_siddeti,
					bolge_paket->degisen_parca_sayisi);
				fflush(stdout);
			}
		}

		if (win_cr != NULL) {
			canli_pencere_ciz(win_cr, pencere_g, pencere_y, w, h,
					  bx, by, kenar, &bolge_kare, bolge_bgra,
					  bolge_paket, son_genel_paket);
			cairo_surface_flush(win_surface);
			XFlush(dpy);
		}

		if (video_etkin) {
			video_katman_ciz(bgra, w, h, bx, by, kenar, bolge_paket, son_genel_paket,
					 win_cr == NULL);
			(void)video_kare_yaz(&vk, bgra, w * 4, pts_ms);
		}

		kare_no++;
	}

	{
		echo_zaman bitis = echo_zaman_simdi();
		char baslik[320];
		snprintf(baslik, sizeof(baslik),
			 "Gözlem tamamlandı (%d kare) — %s | Makine zamanı: %llu ns",
			 kare_no, bitis.insan_zamani, (unsigned long long)bitis.makine_ns);
		bolum_ekle(&bolumler, son_pts_ms + 1, baslik);
	}

	if (video_etkin) {
		video_kapat(&vk, &bolumler, son_pts_ms + 500);
		fprintf(stdout, "\nDoğrulama videosu kaydedildi: %s (toplam %zu zaman damgalı bölüm)\n",
			video_yolu, bolumler.sayi);
	}

temizle:
	if (el_fd >= 0) close(el_fd);
	ekran_cerceve_kapat(dpy, &cerceve);
	x11_yakalayici_kapat(dpy, &yakalayici);
	if (win_cr != NULL) cairo_destroy(win_cr);
	if (win_surface != NULL) cairo_surface_destroy(win_surface);
	if (pencere != 0 && dpy != NULL) XDestroyWindow(dpy, pencere);
	free(bolumler.ogeler);
	free(bolge_bgra);
	free(bgra);
	echo_parca1_yoket(&bolge_motor);
	echo_parca1_yoket(&genel_motor);
	echo_kare_yoket(&bolge_kare);
	echo_kare_yoket(&tam_kare);
	if (dpy != NULL) {
		XCloseDisplay(dpy);
	}
	return 0;
}
