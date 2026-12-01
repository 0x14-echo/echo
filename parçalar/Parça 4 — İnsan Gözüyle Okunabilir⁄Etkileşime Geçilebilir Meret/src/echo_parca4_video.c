/*
 * echo_parca4_video.c — Dal bazlı H.264 akış kaydedici, 0-gecikmeli native
 * oynatma/sarma çözücüsü ve gömülü `AVChapter` + `ffmetadata` MP4 yazıcı.
 *
 * Tasarım (KISS + Sıfır Darboğaz):
 *   - Her gerçek çözünürlüklü RGB24 ekran karesi bir kez `libx264`
 *     (`ultrafast`, `zerolatency`, `gop_size=8`, `max_b_frames=0`) ile
 *     kodlanır ve dalın eklemeli bellek içi `paketler[]` dizisine eklenir
 *     (silme, budama veya üst kapasite sınırı yoktur).
 *   - Native pencere ileri/geri sararken veya bölüme zıplarken disk/HTTP
 *     beklemez; `echo_video_cozucu` en yakın anahtar kareden (en fazla 7
 *     paket geri) doğrudan bellekteki H.264 paketlerini ~3-5 ms içinde
 *     `ARGB8888` (`AV_PIX_FMT_BGRA`) tamponuna çözer.
 *   - Kalıcı arşiv olarak her dalın `+faststart` H.264 MP4 dosyası gömülü
 *     `AVChapter` başlıkları ve `.ffmetadata` eşleniğiyle diske mühürlenir.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca4.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct video_kodlayici {
	AVCodecContext *codec_ctx;
	struct SwsContext *sws_ctx;
	AVFrame *yuv_frame;
	AVPacket *pkt;
	int32_t kod_w;
	int32_t kod_h;
} video_kodlayici;

typedef struct video_cozucu_ic {
	AVCodecContext *codec_ctx;
	struct SwsContext *sws_ctx;
	AVFrame *yuv_frame;
	AVFrame *gecici_frame;
	AVPacket *pkt;
	int32_t kaynak_w;
	int32_t kaynak_h;
	int32_t hedef_w;
	int32_t hedef_h;
} video_cozucu_ic;

typedef struct pencere_kayit_ic {
	AVFormatContext *fmt_ctx;
	AVStream *stream;
	AVCodecContext *codec_ctx;
	struct SwsContext *sws_ctx;
	AVFrame *yuv_frame;
	AVPacket *pkt;
	int32_t kod_w;
	int32_t kod_h;
	int64_t son_pts_ms;
} pencere_kayit_ic;

/* ------------------------------------------- ffmetadata yardımcıları */

static void ffmetadata_kacis_yaz(FILE *f, const char *s)
{
	const char *p;

	if (f == NULL || s == NULL) {
		return;
	}
	for (p = s; *p != '\0'; p++) {
		if (*p == '=' || *p == ';' || *p == '#' || *p == '\\' || *p == '\n') {
			fputc('\\', f);
		}
		if (*p == '\n') {
			fputc(' ', f);
		} else {
			fputc(*p, f);
		}
	}
}

static void ffmetadata_yaz(const char *yol,
			   const echo_bolum *bolumler,
			   size_t bolum_sayisi,
			   int64_t son_ms)
{
	FILE *f;
	size_t i;

	if (yol == NULL || yol[0] == '\0') {
		return;
	}
	f = fopen(yol, "w");
	if (f == NULL) {
		return;
	}
	fprintf(f, ";FFMETADATA1\n");
	fprintf(f, "title=echo Parça 4 — Dal Kaydı\n");
	for (i = 0; i < bolum_sayisi; i++) {
		int64_t bas = bolumler[i].zaman_ms;
		int64_t bit = (i + 1u < bolum_sayisi) ? bolumler[i + 1u].zaman_ms : son_ms;
		if (bit <= bas) {
			bit = bas + 1;
		}
		fprintf(f, "\n[CHAPTER]\n");
		fprintf(f, "TIMEBASE=1/1000\n");
		fprintf(f, "START=%lld\n", (long long)bas);
		fprintf(f, "END=%lld\n", (long long)bit);
		fprintf(f, "title=");
		ffmetadata_kacis_yaz(f, bolumler[i].baslik);
		fprintf(f, " | Makine zamanı: %llu ns\n",
			(unsigned long long)bolumler[i].zaman.makine_ns);
	}
	fclose(f);
}

/* ------------------------------------------- dal bazlı H.264 kaydedici */

int echo_dal_video_baslat(echo_dal_video *v,
			  int32_t genislik,
			  int32_t yukseklik,
			  const char *kayit_dizini,
			  uint64_t dal_no)
{
	video_kodlayici *kod;
	const AVCodec *codec;
	int32_t cw;
	int32_t ch;

	if (v == NULL || genislik <= 0 || yukseklik <= 0 || kayit_dizini == NULL) {
		return -1;
	}
	memset(v, 0, sizeof(*v));
	v->dal_no = dal_no;
	v->genislik = genislik;
	v->yukseklik = yukseklik;

	cw = (genislik & 1) ? (genislik + 1) : genislik;
	ch = (yukseklik & 1) ? (yukseklik + 1) : yukseklik;

	snprintf(v->video_yolu, sizeof(v->video_yolu),
		 "%s/dal_%llu.mp4", kayit_dizini, (unsigned long long)dal_no);
	snprintf(v->metadata_yolu, sizeof(v->metadata_yolu),
		 "%s/dal_%llu.ffmetadata", kayit_dizini, (unsigned long long)dal_no);

	av_log_set_level(AV_LOG_ERROR);

	kod = (video_kodlayici *)calloc(1u, sizeof(video_kodlayici));
	if (kod == NULL) {
		return -1;
	}
	kod->kod_w = cw;
	kod->kod_h = ch;

	codec = avcodec_find_encoder_by_name("libx264");
	if (codec == NULL) {
		codec = avcodec_find_encoder(AV_CODEC_ID_H264);
	}
	if (codec == NULL) {
		free(kod);
		return -1;
	}

	kod->codec_ctx = avcodec_alloc_context3(codec);
	if (kod->codec_ctx == NULL) {
		free(kod);
		return -1;
	}
	kod->codec_ctx->width = cw;
	kod->codec_ctx->height = ch;
	kod->codec_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
	kod->codec_ctx->time_base = (AVRational){1, 1000};
	kod->codec_ctx->framerate = (AVRational){15, 1};
	/* Kısa GOP (8): 1:1 zaman çizelgesi sarmada en fazla 7 paket çözümü (<5 ms) */
	kod->codec_ctx->gop_size = 8;
	kod->codec_ctx->max_b_frames = 0;
	kod->codec_ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

	(void)av_opt_set(kod->codec_ctx->priv_data, "preset", "ultrafast", 0);
	(void)av_opt_set(kod->codec_ctx->priv_data, "tune", "zerolatency", 0);
	(void)av_opt_set(kod->codec_ctx->priv_data, "profile", "baseline", 0);
	(void)av_opt_set(kod->codec_ctx->priv_data, "crf", "23", 0);

	if (avcodec_open2(kod->codec_ctx, codec, NULL) < 0) {
		avcodec_free_context(&kod->codec_ctx);
		free(kod);
		return -1;
	}

	if (kod->codec_ctx->extradata != NULL && kod->codec_ctx->extradata_size > 0) {
		v->ek_veri = (uint8_t *)malloc((size_t)kod->codec_ctx->extradata_size);
		if (v->ek_veri == NULL) {
			avcodec_free_context(&kod->codec_ctx);
			free(kod);
			return -1;
		}
		memcpy(v->ek_veri, kod->codec_ctx->extradata,
		       (size_t)kod->codec_ctx->extradata_size);
		v->ek_veri_boyutu = (size_t)kod->codec_ctx->extradata_size;
	}

	kod->yuv_frame = av_frame_alloc();
	kod->pkt = av_packet_alloc();
	if (kod->yuv_frame == NULL || kod->pkt == NULL) {
		if (kod->yuv_frame != NULL) av_frame_free(&kod->yuv_frame);
		if (kod->pkt != NULL) av_packet_free(&kod->pkt);
		free(v->ek_veri);
		v->ek_veri = NULL;
		avcodec_free_context(&kod->codec_ctx);
		free(kod);
		return -1;
	}
	kod->yuv_frame->format = kod->codec_ctx->pix_fmt;
	kod->yuv_frame->width = cw;
	kod->yuv_frame->height = ch;
	if (av_frame_get_buffer(kod->yuv_frame, 32) < 0) {
		av_frame_free(&kod->yuv_frame);
		av_packet_free(&kod->pkt);
		free(v->ek_veri);
		v->ek_veri = NULL;
		avcodec_free_context(&kod->codec_ctx);
		free(kod);
		return -1;
	}

	kod->sws_ctx = sws_getContext(genislik, yukseklik, AV_PIX_FMT_RGB24,
				      cw, ch, AV_PIX_FMT_YUV420P,
				      SWS_POINT, NULL, NULL, NULL);
	if (kod->sws_ctx == NULL) {
		av_frame_free(&kod->yuv_frame);
		av_packet_free(&kod->pkt);
		free(v->ek_veri);
		v->ek_veri = NULL;
		avcodec_free_context(&kod->codec_ctx);
		free(kod);
		return -1;
	}

	v->son_kare_boyutu = (size_t)genislik * (size_t)yukseklik * 3u;
	v->son_kare_rgb = (uint8_t *)malloc(v->son_kare_boyutu);
	if (v->son_kare_rgb == NULL) {
		sws_freeContext(kod->sws_ctx);
		av_frame_free(&kod->yuv_frame);
		av_packet_free(&kod->pkt);
		free(v->ek_veri);
		v->ek_veri = NULL;
		avcodec_free_context(&kod->codec_ctx);
		free(kod);
		return -1;
	}

	v->kodlayici_ic = kod;
	v->hazir = 1;
	return 0;
}

int echo_dal_video_kare_ekle(echo_dal_video *v,
			     const echo_kare *kare,
			     int64_t pts_ms)
{
	video_kodlayici *kod;
	const uint8_t *src_slices[1];
	int src_strides[1];
	int ret;

	if (v == NULL || !v->hazir || v->kodlayici_ic == NULL ||
	    kare == NULL || kare->piksel == NULL) {
		return -1;
	}
	if (kare->genislik != v->genislik || kare->yukseklik != v->yukseklik) {
		return -1;
	}
	kod = (video_kodlayici *)v->kodlayici_ic;

	if (v->son_kare_rgb != NULL) {
		memcpy(v->son_kare_rgb, kare->piksel, v->son_kare_boyutu);
		v->son_kare_var = 1;
	}

	if (av_frame_make_writable(kod->yuv_frame) < 0) {
		return -1;
	}
	src_slices[0] = kare->piksel;
	src_strides[0] = kare->genislik * 3;
	sws_scale(kod->sws_ctx, src_slices, src_strides, 0, kare->yukseklik,
		  kod->yuv_frame->data, kod->yuv_frame->linesize);

	if (v->kare_sayisi > 0ULL && pts_ms <= v->son_pts_ms) {
		pts_ms = v->son_pts_ms + 1;
	}
	kod->yuv_frame->pts = pts_ms;

	if (avcodec_send_frame(kod->codec_ctx, kod->yuv_frame) < 0) {
		return -1;
	}

	while (1) {
		echo_h264_paket *hedef;
		uint8_t *kopya = NULL;

		ret = avcodec_receive_packet(kod->codec_ctx, kod->pkt);
		if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
			break;
		}
		if (ret < 0) {
			return -1;
		}

		if (v->paket_sayisi == v->paket_kapasitesi) {
			size_t yeni_kap = (v->paket_kapasitesi == 0u)
				? 64u : v->paket_kapasitesi * 2u;
			echo_h264_paket *yeni = (echo_h264_paket *)realloc(
				v->paketler, yeni_kap * sizeof(echo_h264_paket));
			if (yeni == NULL) {
				av_packet_unref(kod->pkt);
				return -1;
			}
			v->paketler = yeni;
			v->paket_kapasitesi = yeni_kap;
		}

		if (kod->pkt->size > 0) {
			kopya = (uint8_t *)malloc((size_t)kod->pkt->size);
			if (kopya == NULL) {
				av_packet_unref(kod->pkt);
				return -1;
			}
			memcpy(kopya, kod->pkt->data, (size_t)kod->pkt->size);
		}

		hedef = &v->paketler[v->paket_sayisi++];
		hedef->pts_ms = kod->pkt->pts;
		hedef->dts_ms = (kod->pkt->dts != AV_NOPTS_VALUE)
			? kod->pkt->dts : kod->pkt->pts;
		hedef->flags = kod->pkt->flags;
		hedef->boyut = (uint32_t)kod->pkt->size;
		hedef->veri = kopya;

		av_packet_unref(kod->pkt);
	}

	v->kare_sayisi++;
	v->son_pts_ms = pts_ms;
	return 0;
}

int echo_dal_video_mp4_yaz(echo_dal_video *v,
			   const echo_bolum *bolumler,
			   size_t bolum_sayisi)
{
	video_kodlayici *kod;
	size_t i;
	char gecici_yol[544];
	AVFormatContext *fmt_ctx = NULL;
	AVStream *stream = NULL;
	AVDictionary *opts = NULL;
	AVPacket *pkt = NULL;
	int64_t son_ms;
	int hata = -1;

	if (v == NULL || !v->hazir || v->kodlayici_ic == NULL || v->paket_sayisi == 0u) {
		return -1;
	}
	kod = (video_kodlayici *)v->kodlayici_ic;

	son_ms = v->paketler[v->paket_sayisi - 1u].pts_ms + 250;
	if (bolum_sayisi > 0u && bolumler != NULL &&
	    bolumler[bolum_sayisi - 1u].zaman_ms >= son_ms) {
		son_ms = bolumler[bolum_sayisi - 1u].zaman_ms + 250;
	}

	ffmetadata_yaz(v->metadata_yolu, bolumler, bolum_sayisi, son_ms);
	snprintf(gecici_yol, sizeof(gecici_yol), "%s.tmp", v->video_yolu);

	if (avformat_alloc_output_context2(&fmt_ctx, NULL, "mp4", gecici_yol) < 0 ||
	    fmt_ctx == NULL) {
		goto temizle;
	}
	stream = avformat_new_stream(fmt_ctx, NULL);
	if (stream == NULL) {
		goto temizle;
	}
	if (avcodec_parameters_from_context(stream->codecpar, kod->codec_ctx) < 0) {
		goto temizle;
	}
	stream->codecpar->codec_tag = 0;
	stream->time_base = (AVRational){1, 1000};

	/* Gömülü YouTube bölümleri (AVChapter) */
	if (bolum_sayisi > 0u && bolumler != NULL) {
		fmt_ctx->chapters = (AVChapter **)av_calloc(bolum_sayisi, sizeof(AVChapter *));
		if (fmt_ctx->chapters != NULL) {
			for (i = 0; i < bolum_sayisi; i++) {
				AVChapter *ch = (AVChapter *)av_mallocz(sizeof(AVChapter));
				int64_t bit = (i + 1u < bolum_sayisi)
					? bolumler[i + 1u].zaman_ms : son_ms;
				char tam_baslik[384];
				if (ch == NULL) break;
				if (bit <= bolumler[i].zaman_ms) {
					bit = bolumler[i].zaman_ms + 1;
				}
				ch->id = (int64_t)(i + 1u);
				ch->time_base = (AVRational){1, 1000};
				ch->start = bolumler[i].zaman_ms;
				ch->end = bit;
				snprintf(tam_baslik, sizeof(tam_baslik),
					 "%s | Makine zamanı: %llu ns",
					 bolumler[i].baslik,
					 (unsigned long long)bolumler[i].zaman.makine_ns);
				(void)av_dict_set(&ch->metadata, "title", tam_baslik, 0);
				fmt_ctx->chapters[fmt_ctx->nb_chapters++] = ch;
			}
		}
	}

	if (!(fmt_ctx->oformat->flags & AVFMT_NOFILE)) {
		if (avio_open(&fmt_ctx->pb, gecici_yol, AVIO_FLAG_WRITE) < 0) {
			goto temizle;
		}
	}
	(void)av_dict_set(&opts, "movflags", "faststart", 0);
	if (avformat_write_header(fmt_ctx, &opts) < 0) {
		av_dict_free(&opts);
		goto temizle;
	}
	av_dict_free(&opts);

	pkt = av_packet_alloc();
	if (pkt == NULL) {
		goto temizle;
	}

	for (i = 0; i < v->paket_sayisi; i++) {
		const echo_h264_paket *p = &v->paketler[i];
		int64_t dur = (i + 1u < v->paket_sayisi)
			? (v->paketler[i + 1u].pts_ms - p->pts_ms)
			: 250;
		if (dur <= 0) dur = 1;

		if (av_new_packet(pkt, (int)p->boyut) < 0) {
			goto temizle;
		}
		if (p->boyut > 0u && p->veri != NULL) {
			memcpy(pkt->data, p->veri, (size_t)p->boyut);
		}
		pkt->pts = p->pts_ms;
		pkt->dts = p->dts_ms;
		pkt->duration = dur;
		pkt->flags = p->flags;
		pkt->stream_index = stream->index;

		av_packet_rescale_ts(pkt, (AVRational){1, 1000}, stream->time_base);
		if (av_interleaved_write_frame(fmt_ctx, pkt) < 0) {
			av_packet_unref(pkt);
			goto temizle;
		}
		av_packet_unref(pkt);
	}

	if (av_write_trailer(fmt_ctx) < 0) {
		goto temizle;
	}
	if (!(fmt_ctx->oformat->flags & AVFMT_NOFILE) && fmt_ctx->pb != NULL) {
		(void)avio_closep(&fmt_ctx->pb);
	}
	avformat_free_context(fmt_ctx);
	fmt_ctx = NULL;

	if (rename(gecici_yol, v->video_yolu) != 0) {
		goto temizle;
	}

	v->son_mux_kare = v->kare_sayisi;
	v->son_mux_bolum = bolum_sayisi;
	hata = 0;

temizle:
	if (pkt != NULL) av_packet_free(&pkt);
	if (fmt_ctx != NULL) {
		if (!(fmt_ctx->oformat->flags & AVFMT_NOFILE) && fmt_ctx->pb != NULL) {
			(void)avio_closep(&fmt_ctx->pb);
		}
		avformat_free_context(fmt_ctx);
	}
	return hata;
}

void echo_dal_video_yoket(echo_dal_video *v)
{
	video_kodlayici *kod;
	size_t i;

	if (v == NULL) {
		return;
	}
	for (i = 0; i < v->paket_sayisi; i++) {
		free(v->paketler[i].veri);
	}
	free(v->paketler);
	v->paketler = NULL;
	v->paket_sayisi = 0u;
	v->paket_kapasitesi = 0u;

	free(v->ek_veri);
	v->ek_veri = NULL;
	v->ek_veri_boyutu = 0u;

	free(v->son_kare_rgb);
	v->son_kare_rgb = NULL;
	v->son_kare_boyutu = 0u;
	v->son_kare_var = 0;

	kod = (video_kodlayici *)v->kodlayici_ic;
	if (kod != NULL) {
		if (kod->sws_ctx != NULL) sws_freeContext(kod->sws_ctx);
		if (kod->yuv_frame != NULL) av_frame_free(&kod->yuv_frame);
		if (kod->pkt != NULL) av_packet_free(&kod->pkt);
		if (kod->codec_ctx != NULL) avcodec_free_context(&kod->codec_ctx);
		free(kod);
		v->kodlayici_ic = NULL;
	}
	v->hazir = 0;
}

/* ------------------------------------------- 0-gecikmeli native çözücü */

static void cozucu_ic_kapat(video_cozucu_ic *dic)
{
	if (dic == NULL) {
		return;
	}
	if (dic->sws_ctx != NULL) sws_freeContext(dic->sws_ctx);
	if (dic->yuv_frame != NULL) av_frame_free(&dic->yuv_frame);
	if (dic->gecici_frame != NULL) av_frame_free(&dic->gecici_frame);
	if (dic->pkt != NULL) av_packet_free(&dic->pkt);
	if (dic->codec_ctx != NULL) avcodec_free_context(&dic->codec_ctx);
	free(dic);
}

void echo_video_cozucu_baslat(echo_video_cozucu *c)
{
	if (c == NULL) {
		return;
	}
	memset(c, 0, sizeof(*c));
}

void echo_video_cozucu_yoket(echo_video_cozucu *c)
{
	if (c == NULL) {
		return;
	}
	cozucu_ic_kapat((video_cozucu_ic *)c->ic);
	free(c->argb_tampon);
	memset(c, 0, sizeof(*c));
}

static int cozucu_dal_ac(echo_video_cozucu *c,
			 const echo_dal_video *v,
			 int32_t hedef_w,
			 int32_t hedef_h)
{
	video_cozucu_ic *dic = (video_cozucu_ic *)c->ic;
	int32_t cw = (v->genislik & 1) ? (v->genislik + 1) : v->genislik;
	int32_t ch = (v->yukseklik & 1) ? (v->yukseklik + 1) : v->yukseklik;

	if (dic != NULL && c->acik_dal_no == v->dal_no &&
	    dic->kaynak_w == cw && dic->kaynak_h == ch) {
		if (dic->hedef_w != hedef_w || dic->hedef_h != hedef_h) {
			if (dic->sws_ctx != NULL) {
				sws_freeContext(dic->sws_ctx);
			}
			dic->sws_ctx = sws_getContext(cw, ch, AV_PIX_FMT_YUV420P,
						      hedef_w, hedef_h, AV_PIX_FMT_BGRA,
						      SWS_BILINEAR, NULL, NULL, NULL);
			if (dic->sws_ctx == NULL) {
				return -1;
			}
			dic->hedef_w = hedef_w;
			dic->hedef_h = hedef_h;
			c->son_kare_hazir = 0;
		}
		return 0;
	}

	cozucu_ic_kapat(dic);
	c->ic = NULL;
	c->acik_dal_no = 0ULL;
	c->son_kare_hazir = 0;

	{
		const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
		if (codec == NULL) {
			return -1;
		}
		dic = (video_cozucu_ic *)calloc(1u, sizeof(video_cozucu_ic));
		if (dic == NULL) {
			return -1;
		}
		dic->codec_ctx = avcodec_alloc_context3(codec);
		if (dic->codec_ctx == NULL) {
			cozucu_ic_kapat(dic);
			return -1;
		}
		dic->codec_ctx->width = cw;
		dic->codec_ctx->height = ch;
		dic->codec_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
		dic->codec_ctx->thread_count = 1;
		if (v->ek_veri != NULL && v->ek_veri_boyutu > 0u) {
			dic->codec_ctx->extradata = (uint8_t *)av_mallocz(
				v->ek_veri_boyutu + (size_t)AV_INPUT_BUFFER_PADDING_SIZE);
			if (dic->codec_ctx->extradata == NULL) {
				cozucu_ic_kapat(dic);
				return -1;
			}
			memcpy(dic->codec_ctx->extradata, v->ek_veri, v->ek_veri_boyutu);
			dic->codec_ctx->extradata_size = (int)v->ek_veri_boyutu;
		}
		if (avcodec_open2(dic->codec_ctx, codec, NULL) < 0) {
			cozucu_ic_kapat(dic);
			return -1;
		}
		dic->yuv_frame = av_frame_alloc();
		dic->gecici_frame = av_frame_alloc();
		dic->pkt = av_packet_alloc();
		dic->sws_ctx = sws_getContext(cw, ch, AV_PIX_FMT_YUV420P,
					      hedef_w, hedef_h, AV_PIX_FMT_BGRA,
					      SWS_BILINEAR, NULL, NULL, NULL);
		if (dic->yuv_frame == NULL || dic->gecici_frame == NULL ||
		    dic->pkt == NULL || dic->sws_ctx == NULL) {
			cozucu_ic_kapat(dic);
			return -1;
		}
		dic->kaynak_w = cw;
		dic->kaynak_h = ch;
		dic->hedef_w = hedef_w;
		dic->hedef_h = hedef_h;
		c->ic = dic;
		c->acik_dal_no = v->dal_no;
		c->son_kare_hazir = 0;
	}
	return 0;
}

static size_t paket_indisi_bul(const echo_dal_video *v, int64_t hedef_ms)
{
	size_t lo = 0u;
	size_t hi;

	if (v->paket_sayisi <= 1u || hedef_ms <= v->paketler[0].pts_ms) {
		return 0u;
	}
	hi = v->paket_sayisi - 1u;
	if (hedef_ms >= v->paketler[hi].pts_ms) {
		return hi;
	}
	while (lo < hi) {
		size_t mid = lo + (hi - lo + 1u) / 2u;
		if (v->paketler[mid].pts_ms <= hedef_ms) {
			lo = mid;
		} else {
			hi = mid - 1u;
		}
	}
	return lo;
}

int echo_video_cozucu_kare_getir(echo_video_cozucu *c,
				 const echo_dal_video *v,
				 int64_t hedef_ms,
				 int32_t hedef_genislik,
				 int32_t hedef_yukseklik)
{
	video_cozucu_ic *dic;
	size_t hedef_idx;
	size_t bas_idx;
	size_t i;
	size_t gerek_boyut;
	int kare_alindi = 0;

	if (c == NULL || v == NULL || !v->hazir || v->paket_sayisi == 0u ||
	    hedef_genislik <= 0 || hedef_yukseklik <= 0) {
		return -1;
	}

	gerek_boyut = (size_t)hedef_genislik * (size_t)hedef_yukseklik * 4u;
	if (c->argb_boyutu != gerek_boyut || c->argb_tampon == NULL) {
		uint8_t *yeni = (uint8_t *)realloc(c->argb_tampon, gerek_boyut);
		if (yeni == NULL) {
			return -1;
		}
		c->argb_tampon = yeni;
		c->argb_boyutu = gerek_boyut;
		c->cikti_genislik = hedef_genislik;
		c->cikti_yukseklik = hedef_yukseklik;
		c->son_kare_hazir = 0;
	}

	if (cozucu_dal_ac(c, v, hedef_genislik, hedef_yukseklik) != 0) {
		return -1;
	}
	dic = (video_cozucu_ic *)c->ic;

	hedef_idx = paket_indisi_bul(v, hedef_ms);
	if (c->son_kare_hazir && c->son_paket_indisi == hedef_idx) {
		return 0;
	}

	if (c->son_kare_hazir && hedef_idx == c->son_paket_indisi + 1u) {
		bas_idx = hedef_idx;
	} else {
		bas_idx = hedef_idx;
		while (bas_idx > 0u && !(v->paketler[bas_idx].flags & AV_PKT_FLAG_KEY)) {
			bas_idx--;
		}
		avcodec_flush_buffers(dic->codec_ctx);
	}

	for (i = bas_idx; i <= hedef_idx; i++) {
		const echo_h264_paket *p = &v->paketler[i];
		int ret;

		if (av_new_packet(dic->pkt, (int)p->boyut) < 0) {
			return -1;
		}
		if (p->boyut > 0u && p->veri != NULL) {
			memcpy(dic->pkt->data, p->veri, (size_t)p->boyut);
		}
		dic->pkt->pts = p->pts_ms;
		dic->pkt->dts = p->dts_ms;
		dic->pkt->flags = p->flags;

		ret = avcodec_send_packet(dic->codec_ctx, dic->pkt);
		av_packet_unref(dic->pkt);
		if (ret < 0 && ret != AVERROR(EAGAIN)) {
			return -1;
		}
		while (1) {
			int r = avcodec_receive_frame(dic->codec_ctx, dic->gecici_frame);
			if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) {
				break;
			}
			if (r < 0) {
				return -1;
			}
			av_frame_unref(dic->yuv_frame);
			av_frame_move_ref(dic->yuv_frame, dic->gecici_frame);
			kare_alindi = 1;
		}
	}

	if (!kare_alindi) {
		return -1;
	}

	{
		uint8_t *dst_slices[1];
		int dst_strides[1];
		dst_slices[0] = c->argb_tampon;
		dst_strides[0] = hedef_genislik * 4;
		sws_scale(dic->sws_ctx,
			  (const uint8_t *const *)dic->yuv_frame->data,
			  dic->yuv_frame->linesize,
			  0,
			  dic->kaynak_h,
			  dst_slices,
			  dst_strides);
	}

	c->son_paket_indisi = hedef_idx;
	c->son_kare_hazir = 1;
	return 0;
}

/* ------------------------------------------- native pencere MP4 kaydedici */

int echo_pencere_kaydedici_baslat(echo_pencere_kaydedici *k,
				  const char *dosya_yolu,
				  int32_t genislik,
				  int32_t yukseklik,
				  int32_t fps)
{
	pencere_kayit_ic *pk;
	const AVCodec *codec;
	AVDictionary *opts = NULL;
	int32_t cw;
	int32_t ch;

	if (k == NULL || dosya_yolu == NULL || dosya_yolu[0] == '\0' ||
	    genislik <= 0 || yukseklik <= 0) {
		return -1;
	}
	memset(k, 0, sizeof(*k));
	cw = (genislik & 1) ? (genislik - 1) : genislik;
	ch = (yukseklik & 1) ? (yukseklik - 1) : yukseklik;
	if (cw <= 0 || ch <= 0) {
		return -1;
	}
	if (fps <= 0) fps = 30;

	av_log_set_level(AV_LOG_ERROR);
	pk = (pencere_kayit_ic *)calloc(1u, sizeof(pencere_kayit_ic));
	if (pk == NULL) {
		return -1;
	}
	pk->kod_w = cw;
	pk->kod_h = ch;
	pk->son_pts_ms = -1;

	if (avformat_alloc_output_context2(&pk->fmt_ctx, NULL, "mp4", dosya_yolu) < 0 ||
	    pk->fmt_ctx == NULL) {
		free(pk);
		return -1;
	}
	codec = avcodec_find_encoder_by_name("libx264");
	if (codec == NULL) codec = avcodec_find_encoder(AV_CODEC_ID_H264);
	if (codec == NULL) {
		avformat_free_context(pk->fmt_ctx);
		free(pk);
		return -1;
	}
	pk->stream = avformat_new_stream(pk->fmt_ctx, NULL);
	pk->codec_ctx = avcodec_alloc_context3(codec);
	if (pk->stream == NULL || pk->codec_ctx == NULL) {
		if (pk->codec_ctx != NULL) avcodec_free_context(&pk->codec_ctx);
		avformat_free_context(pk->fmt_ctx);
		free(pk);
		return -1;
	}
	pk->codec_ctx->width = cw;
	pk->codec_ctx->height = ch;
	pk->codec_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
	pk->codec_ctx->time_base = (AVRational){1, 1000};
	pk->codec_ctx->framerate = (AVRational){fps, 1};
	pk->codec_ctx->gop_size = fps;
	pk->codec_ctx->max_b_frames = 0;
	if (pk->fmt_ctx->oformat->flags & AVFMT_GLOBALHEADER) {
		pk->codec_ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
	}
	(void)av_opt_set(pk->codec_ctx->priv_data, "preset", "veryfast", 0);
	(void)av_opt_set(pk->codec_ctx->priv_data, "tune", "zerolatency", 0);
	(void)av_opt_set(pk->codec_ctx->priv_data, "profile", "baseline", 0);
	(void)av_opt_set(pk->codec_ctx->priv_data, "crf", "20", 0);

	if (avcodec_open2(pk->codec_ctx, codec, NULL) < 0 ||
	    avcodec_parameters_from_context(pk->stream->codecpar, pk->codec_ctx) < 0) {
		avcodec_free_context(&pk->codec_ctx);
		avformat_free_context(pk->fmt_ctx);
		free(pk);
		return -1;
	}
	pk->stream->time_base = (AVRational){1, 1000};

	if (!(pk->fmt_ctx->oformat->flags & AVFMT_NOFILE)) {
		if (avio_open(&pk->fmt_ctx->pb, dosya_yolu, AVIO_FLAG_WRITE) < 0) {
			avcodec_free_context(&pk->codec_ctx);
			avformat_free_context(pk->fmt_ctx);
			free(pk);
			return -1;
		}
	}
	(void)av_dict_set(&opts, "movflags", "faststart", 0);
	if (avformat_write_header(pk->fmt_ctx, &opts) < 0) {
		av_dict_free(&opts);
		if (pk->fmt_ctx->pb != NULL) (void)avio_closep(&pk->fmt_ctx->pb);
		avcodec_free_context(&pk->codec_ctx);
		avformat_free_context(pk->fmt_ctx);
		free(pk);
		return -1;
	}
	av_dict_free(&opts);

	pk->yuv_frame = av_frame_alloc();
	pk->pkt = av_packet_alloc();
	if (pk->yuv_frame == NULL || pk->pkt == NULL) {
		k->ic = pk;
		k->hazir = 1;
		echo_pencere_kaydedici_kapat(k);
		return -1;
	}
	pk->yuv_frame->format = AV_PIX_FMT_YUV420P;
	pk->yuv_frame->width = cw;
	pk->yuv_frame->height = ch;
	if (av_frame_get_buffer(pk->yuv_frame, 32) < 0) {
		k->ic = pk;
		k->hazir = 1;
		echo_pencere_kaydedici_kapat(k);
		return -1;
	}
	pk->sws_ctx = sws_getContext(cw, ch, AV_PIX_FMT_BGRA,
				     cw, ch, AV_PIX_FMT_YUV420P,
				     SWS_POINT, NULL, NULL, NULL);
	if (pk->sws_ctx == NULL) {
		k->ic = pk;
		k->hazir = 1;
		echo_pencere_kaydedici_kapat(k);
		return -1;
	}

	k->ic = pk;
	k->genislik = cw;
	k->yukseklik = ch;
	k->hazir = 1;
	return 0;
}

static void pencere_paketleri_bosalt(pencere_kayit_ic *pk)
{
	while (1) {
		int r = avcodec_receive_packet(pk->codec_ctx, pk->pkt);
		if (r == AVERROR(EAGAIN) || r == AVERROR_EOF || r < 0) {
			break;
		}
		pk->pkt->stream_index = pk->stream->index;
		av_packet_rescale_ts(pk->pkt, pk->codec_ctx->time_base, pk->stream->time_base);
		(void)av_interleaved_write_frame(pk->fmt_ctx, pk->pkt);
		av_packet_unref(pk->pkt);
	}
}

int echo_pencere_kaydedici_kare_yaz(echo_pencere_kaydedici *k,
				    const uint8_t *argb_piksel,
				    int stride,
				    int64_t pts_ms)
{
	pencere_kayit_ic *pk;
	const uint8_t *src_slices[1];
	int src_strides[1];

	if (k == NULL || !k->hazir || k->ic == NULL || argb_piksel == NULL) {
		return -1;
	}
	pk = (pencere_kayit_ic *)k->ic;
	if (av_frame_make_writable(pk->yuv_frame) < 0) {
		return -1;
	}
	src_slices[0] = argb_piksel;
	src_strides[0] = stride;
	sws_scale(pk->sws_ctx, src_slices, src_strides, 0, pk->kod_h,
		  pk->yuv_frame->data, pk->yuv_frame->linesize);

	if (pk->son_pts_ms >= 0 && pts_ms <= pk->son_pts_ms) {
		pts_ms = pk->son_pts_ms + 1;
	}
	pk->yuv_frame->pts = pts_ms;
	pk->son_pts_ms = pts_ms;

	if (avcodec_send_frame(pk->codec_ctx, pk->yuv_frame) < 0) {
		return -1;
	}
	pencere_paketleri_bosalt(pk);
	k->kare_sayisi++;
	return 0;
}

void echo_pencere_kaydedici_kapat(echo_pencere_kaydedici *k)
{
	pencere_kayit_ic *pk;

	if (k == NULL || k->ic == NULL) {
		return;
	}
	pk = (pencere_kayit_ic *)k->ic;
	if (pk->codec_ctx != NULL && pk->fmt_ctx != NULL && pk->pkt != NULL) {
		(void)avcodec_send_frame(pk->codec_ctx, NULL);
		pencere_paketleri_bosalt(pk);
		(void)av_write_trailer(pk->fmt_ctx);
	}
	if (pk->sws_ctx != NULL) sws_freeContext(pk->sws_ctx);
	if (pk->yuv_frame != NULL) av_frame_free(&pk->yuv_frame);
	if (pk->pkt != NULL) av_packet_free(&pk->pkt);
	if (pk->codec_ctx != NULL) avcodec_free_context(&pk->codec_ctx);
	if (pk->fmt_ctx != NULL) {
		if (!(pk->fmt_ctx->oformat->flags & AVFMT_NOFILE) && pk->fmt_ctx->pb != NULL) {
			(void)avio_closep(&pk->fmt_ctx->pb);
		}
		avformat_free_context(pk->fmt_ctx);
	}
	free(pk);
	memset(k, 0, sizeof(*k));
}
