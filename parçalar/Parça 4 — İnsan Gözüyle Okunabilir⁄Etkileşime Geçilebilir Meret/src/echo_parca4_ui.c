/*
 * echo_parca4_ui.c — echo Birleşik Motoru Saf Native C (SDL2 + Cairo + PangoCairo)
 * İnsan Gözüyle Okunabilir / Etkileşime Geçilebilir Arayüzü.
 *
 * Masaüstü Bütünlüğü Garantisi:
 *   - `SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR="0"` + `SDL_RENDERER_SOFTWARE`
 *     kullanarak KWin/X11 kompozitörüne ve görev çubuğuna ASLA müdahale etmez.
 *   - Kendi pencere dikdörtgenini (`pencere_x/y/w/h`) her karede motora bildirir;
 *     böylece `goz` ayna döngüsü ve `el` kendi penceresine tıklama önlenir.
 *
 * İnsanın Tek Bakışta Anlayacağı Yapı (Hallmark + Apple Design + Ponytail):
 *   - Üst şerit : Canlı 6 aşamalı sinir akışı (`Göz → Sinaps → P1 → P2 → P3 → El`)
 *   - Sol alan  : Akıcı dal videosu + Parça 1 değişim kutuları + Parça 3 hedefi
 *                 + YouTube bölüm çubuğu (1:1 sürükleme) + `Buradan dallan`
 *   - Sağ şerit : Parça 2 `AKLINA GELEN ESKİ AN` (hatırlanan kare + sonrası karesi)
 *                 + Parça 3 `NEDEN BU KARAR?` düz Türkçe açıklaması + `Bölümler`
 *   - Alt şerit : Her zaman görünür `Dal ağacı` + N-yönlü `Seçili dalları karıştır`
 */
/* Hallmark · pre-emit critique: P5 H5 E5 S5 R5 V5 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca4.h"

#include <SDL2/SDL.h>
#include <cairo/cairo.h>
#include <pango/pangocairo.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------- kilitli sıcak-obsidyen renk belirteçleri */

typedef struct ui_renk {
	double r, g, b, a;
} ui_renk;

static const ui_renk R_KAGIT      = { 0.078, 0.075, 0.071, 1.0 }; /* #141312 */
static const ui_renk R_KAGIT2     = { 0.106, 0.098, 0.090, 1.0 }; /* #1B1917 */
static const ui_renk R_KAGIT3     = { 0.141, 0.129, 0.118, 1.0 }; /* #24211E */
static const ui_renk R_BASILI     = { 0.184, 0.165, 0.149, 1.0 }; /* #2F2A26 */
static const ui_renk R_CIZGI      = { 0.192, 0.176, 0.161, 1.0 }; /* #312D29 */
static const ui_renk R_CIZGI_ACIK = { 0.286, 0.259, 0.235, 1.0 }; /* #49423C */
static const ui_renk R_MUREKKEP   = { 0.949, 0.929, 0.906, 1.0 }; /* #F2EDE7 */
static const ui_renk R_IKINCIL    = { 0.663, 0.627, 0.588, 1.0 }; /* #A9A096 */
static const ui_renk R_SOLUK      = { 0.478, 0.447, 0.412, 1.0 }; /* #7A7269 */
static const ui_renk R_VURGU      = { 0.910, 0.416, 0.173, 1.0 }; /* #E86A2C */

static const ui_renk R_HATIRLANAN = { 0.310, 0.659, 0.490, 1.0 }; /* #4FA87D */
static const ui_renk R_KESIF      = { 0.353, 0.561, 0.722, 1.0 }; /* #5A8FB8 */
static const ui_renk R_KOPUS      = { 0.910, 0.416, 0.173, 1.0 }; /* #E86A2C */
static const ui_renk R_ENKAZ      = { 0.651, 0.494, 0.722, 1.0 }; /* #A67EB8 */
static const ui_renk R_YENI_DAL   = { 0.408, 0.592, 0.722, 1.0 }; /* #6897B8 */
static const ui_renk R_KARISIM    = { 0.831, 0.659, 0.310, 1.0 }; /* #D4A84F */
static const ui_renk R_NOTR_BOLUM = { 0.557, 0.525, 0.494, 1.0 }; /* #8E867E */

static ui_renk bolum_rengi(echo_bolum_turu tur, int karar_var, echo_karar_durumu kd)
{
	if (karar_var) {
		switch (kd) {
		case ECHO_KARAR_HATIRLANAN_YOL:       return R_HATIRLANAN;
		case ECHO_KARAR_KESIF:                return R_KESIF;
		case ECHO_KARAR_KOPUS:                return R_KOPUS;
		case ECHO_KARAR_ENKAZDAN_DENEME:      return R_ENKAZ;
		case ECHO_KARAR_YENI_DAL:             return R_YENI_DAL;
		case ECHO_KARAR_COKLU_DAL_KARISTIRMA: return R_KARISIM;
		default: break;
		}
	}
	switch (tur) {
	case ECHO_BOLUM_HATIRLANAN_YOL:       return R_HATIRLANAN;
	case ECHO_BOLUM_KESIF:                return R_KESIF;
	case ECHO_BOLUM_KOPUS:                return R_KOPUS;
	case ECHO_BOLUM_ENKAZDAN_DENEME:      return R_ENKAZ;
	case ECHO_BOLUM_YENI_DAL:             return R_YENI_DAL;
	case ECHO_BOLUM_COKLU_DAL_KARISTIRMA: return R_KARISIM;
	default:                              return R_NOTR_BOLUM;
	}
}

/* ------------------------------------------- geometri ve yay yardımcıları */

typedef struct ui_kutu {
	double x, y, w, h;
} ui_kutu;

static int icinde_mi(ui_kutu k, double px, double py)
{
	return (px >= k.x && px <= k.x + k.w && py >= k.y && py <= k.y + k.h);
}

typedef enum ui_hedef_turu {
	HEDEF_YOK = 0,
	HEDEF_OYNAT_DURAKLAT = 1,
	HEDEF_CANLI = 2,
	HEDEF_EL_ANAHTARI = 3,
	HEDEF_KATMAN_ANAHTARI = 4,
	HEDEF_DALLAN = 5,
	HEDEF_KARISTIR = 6,
	HEDEF_AYRINTI = 7,
	HEDEF_ZAMAN_CUBUGU = 8,
	HEDEF_BOLUM_SATIRI = 9,
	HEDEF_DAL_KARTI = 10,
	HEDEF_DAL_ONAY = 11
} ui_hedef_turu;

typedef struct ui_yay {
	double deger;
	double hiz;
	double hedef;
	double tepki_sn;
} ui_yay;

static void yay_guncelle(ui_yay *y, double dt_sn)
{
	double omega;
	double x;
	double v;
	double exp_t;

	if (dt_sn <= 0.0) return;
	if (dt_sn > 0.05) dt_sn = 0.05;
	omega = 6.283185307179586 / ((y->tepki_sn > 0.02) ? y->tepki_sn : 0.2);
	x = y->deger - y->hedef;
	v = y->hiz;
	exp_t = exp(-omega * dt_sn);
	y->deger = y->hedef + (x + (v + omega * x) * dt_sn) * exp_t;
	y->hiz = (v - (v + omega * x) * omega * dt_sn) * exp_t;
	if (fabs(y->deger - y->hedef) < 0.0005 && fabs(y->hiz) < 0.001) {
		y->deger = y->hedef;
		y->hiz = 0.0;
	}
}

/* ------------------------------------------- arayüz anlık kopyası */

typedef struct ui_bolum_kopya {
	uint64_t bolum_no;
	int64_t zaman_ms;
	echo_bolum_turu tur;
	int karar_var;
	echo_karar_durumu karar_durumu;
	char durum_adi[64];
	char hareket_metin[96];
	char neden_metni[256];
	char insan_zamani[64];
	uint64_t makine_ns;
	size_t halka_siniri;
	uint64_t kaynak_zincir_no;
	uint64_t kaynak_halka_no;
} ui_bolum_kopya;

typedef struct ui_aday_kopya {
	char hareket[96];
	char koken[32];
	double olasilik;
} ui_aday_kopya;

typedef struct ui_dal_kopya {
	uint64_t dal_no;
	size_t dal_indisi;
	char ad[128];
	int aktif_kayit;
	int sistem_acti;
	int karistirma_dali;
	size_t zincir_sayisi;
	size_t halka_sayisi;
	size_t bolum_sayisi;
	uint64_t kare_sayisi;
	int64_t sure_ms;
	uint64_t kaynak_dallar[16];
	size_t kaynak_dal_sayisi;
	size_t toplam_kaynak_dal;
	uint64_t kaynak_bolum_no;
} ui_dal_kopya;

typedef struct ui_gorunum_durumu {
	uint64_t simdi_tekduze_ns;
	uint64_t aktif_motor_dal_no;
	int el_bagli;
	int sinaps_bagli;
	int salt_gozlem;
	int el_etkin;

	/* Canlı 6 aşamalı sinir hattı sayaçları ve nabız zamanları */
	uint64_t goz_kare;
	uint64_t goz_son_ns;
	uint64_t sinaps_sinyal;
	uint64_t sinaps_son_ns;
	char sinaps_son_metin[96];
	uint64_t p1_paket;
	uint64_t p1_son_ns;
	size_t p1_bolge_sayisi;
	echo_degisim_kutusu p1_bolgeler[ECHO_P4_MAX_BOLGE];
	uint64_t p2_halka;
	uint64_t p2_son_ns;
	echo_uyanan_ani_goruntusu p2_uyanan_ani;
	uint64_t p3_karar;
	uint64_t p3_son_ns;
	uint64_t el_komut;
	uint64_t el_son_ns;

	/* Parça 3 hedef işareti (mutlak koordinat ise) */
	int hedef_nokta_var;
	int32_t hedef_x;
	int32_t hedef_y;

	ui_dal_kopya *dallar;
	size_t dal_sayisi;
	size_t dal_kapasitesi;

	uint64_t izlenen_dal_no;
	size_t izlenen_dal_indisi;
	int izlenen_aktif_kayit;
	int64_t izlenen_sure_ms;
	uint64_t izlenen_kare_sayisi;
	char izlenen_ad[128];
	size_t izlenen_zincir;
	size_t izlenen_halka;

	int canli_karar_var;
	echo_karar_durumu canli_durum;
	char canli_durum_adi[64];
	char canli_hareket[96];
	char canli_neden[256];
	char canli_insan_zamani[64];
	uint64_t canli_makine_ns;

	ui_bolum_kopya *bolumler;
	size_t bolum_sayisi;
	size_t bolum_kapasitesi;

	ui_aday_kopya adaylar[5];
	size_t aday_sayisi;
} ui_gorunum_durumu;

typedef struct ui_durum {
	int32_t win_w;
	int32_t win_h;
	int32_t ekran_g;
	int32_t ekran_y;

	uint64_t izlenen_dal_no;
	double oynatma_ms;
	int oynatiyor;
	int canli_takip;
	int ayrinti_acik;
	int katman_acik;
	size_t etkin_bolum_indisi;
	uint64_t son_gorulen_aktif_dal_no;

	uint64_t *secili_dallar;
	size_t secili_sayisi;
	size_t secili_kapasitesi;

	double agac_kaydir_x;
	double bolum_kaydir_y;

	double fare_x;
	double fare_y;
	int zaman_surukleniyor;
	ui_hedef_turu basili_tur;
	int basili_indis;
	ui_hedef_turu ustunde_tur;
	int ustunde_indis;

	ui_yay cubuk_kalinlik_yay;
	ui_yay imlec_x_yay;
	int imlec_yay_basladi;

	char bildirim[192];
	double bildirim_kalan_sn;

	ui_kutu k_video;
	ui_kutu k_cubuk;
	ui_kutu k_oynat;
	ui_kutu k_canli;
	ui_kutu k_el;
	ui_kutu k_katman;
	ui_kutu k_dallan;
	ui_kutu k_karistir;
	ui_kutu k_ayrinti;
	ui_kutu k_bolum_alani;
	ui_kutu k_agac_alani;

	ui_kutu *k_bolum_satirlari;
	size_t k_bolum_kap;
	ui_kutu *k_dal_kartlari;
	ui_kutu *k_dal_onaylar;
	size_t k_dal_kap;

	echo_video_cozucu cozucu;
	uint8_t *canli_argb;
	size_t canli_argb_boyut;
	int32_t canli_argb_w;
	int32_t canli_argb_h;
	uint64_t son_canli_dal_no;
	uint64_t son_canli_kare_no;
	int video_kare_var;
	const uint8_t *son_video_argb;
	int32_t son_video_w;
	int32_t son_video_h;

	ui_gorunum_durumu gorunum;

	PangoFontDescription *f_baslik;
	PangoFontDescription *f_durum;
	PangoFontDescription *f_govde;
	PangoFontDescription *f_dugme;
	PangoFontDescription *f_etiket;
	PangoFontDescription *f_kucuk;
	PangoFontDescription *f_mono;
	PangoFontDescription *f_mono_kucuk;
} ui_durum;

/* ------------------------------------------- yardımcılar */

static int dal_secili_mi(const ui_durum *u, uint64_t dal_no)
{
	size_t i;
	for (i = 0; i < u->secili_sayisi; i++) {
		if (u->secili_dallar[i] == dal_no) return 1;
	}
	return 0;
}

static void dal_secimi_degistir(ui_durum *u, uint64_t dal_no)
{
	size_t i;
	for (i = 0; i < u->secili_sayisi; i++) {
		if (u->secili_dallar[i] == dal_no) {
			memmove(&u->secili_dallar[i], &u->secili_dallar[i + 1u],
				(u->secili_sayisi - i - 1u) * sizeof(uint64_t));
			u->secili_sayisi--;
			return;
		}
	}
	if (u->secili_sayisi == u->secili_kapasitesi) {
		size_t yk = (u->secili_kapasitesi == 0u) ? 8u : u->secili_kapasitesi * 2u;
		uint64_t *yeni = (uint64_t *)realloc(u->secili_dallar, yk * sizeof(uint64_t));
		if (yeni == NULL) return;
		u->secili_dallar = yeni;
		u->secili_kapasitesi = yk;
	}
	u->secili_dallar[u->secili_sayisi++] = dal_no;
}

static void bildirim_kur(ui_durum *u, const char *mesaj)
{
	if (mesaj == NULL) return;
	snprintf(u->bildirim, sizeof(u->bildirim), "%s", mesaj);
	u->bildirim_kalan_sn = 3.0;
}

static void sure_bicimle(int64_t ms, char *cikti, size_t boyut, int onda_goster)
{
	double sn = (ms > 0) ? ((double)ms / 1000.0) : 0.0;
	int dk = (int)(sn / 60.0);
	double kalan = sn - (double)dk * 60.0;
	if (onda_goster) {
		snprintf(cikti, boyut, "%02d:%04.1f", dk, kalan);
	} else {
		snprintf(cikti, boyut, "%02d:%02d", dk, (int)kalan);
	}
}

static int rgb24_argb32_olcekle(const uint8_t *src,
				int32_t sw,
				int32_t sh,
				uint8_t **dst_p,
				size_t *dst_kap,
				int32_t dw,
				int32_t dh)
{
	size_t gerek;
	uint8_t *dst;
	int32_t y;
	int32_t x;

	if (src == NULL || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return -1;
	gerek = (size_t)dw * (size_t)dh * 4u;
	if (*dst_kap != gerek || *dst_p == NULL) {
		uint8_t *yeni = (uint8_t *)realloc(*dst_p, gerek);
		if (yeni == NULL) return -1;
		*dst_p = yeni;
		*dst_kap = gerek;
	}
	dst = *dst_p;
	for (y = 0; y < dh; y++) {
		int32_t sy = (int32_t)(((int64_t)y * sh) / dh);
		const uint8_t *srow = src + (size_t)sy * (size_t)sw * 3u;
		uint8_t *drow = dst + (size_t)y * (size_t)dw * 4u;
		for (x = 0; x < dw; x++) {
			int32_t sx = (int32_t)(((int64_t)x * sw) / dw);
			const uint8_t *sp = srow + (size_t)sx * 3u;
			uint8_t *dp = drow + (size_t)x * 4u;
			dp[0] = sp[2];
			dp[1] = sp[1];
			dp[2] = sp[0];
			dp[3] = 255u;
		}
	}
	return 0;
}

/* ------------------------------------------- motordan anlık veri + kare alma */

static void motordan_durum_ve_kare_al(echo_parca4_motor *m, ui_durum *u, double dt_sn)
{
	echo_zaman simdi = echo_zaman_simdi();
	ui_gorunum_durumu *g = &u->gorunum;
	size_t i;
	size_t izlenen_idx = 0u;
	int izlenen_bulundu = 0;
	int32_t vid_w = (int32_t)u->k_video.w;
	int32_t vid_h = (int32_t)u->k_video.h;

	if (vid_w < 64) vid_w = 64;
	if (vid_h < 40) vid_h = 40;

	pthread_mutex_lock(&m->kilit);

	g->simdi_tekduze_ns = simdi.tekduze_ns;
	g->el_bagli = m->el_bagli;
	g->sinaps_bagli = m->sinaps_bagli;
	g->salt_gozlem = m->salt_gozlem;
	g->el_etkin = atomic_load(&m->el_cikisi_etkin);

	/* 6 aşamalı canlı akış sayaçları ve görsel verileri */
	g->goz_kare = m->goz_kare_sayisi;
	g->goz_son_ns = m->goz_son_ns;
	g->sinaps_sinyal = m->sinaps_sinyal_sayisi;
	g->sinaps_son_ns = m->sinaps_son_ns;
	snprintf(g->sinaps_son_metin, sizeof(g->sinaps_son_metin), "%s", m->sinaps_son_metin);
	g->p1_paket = m->p1_paket_sayisi;
	g->p1_son_ns = m->p1_son_ns;
	g->p1_bolge_sayisi = m->p1_son_bolge_sayisi;
	if (g->p1_bolge_sayisi > 0u) {
		memcpy(g->p1_bolgeler, m->p1_son_bolgeler,
		       g->p1_bolge_sayisi * sizeof(echo_degisim_kutusu));
	}
	g->p2_halka = m->p2_halka_sayisi;
	g->p2_son_ns = m->p2_son_ns;
	g->p2_uyanan_ani = m->p2_uyanan_ani;
	g->p3_karar = m->p3_karar_sayisi;
	g->p3_son_ns = m->p3_son_ns;
	g->el_komut = m->gonderilen_el_komutu;
	g->el_son_ns = m->el_son_ns;

	g->aktif_motor_dal_no = (m->p3.aktif_dal_indisi < m->p3.dal_sayisi)
		? m->p3.dallar[m->p3.aktif_dal_indisi].dal_no : 1ULL;

	if (u->son_gorulen_aktif_dal_no != 0ULL &&
	    g->aktif_motor_dal_no != u->son_gorulen_aktif_dal_no &&
	    u->canli_takip) {
		u->izlenen_dal_no = g->aktif_motor_dal_no;
		u->etkin_bolum_indisi = 0u;
		u->imlec_yay_basladi = 0;
	}
	u->son_gorulen_aktif_dal_no = g->aktif_motor_dal_no;
	if (u->izlenen_dal_no == 0ULL) u->izlenen_dal_no = g->aktif_motor_dal_no;

	if (m->p3.dal_sayisi > g->dal_kapasitesi) {
		size_t yk = (g->dal_kapasitesi == 0u) ? 8u : g->dal_kapasitesi * 2u;
		while (yk < m->p3.dal_sayisi) yk *= 2u;
		{
			ui_dal_kopya *yeni = (ui_dal_kopya *)realloc(
				g->dallar, yk * sizeof(ui_dal_kopya));
			if (yeni != NULL) {
				g->dallar = yeni;
				g->dal_kapasitesi = yk;
			}
		}
	}

	g->dal_sayisi = (m->p3.dal_sayisi <= g->dal_kapasitesi) ? m->p3.dal_sayisi : g->dal_kapasitesi;
	for (i = 0; i < g->dal_sayisi; i++) {
		const echo_dal *d = &m->p3.dallar[i];
		const echo_dal_kaydi *dk = (i < m->dal_kayit_sayisi) ? &m->dal_kayitlari[i] : NULL;
		ui_dal_kopya *kd = &g->dallar[i];
		size_t k;

		memset(kd, 0, sizeof(*kd));
		kd->dal_no = d->dal_no;
		kd->dal_indisi = i;
		snprintf(kd->ad, sizeof(kd->ad), "%s", d->ad);
		kd->aktif_kayit = (i == m->p3.aktif_dal_indisi) ? 1 : 0;
		kd->sistem_acti = (dk != NULL) ? dk->sistem_acti : 0;
		kd->karistirma_dali = d->karistirma_dali;
		kd->zincir_sayisi = d->bellek.zincir_sayisi;
		kd->halka_sayisi = d->bellek.zaman_cizgisi_sayisi;
		kd->bolum_sayisi = (dk != NULL) ? dk->bolum_sayisi : 0u;
		kd->kare_sayisi = (dk != NULL) ? dk->video.kare_sayisi : 0ULL;
		kd->sure_ms = echo_parca4_dal_suresi_ms(dk, &simdi);
		kd->toplam_kaynak_dal = d->kaynak_dal_sayisi;
		kd->kaynak_dal_sayisi = (d->kaynak_dal_sayisi < 16u) ? d->kaynak_dal_sayisi : 16u;
		for (k = 0; k < kd->kaynak_dal_sayisi; k++) {
			size_t ki = d->kaynak_dal_indisleri[k];
			kd->kaynak_dallar[k] = (ki < m->p3.dal_sayisi) ? m->p3.dallar[ki].dal_no : 0ULL;
		}
		kd->kaynak_bolum_no = (dk != NULL) ? dk->kaynak_bolum_no : 0ULL;

		if (d->dal_no == u->izlenen_dal_no) {
			izlenen_idx = i;
			izlenen_bulundu = 1;
		}
	}

	if (!izlenen_bulundu && g->dal_sayisi > 0u) {
		izlenen_idx = m->p3.aktif_dal_indisi;
		if (izlenen_idx >= g->dal_sayisi) izlenen_idx = 0u;
		u->izlenen_dal_no = g->dallar[izlenen_idx].dal_no;
	}

	g->hedef_nokta_var = 0;
	if (izlenen_idx < m->p3.dal_sayisi && izlenen_idx < m->dal_kayit_sayisi) {
		const echo_dal *d = &m->p3.dallar[izlenen_idx];
		const echo_dal_kaydi *dk = &m->dal_kayitlari[izlenen_idx];
		size_t bi;

		g->izlenen_dal_no = d->dal_no;
		g->izlenen_dal_indisi = izlenen_idx;
		g->izlenen_aktif_kayit = (izlenen_idx == m->p3.aktif_dal_indisi && dk->aktif_kayit_acik) ? 1 : 0;
		g->izlenen_sure_ms = echo_parca4_dal_suresi_ms(dk, &simdi);
		g->izlenen_kare_sayisi = dk->video.kare_sayisi;
		snprintf(g->izlenen_ad, sizeof(g->izlenen_ad), "%s", d->ad);
		g->izlenen_zincir = d->bellek.zincir_sayisi;
		g->izlenen_halka = d->bellek.zaman_cizgisi_sayisi;

		g->canli_karar_var = dk->son_anlik_karar_var;
		g->canli_durum = dk->son_anlik_durum;
		if (dk->son_anlik_karar_var) {
			snprintf(g->canli_durum_adi, sizeof(g->canli_durum_adi), "%s",
				 echo_parca3_karar_durumu_adi(dk->son_anlik_durum));
			if (dk->son_anlik_hareket_var) {
				echo_el_olay_metin(&dk->son_anlik_hareket,
						   g->canli_hareket, sizeof(g->canli_hareket));
				if (dk->son_anlik_hareket.tur == ECHO_EL_MOVE_ABS) {
					g->hedef_nokta_var = 1;
					g->hedef_x = dk->son_anlik_hareket.a;
					g->hedef_y = dk->son_anlik_hareket.b;
				}
			} else {
				snprintf(g->canli_hareket, sizeof(g->canli_hareket), "Bekleniyor");
			}
			snprintf(g->canli_neden, sizeof(g->canli_neden), "%s", dk->son_neden_metni);
			snprintf(g->canli_insan_zamani, sizeof(g->canli_insan_zamani), "%s",
				 dk->son_anlik_zaman.insan_zamani);
			g->canli_makine_ns = dk->son_anlik_zaman.makine_ns;
		} else {
			snprintf(g->canli_durum_adi, sizeof(g->canli_durum_adi), "Dal başlangıcı");
			snprintf(g->canli_hareket, sizeof(g->canli_hareket), "İlk gözlem bekleniyor");
			snprintf(g->canli_neden, sizeof(g->canli_neden),
				 "Göz akışı geldiğinde değişen bölgeler algılanıp anı ağına işlenir.");
			snprintf(g->canli_insan_zamani, sizeof(g->canli_insan_zamani), "%s",
				 simdi.insan_zamani);
			g->canli_makine_ns = simdi.makine_ns;
		}

		if (dk->bolum_sayisi > g->bolum_kapasitesi) {
			size_t yk = (g->bolum_kapasitesi == 0u) ? 16u : g->bolum_kapasitesi * 2u;
			while (yk < dk->bolum_sayisi) yk *= 2u;
			{
				ui_bolum_kopya *yeni = (ui_bolum_kopya *)realloc(
					g->bolumler, yk * sizeof(ui_bolum_kopya));
				if (yeni != NULL) {
					g->bolumler = yeni;
					g->bolum_kapasitesi = yk;
				}
			}
		}
		g->bolum_sayisi = (dk->bolum_sayisi <= g->bolum_kapasitesi)
			? dk->bolum_sayisi : g->bolum_kapasitesi;
		for (bi = 0; bi < g->bolum_sayisi; bi++) {
			const echo_bolum *b = &dk->bolumler[bi];
			ui_bolum_kopya *kb = &g->bolumler[bi];
			kb->bolum_no = b->bolum_no;
			kb->zaman_ms = b->zaman_ms;
			kb->tur = b->tur;
			kb->karar_var = b->karar_var;
			kb->karar_durumu = b->karar_durumu;
			snprintf(kb->durum_adi, sizeof(kb->durum_adi), "%s",
				 b->karar_var ? echo_parca3_karar_durumu_adi(b->karar_durumu)
					      : echo_parca4_bolum_turu_adi(b->tur));
			if (b->hareket_var) {
				echo_el_olay_metin(&b->secilen_hareket,
						   kb->hareket_metin, sizeof(kb->hareket_metin));
			} else {
				snprintf(kb->hareket_metin, sizeof(kb->hareket_metin), "Geçiş olayı");
			}
			snprintf(kb->neden_metni, sizeof(kb->neden_metni), "%s", b->neden_metni);
			snprintf(kb->insan_zamani, sizeof(kb->insan_zamani), "%s", b->zaman.insan_zamani);
			kb->makine_ns = b->zaman.makine_ns;
			kb->halka_siniri = b->halka_siniri;
			kb->kaynak_zincir_no = b->kaynak_zincir_no;
			kb->kaynak_halka_no = b->kaynak_halka_no;
		}

		g->aday_sayisi = 0u;
		if (d->karar_sayisi > 0u) {
			const echo_karar_kaydi *sk = &d->kararlar[d->karar_sayisi - 1u];
			size_t n = (sk->aday_sayisi < 5u) ? sk->aday_sayisi : 5u;
			size_t ai;
			for (ai = 0; ai < n; ai++) {
				const echo_karar_adayi *a = &sk->adaylar[ai];
				echo_el_olay_metin(&a->hareket, g->adaylar[ai].hareket,
						   sizeof(g->adaylar[ai].hareket));
				snprintf(g->adaylar[ai].koken, sizeof(g->adaylar[ai].koken), "%s",
					 (a->koken == ECHO_ADAY_HATIRLANAN_YOL) ? "Hatırlanan"
					 : ((a->koken == ECHO_ADAY_ENKAZDAN) ? "Enkaz"
					    : ((a->koken == ECHO_ADAY_KOPUS_TURU) ? "Kopuş" : "Keşif")));
				g->adaylar[ai].olasilik = a->secim_olasiligi;
			}
			g->aday_sayisi = n;
		}

		if (u->canli_takip && g->izlenen_aktif_kayit && !u->zaman_surukleniyor) {
			u->oynatma_ms = (double)g->izlenen_sure_ms;
		} else if (u->oynatiyor && !u->zaman_surukleniyor) {
			u->oynatma_ms += dt_sn * 1000.0;
			if (u->oynatma_ms >= (double)g->izlenen_sure_ms) {
				u->oynatma_ms = (double)g->izlenen_sure_ms;
				if (g->izlenen_aktif_kayit) u->canli_takip = 1;
				else u->oynatiyor = 0;
			}
		}
		if (u->oynatma_ms < 0.0) u->oynatma_ms = 0.0;
		if (u->oynatma_ms > (double)g->izlenen_sure_ms) u->oynatma_ms = (double)g->izlenen_sure_ms;

		if (g->bolum_sayisi > 0u) {
			size_t bulunan = 0u;
			for (bi = 0; bi < g->bolum_sayisi; bi++) {
				if ((double)g->bolumler[bi].zaman_ms <= u->oynatma_ms + 30.0) bulunan = bi;
			}
			u->etkin_bolum_indisi = bulunan;
		} else {
			u->etkin_bolum_indisi = 0u;
		}

		u->video_kare_var = 0;
		if (u->canli_takip && g->izlenen_aktif_kayit && dk->video.son_kare_var) {
			int ayni = (u->canli_argb != NULL &&
				    u->canli_argb_w == vid_w &&
				    u->canli_argb_h == vid_h &&
				    u->son_canli_dal_no == dk->dal_no &&
				    u->son_canli_kare_no == dk->video.kare_sayisi);
			if (ayni ||
			    rgb24_argb32_olcekle(dk->video.son_kare_rgb,
						 dk->video.genislik, dk->video.yukseklik,
						 &u->canli_argb, &u->canli_argb_boyut,
						 vid_w, vid_h) == 0) {
				u->canli_argb_w = vid_w;
				u->canli_argb_h = vid_h;
				u->son_canli_dal_no = dk->dal_no;
				u->son_canli_kare_no = dk->video.kare_sayisi;
				u->son_video_argb = u->canli_argb;
				u->son_video_w = vid_w;
				u->son_video_h = vid_h;
				u->video_kare_var = 1;
			}
		} else if (dk->video.paket_sayisi > 0u) {
			if (echo_video_cozucu_kare_getir(&u->cozucu, &dk->video,
							 (int64_t)u->oynatma_ms,
							 vid_w, vid_h) == 0) {
				u->son_video_argb = u->cozucu.argb_tampon;
				u->son_video_w = u->cozucu.cikti_genislik;
				u->son_video_h = u->cozucu.cikti_yukseklik;
				u->video_kare_var = 1;
			}
		} else if (m->p1.ilk_sahne_alindi && m->p1.aktif_kare.piksel != NULL) {
			if (rgb24_argb32_olcekle(m->p1.aktif_kare.piksel,
						 m->p1.aktif_kare.genislik, m->p1.aktif_kare.yukseklik,
						 &u->canli_argb, &u->canli_argb_boyut,
						 vid_w, vid_h) == 0) {
				u->canli_argb_w = vid_w;
				u->canli_argb_h = vid_h;
				u->son_video_argb = u->canli_argb;
				u->son_video_w = vid_w;
				u->son_video_h = vid_h;
				u->video_kare_var = 1;
			}
		}
	}

	pthread_mutex_unlock(&m->kilit);
}

/* ------------------------------------------- Cairo / Pango yardımcıları */

static void renk_kur(cairo_t *cr, ui_renk c)
{
	cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a);
}

static void yuvarlak_kutu(cairo_t *cr, double x, double y, double w, double h, double r)
{
	if (r > w * 0.5) r = w * 0.5;
	if (r > h * 0.5) r = h * 0.5;
	if (r < 0.0) r = 0.0;
	cairo_new_sub_path(cr);
	cairo_arc(cr, x + w - r, y + r, r, -1.57079632679, 0.0);
	cairo_arc(cr, x + w - r, y + h - r, r, 0.0, 1.57079632679);
	cairo_arc(cr, x + r, y + h - r, r, 1.57079632679, 3.14159265359);
	cairo_arc(cr, x + r, y + r, r, 3.14159265359, 4.71238898038);
	cairo_close_path(cr);
}

static double metin_ciz(cairo_t *cr,
			PangoFontDescription *font,
			ui_renk renk,
			double x,
			double y,
			double max_w,
			PangoAlignment hiza,
			const char *metin)
{
	PangoLayout *ly;
	int pw = 0;
	int ph = 0;

	if (metin == NULL || metin[0] == '\0') return 0.0;
	ly = pango_cairo_create_layout(cr);
	pango_layout_set_font_description(ly, font);
	pango_layout_set_text(ly, metin, -1);
	pango_layout_set_alignment(ly, hiza);
	if (max_w > 0.0) {
		pango_layout_set_width(ly, (int)(max_w * PANGO_SCALE));
		pango_layout_set_ellipsize(ly, PANGO_ELLIPSIZE_END);
	}
	pango_layout_get_pixel_size(ly, &pw, &ph);
	renk_kur(cr, renk);
	cairo_move_to(cr, x, y);
	pango_cairo_show_layout(cr, ly);
	g_object_unref(ly);
	return (double)pw;
}

static double metin_satirli_ciz(cairo_t *cr,
				PangoFontDescription *font,
				ui_renk renk,
				double x,
				double y,
				double max_w,
				int max_satir,
				const char *metin)
{
	PangoLayout *ly;
	int pw = 0;
	int ph = 0;

	if (metin == NULL || metin[0] == '\0') return 0.0;
	ly = pango_cairo_create_layout(cr);
	pango_layout_set_font_description(ly, font);
	pango_layout_set_text(ly, metin, -1);
	pango_layout_set_wrap(ly, PANGO_WRAP_WORD_CHAR);
	pango_layout_set_width(ly, (int)(max_w * PANGO_SCALE));
	if (max_satir > 0) {
		pango_layout_set_height(ly, -max_satir);
		pango_layout_set_ellipsize(ly, PANGO_ELLIPSIZE_END);
	}
	pango_layout_get_pixel_size(ly, &pw, &ph);
	renk_kur(cr, renk);
	cairo_move_to(cr, x, y);
	pango_cairo_show_layout(cr, ly);
	g_object_unref(ly);
	return (double)ph;
}

static double metin_genisligi(cairo_t *cr, PangoFontDescription *font, const char *metin)
{
	PangoLayout *ly;
	int pw = 0;
	int ph = 0;

	if (metin == NULL || metin[0] == '\0') return 0.0;
	ly = pango_cairo_create_layout(cr);
	pango_layout_set_font_description(ly, font);
	pango_layout_set_text(ly, metin, -1);
	pango_layout_get_pixel_size(ly, &pw, &ph);
	g_object_unref(ly);
	return (double)pw;
}

static void dugme_ciz(cairo_t *cr,
		      ui_kutu k,
		      const char *etiket,
		      PangoFontDescription *font,
		      int vurgu_kenar,
		      ui_renk kenar_renk,
		      int devre_disi,
		      int ustunde,
		      int basili)
{
	ui_renk dolgu = R_KAGIT3;
	ui_renk kenar = R_CIZGI;
	ui_renk yazi = R_MUREKKEP;

	if (devre_disi) {
		dolgu = R_KAGIT2;
		yazi = R_SOLUK;
	} else if (basili || ustunde) {
		dolgu = R_BASILI;
		kenar = vurgu_kenar ? kenar_renk : R_CIZGI_ACIK;
	} else if (vurgu_kenar) {
		kenar = kenar_renk;
	}

	yuvarlak_kutu(cr, k.x + 0.5, k.y + 0.5, k.w - 1.0, k.h - 1.0, 6.0);
	renk_kur(cr, dolgu);
	cairo_fill_preserve(cr);
	renk_kur(cr, kenar);
	cairo_set_line_width(cr, vurgu_kenar && !devre_disi ? 1.3 : 1.0);
	cairo_stroke(cr);

	{
		double tw = metin_genisligi(cr, font, etiket);
		double tx = k.x + (k.w - tw) * 0.5;
		if (tx < k.x + 8.0) tx = k.x + 8.0;
		metin_ciz(cr, font, yazi, tx, k.y + (k.h - 16.0) * 0.5,
			  k.w - 16.0, PANGO_ALIGN_LEFT, etiket);
	}
}

/* ------------------------------------------- yerleşim hesabı (tek ekran, 0 scroll) */

static void yerlesim_hesapla(ui_durum *u, int32_t ekran_g, int32_t ekran_y)
{
	double W = (double)u->win_w;
	double H = (double)u->win_h;
	double ust_bar_h = 38.0;
	double alt_h = 132.0;
	double sag_w = 436.0;
	double sol_w;
	double orta_h;
	double pad = 14.0;
	double alt_kontroller_h = 84.0;
	double max_vw;
	double max_vh;
	double oran = (ekran_y > 0) ? ((double)ekran_g / (double)ekran_y) : 1.6;
	double vw;
	double vh;
	double vx;
	double vy;

	if (sag_w > W * 0.36) sag_w = floor(W * 0.34);
	if (sag_w < 360.0) sag_w = 360.0;
	sol_w = W - sag_w;
	orta_h = H - ust_bar_h - alt_h;
	if (orta_h < 300.0) orta_h = 300.0;

	max_vw = sol_w - pad * 2.0;
	max_vh = orta_h - pad - alt_kontroller_h - 6.0;
	if (max_vw < 200.0) max_vw = 200.0;
	if (max_vh < 140.0) max_vh = 140.0;

	if (max_vw / max_vh > oran) {
		vh = max_vh;
		vw = vh * oran;
	} else {
		vw = max_vw;
		vh = vw / oran;
	}
	vw = floor(vw);
	vh = floor(vh);
	vx = floor((sol_w - vw) * 0.5);
	vy = floor(ust_bar_h + pad + (max_vh - vh) * 0.5);

	u->k_video = (ui_kutu){ vx, vy, vw, vh };
	u->k_cubuk = (ui_kutu){ vx, vy + vh + 8.0, vw, 30.0 };

	{
		double ty = vy + vh + 44.0;
		u->k_oynat  = (ui_kutu){ vx, ty, 38.0, 32.0 };
		u->k_canli  = (ui_kutu){ vx + 190.0, ty, 76.0, 32.0 };
		u->k_el     = (ui_kutu){ vx + 274.0, ty, 118.0, 32.0 };
		u->k_katman = (ui_kutu){ vx + 400.0, ty, 108.0, 32.0 };
		u->k_dallan = (ui_kutu){ vx + vw - 150.0, ty, 150.0, 32.0 };
	}

	u->k_karistir = (ui_kutu){ W - 236.0, ust_bar_h + orta_h + 6.0, 220.0, 28.0 };
	u->k_agac_alani = (ui_kutu){ 16.0, ust_bar_h + orta_h + 38.0, W - 32.0, alt_h - 44.0 };
	u->k_bolum_alani = (ui_kutu){ sol_w, ust_bar_h, sag_w, orta_h };
}

/* ------------------------------------------- üst 6 aşamalı canlı akış çubuğu */

static void akis_cubugu_ciz(cairo_t *cr, const ui_durum *u)
{
	const ui_gorunum_durumu *g = &u->gorunum;
	double W = (double)u->win_w;
	double h = 38.0;
	double x;
	int i;
	struct {
		const char *ad;
		char deger[64];
		int canli;
		ui_renk renk;
	} asama[6];

	renk_kur(cr, R_KAGIT2);
	cairo_rectangle(cr, 0.0, 0.0, W, h);
	cairo_fill(cr);

	renk_kur(cr, R_CIZGI);
	cairo_set_line_width(cr, 1.0);
	cairo_move_to(cr, 0.0, h - 0.5);
	cairo_line_to(cr, W, h - 0.5);
	cairo_stroke(cr);

	metin_ciz(cr, u->f_baslik, R_MUREKKEP, 16.0, 9.0, 80.0, PANGO_ALIGN_LEFT, "echo");

	asama[0].ad = "Göz";
	snprintf(asama[0].deger, sizeof(asama[0].deger), "%llu kare", (unsigned long long)g->goz_kare);
	asama[0].canli = (g->goz_kare > 0ULL && g->simdi_tekduze_ns - g->goz_son_ns < 2500000000ULL);
	asama[0].renk = R_KESIF;

	asama[1].ad = "Sinaps";
	if (g->sinaps_sinyal > 0ULL) {
		snprintf(asama[1].deger, sizeof(asama[1].deger), "%llu sinyal",
			 (unsigned long long)g->sinaps_sinyal);
	} else {
		snprintf(asama[1].deger, sizeof(asama[1].deger), "%s",
			 g->sinaps_bagli ? "bağlı" : "bekliyor");
	}
	asama[1].canli = (g->sinaps_sinyal > 0ULL && g->simdi_tekduze_ns - g->sinaps_son_ns < 2500000000ULL);
	asama[1].renk = R_ENKAZ;

	asama[2].ad = "Parça 1";
	snprintf(asama[2].deger, sizeof(asama[2].deger), "%zu bölge", g->p1_bolge_sayisi);
	asama[2].canli = (g->p1_paket > 0ULL && g->simdi_tekduze_ns - g->p1_son_ns < 2500000000ULL);
	asama[2].renk = R_HATIRLANAN;

	asama[3].ad = "Parça 2";
	snprintf(asama[3].deger, sizeof(asama[3].deger), "%s",
		 g->p2_uyanan_ani.mevcut ? "anı uyandı" : "kayıt");
	asama[3].canli = (g->p2_uyanan_ani.mevcut || (g->p2_halka > 0ULL && g->simdi_tekduze_ns - g->p2_son_ns < 2500000000ULL));
	asama[3].renk = g->p2_uyanan_ani.mevcut ? R_HATIRLANAN : R_YENI_DAL;

	asama[4].ad = "Parça 3";
	snprintf(asama[4].deger, sizeof(asama[4].deger), "%s", g->canli_durum_adi);
	asama[4].canli = (g->p3_karar > 0ULL && g->simdi_tekduze_ns - g->p3_son_ns < 2500000000ULL);
	asama[4].renk = bolum_rengi(ECHO_BOLUM_KESIF, g->canli_karar_var, g->canli_durum);

	asama[5].ad = "El";
	if (g->salt_gozlem) {
		snprintf(asama[5].deger, sizeof(asama[5].deger), "salt gözlem");
	} else if (g->el_bagli && g->el_etkin) {
		snprintf(asama[5].deger, sizeof(asama[5].deger), "%llu komut",
			 (unsigned long long)g->el_komut);
	} else if (g->el_bagli) {
		snprintf(asama[5].deger, sizeof(asama[5].deger), "hazır");
	} else {
		snprintf(asama[5].deger, sizeof(asama[5].deger), "kapalı");
	}
	asama[5].canli = (g->el_bagli && g->el_etkin && g->el_komut > 0ULL);
	asama[5].renk = R_VURGU;

	x = 84.0;
	for (i = 0; i < 6; i++) {
		char met[128];
		double tw;
		double pw;

		snprintf(met, sizeof(met), "%s · %s", asama[i].ad, asama[i].deger);
		tw = metin_genisligi(cr, u->f_kucuk, met);
		pw = tw + 26.0;
		if (x + pw > W - 12.0) break;

		yuvarlak_kutu(cr, x, 7.0, pw, 24.0, 5.0);
		renk_kur(cr, asama[i].canli ? R_KAGIT3 : R_KAGIT);
		cairo_fill_preserve(cr);
		renk_kur(cr, asama[i].canli ? R_CIZGI_ACIK : R_CIZGI);
		cairo_set_line_width(cr, 1.0);
		cairo_stroke(cr);

		renk_kur(cr, asama[i].canli ? asama[i].renk : R_SOLUK);
		cairo_arc(cr, x + 10.0, 19.0, 3.3, 0.0, 6.28318530718);
		cairo_fill(cr);

		metin_ciz(cr, u->f_kucuk, asama[i].canli ? R_MUREKKEP : R_IKINCIL,
			  x + 19.0, 12.0, tw + 4.0, PANGO_ALIGN_LEFT, met);

		x += pw + 6.0;
		if (i < 5 && x + 16.0 < W - 12.0) {
			metin_ciz(cr, u->f_kucuk, R_SOLUK, x, 11.0, 14.0, PANGO_ALIGN_LEFT, "→");
			x += 16.0;
		}
	}
}

/* ------------------------------------------- ana sahne kompozisyonu */

static void sahne_ciz(cairo_t *cr, ui_durum *u)
{
	const ui_gorunum_durumu *g = &u->gorunum;
	double W = (double)u->win_w;
	double H = (double)u->win_h;
	double ust_bar_h = u->k_bolum_alani.y;
	double sol_w = u->k_bolum_alani.x;
	double orta_alt_y = u->k_bolum_alani.y + u->k_bolum_alani.h;
	size_t i;

	/* 1. Ana zeminler (kilitli sıcak-obsidyen) */
	renk_kur(cr, R_KAGIT);
	cairo_rectangle(cr, 0.0, 0.0, W, H);
	cairo_fill(cr);

	renk_kur(cr, R_KAGIT2);
	cairo_rectangle(cr, sol_w, ust_bar_h, W - sol_w, u->k_bolum_alani.h);
	cairo_fill(cr);

	renk_kur(cr, R_KAGIT2);
	cairo_rectangle(cr, 0.0, orta_alt_y, W, H - orta_alt_y);
	cairo_fill(cr);

	akis_cubugu_ciz(cr, u);

	/* 1px yapısal ayırıcılar */
	renk_kur(cr, R_CIZGI);
	cairo_set_line_width(cr, 1.0);
	cairo_move_to(cr, sol_w + 0.5, ust_bar_h);
	cairo_line_to(cr, sol_w + 0.5, orta_alt_y);
	cairo_move_to(cr, 0.0, orta_alt_y + 0.5);
	cairo_line_to(cr, W, orta_alt_y + 0.5);
	cairo_stroke(cr);

	/* 2. Video alanı + Parça 1 değişim kutuları + Parça 3 hedef işareti */
	{
		ui_kutu kv = u->k_video;
		if (u->video_kare_var && u->son_video_argb != NULL &&
		    u->son_video_w > 0 && u->son_video_h > 0) {
			cairo_surface_t *vs = cairo_image_surface_create_for_data(
				(unsigned char *)u->son_video_argb,
				CAIRO_FORMAT_ARGB32,
				u->son_video_w, u->son_video_h, u->son_video_w * 4);
			cairo_save(cr);
			cairo_rectangle(cr, kv.x, kv.y, kv.w, kv.h);
			cairo_clip(cr);
			cairo_translate(cr, kv.x, kv.y);
			if (u->son_video_w != (int32_t)kv.w || u->son_video_h != (int32_t)kv.h) {
				cairo_scale(cr, kv.w / (double)u->son_video_w,
					    kv.h / (double)u->son_video_h);
			}
			cairo_set_source_surface(cr, vs, 0.0, 0.0);
			cairo_paint(cr);
			cairo_restore(cr);
			cairo_surface_destroy(vs);

			/* Parça 1 değişim bölgeleri + Parça 3 hedef işareti (canlıda ve katman açıkken) */
			if (u->katman_acik && u->canli_takip && g->izlenen_aktif_kayit &&
			    u->ekran_g > 0 && u->ekran_y > 0) {
				double sx = kv.w / (double)u->ekran_g;
				double sy = kv.h / (double)u->ekran_y;
				cairo_save(cr);
				cairo_rectangle(cr, kv.x, kv.y, kv.w, kv.h);
				cairo_clip(cr);

				for (i = 0; i < g->p1_bolge_sayisi; i++) {
					double bx = kv.x + (double)g->p1_bolgeler[i].x * sx;
					double by = kv.y + (double)g->p1_bolgeler[i].y * sy;
					double bw = (double)g->p1_bolgeler[i].genislik * sx;
					double bh = (double)g->p1_bolgeler[i].yukseklik * sy;
					if (bw < 6.0) bw = 6.0;
					if (bh < 6.0) bh = 6.0;
					cairo_rectangle(cr, bx, by, bw, bh);
					cairo_set_source_rgba(cr, R_HATIRLANAN.r, R_HATIRLANAN.g, R_HATIRLANAN.b, 0.09);
					cairo_fill_preserve(cr);
					cairo_set_source_rgba(cr, R_HATIRLANAN.r, R_HATIRLANAN.g, R_HATIRLANAN.b, 0.78);
					cairo_set_line_width(cr, 1.5);
					cairo_stroke(cr);
				}

				if (g->hedef_nokta_var) {
					double hx = kv.x + (double)g->hedef_x * sx;
					double hy = kv.y + (double)g->hedef_y * sy;
					renk_kur(cr, R_VURGU);
					cairo_set_line_width(cr, 1.8);
					cairo_arc(cr, hx, hy, 11.0, 0.0, 6.28318530718);
					cairo_stroke(cr);
					cairo_move_to(cr, hx - 16.0, hy);
					cairo_line_to(cr, hx + 16.0, hy);
					cairo_move_to(cr, hx, hy - 16.0);
					cairo_line_to(cr, hx, hy + 16.0);
					cairo_stroke(cr);
				}
				cairo_restore(cr);
			}
		} else {
			renk_kur(cr, R_KAGIT2);
			cairo_rectangle(cr, kv.x, kv.y, kv.w, kv.h);
			cairo_fill(cr);
			metin_ciz(cr, u->f_govde, R_SOLUK,
				  kv.x + kv.w * 0.5 - 120.0, kv.y + kv.h * 0.5 - 10.0,
				  240.0, PANGO_ALIGN_CENTER, "Göz akışı bekleniyor…");
		}
		renk_kur(cr, R_CIZGI);
		cairo_set_line_width(cr, 1.0);
		cairo_rectangle(cr, kv.x + 0.5, kv.y + 0.5, kv.w - 1.0, kv.h - 1.0);
		cairo_stroke(cr);

		/* Minimal üst-sol durum işareti */
		{
			const char *dur_yazi = (u->canli_takip && g->izlenen_aktif_kayit)
				? "CANLI" : (u->oynatiyor ? "OYNATILIYOR" : "DURAKLATILDI");
			double pw = metin_genisligi(cr, u->f_etiket, dur_yazi) + 28.0;
			ui_kutu hap = { kv.x + 12.0, kv.y + 12.0, pw, 24.0 };
			yuvarlak_kutu(cr, hap.x, hap.y, hap.w, hap.h, 5.0);
			cairo_set_source_rgba(cr, 0.078, 0.075, 0.071, 0.84);
			cairo_fill_preserve(cr);
			renk_kur(cr, R_CIZGI);
			cairo_stroke(cr);

			renk_kur(cr, (u->canli_takip && g->izlenen_aktif_kayit) ? R_VURGU : R_SOLUK);
			cairo_arc(cr, hap.x + 11.0, hap.y + 12.0, 3.5, 0.0, 6.28318530718);
			cairo_fill(cr);
			metin_ciz(cr, u->f_etiket, R_MUREKKEP, hap.x + 20.0, hap.y + 5.0,
				  pw - 24.0, PANGO_ALIGN_LEFT, dur_yazi);
		}
	}

	/* 3. YouTube tarzı Bölüm çubuğu (sadece gerçek geçişler, 1:1 sürükleme) */
	{
		ui_kutu kc = u->k_cubuk;
		double toplam_ms = (g->izlenen_sure_ms > 1) ? (double)g->izlenen_sure_ms : 1.0;
		double kalinlik = u->cubuk_kalinlik_yay.deger;
		double track_y = kc.y + (kc.h - kalinlik) * 0.5;
		double ilerleme_x;

		if (!u->imlec_yay_basladi) {
			u->imlec_x_yay.deger = (u->oynatma_ms / toplam_ms) * kc.w;
			u->imlec_x_yay.hedef = u->imlec_x_yay.deger;
			u->imlec_yay_basladi = 1;
		}
		ilerleme_x = kc.x + u->imlec_x_yay.deger;
		if (ilerleme_x < kc.x) ilerleme_x = kc.x;
		if (ilerleme_x > kc.x + kc.w) ilerleme_x = kc.x + kc.w;

		if (g->bolum_sayisi == 0u) {
			yuvarlak_kutu(cr, kc.x, track_y, kc.w, kalinlik, kalinlik * 0.5);
			renk_kur(cr, R_KAGIT3);
			cairo_fill(cr);
		} else {
			double bosluk = (g->bolum_sayisi > 1u) ? 3.0 : 0.0;
			for (i = 0; i < g->bolum_sayisi; i++) {
				const ui_bolum_kopya *b = &g->bolumler[i];
				double bas_ms = (double)b->zaman_ms;
				double bit_ms = (i + 1u < g->bolum_sayisi)
					? (double)g->bolumler[i + 1u].zaman_ms : toplam_ms;
				double sx = kc.x + (bas_ms / toplam_ms) * kc.w;
				double ex = kc.x + (bit_ms / toplam_ms) * kc.w;
				double sw;
				ui_renk ton = bolum_rengi(b->tur, b->karar_var, b->karar_durumu);
				double dolu_w;

				if (i + 1u < g->bolum_sayisi) ex -= bosluk;
				if (ex < sx + 3.0) ex = sx + 3.0;
				if (ex > kc.x + kc.w) ex = kc.x + kc.w;
				sw = ex - sx;
				if (sw <= 0.5) continue;

				yuvarlak_kutu(cr, sx, track_y, sw, kalinlik, 3.0);
				cairo_set_source_rgba(cr, ton.r, ton.g, ton.b,
						      (i == u->etkin_bolum_indisi) ? 0.34 : 0.22);
				cairo_fill(cr);

				dolu_w = ilerleme_x - sx;
				if (dolu_w > 0.0) {
					if (dolu_w > sw) dolu_w = sw;
					yuvarlak_kutu(cr, sx, track_y, dolu_w, kalinlik, 3.0);
					renk_kur(cr, ton);
					cairo_fill(cr);
				}
			}
		}

		{
			double r_top = (u->zaman_surukleniyor || u->ustunde_tur == HEDEF_ZAMAN_CUBUGU) ? 7.5 : 5.5;
			renk_kur(cr, R_VURGU);
			cairo_arc(cr, ilerleme_x, kc.y + kc.h * 0.5, r_top, 0.0, 6.28318530718);
			cairo_fill(cr);
			renk_kur(cr, R_MUREKKEP);
			cairo_arc(cr, ilerleme_x, kc.y + kc.h * 0.5, r_top * 0.42, 0.0, 6.28318530718);
			cairo_fill(cr);
		}

		if ((u->ustunde_tur == HEDEF_ZAMAN_CUBUGU || u->zaman_surukleniyor) &&
		    g->bolum_sayisi > 0u) {
			double oran = (u->fare_x - kc.x) / kc.w;
			int64_t hedef_ms;
			size_t hb = 0u;
			char sure_s[24];
			char ipucu[192];
			double tw;
			double bx;

			if (oran < 0.0) oran = 0.0;
			if (oran > 1.0) oran = 1.0;
			hedef_ms = (int64_t)(oran * toplam_ms);
			for (i = 0; i < g->bolum_sayisi; i++) {
				if (g->bolumler[i].zaman_ms <= hedef_ms + 30) hb = i;
			}
			sure_bicimle(hedef_ms, sure_s, sizeof(sure_s), 1);
			snprintf(ipucu, sizeof(ipucu), "%s · %s — %s",
				 sure_s, g->bolumler[hb].durum_adi, g->bolumler[hb].hareket_metin);
			tw = metin_genisligi(cr, u->f_kucuk, ipucu) + 18.0;
			if (tw > kc.w) tw = kc.w;
			bx = u->fare_x - tw * 0.5;
			if (bx < kc.x) bx = kc.x;
			if (bx + tw > kc.x + kc.w) bx = kc.x + kc.w - tw;

			yuvarlak_kutu(cr, bx, kc.y - 28.0, tw, 24.0, 5.0);
			renk_kur(cr, R_KAGIT2);
			cairo_fill_preserve(cr);
			renk_kur(cr, R_CIZGI_ACIK);
			cairo_set_line_width(cr, 1.0);
			cairo_stroke(cr);
			metin_ciz(cr, u->f_kucuk, R_MUREKKEP, bx + 9.0, kc.y - 23.0,
				  tw - 18.0, PANGO_ALIGN_LEFT, ipucu);
		}
	}

	/* 4. Tek satır oynatma + El güvenlik anahtarı + Katman + Buradan dallan */
	{
		char gecen_s[24];
		char toplam_s[24];
		char sure_tam[64];

		{
			ui_kutu ko = u->k_oynat;
			int ust = (u->ustunde_tur == HEDEF_OYNAT_DURAKLAT);
			int bas = (u->basili_tur == HEDEF_OYNAT_DURAKLAT);
			yuvarlak_kutu(cr, ko.x + 0.5, ko.y + 0.5, ko.w - 1.0, ko.h - 1.0, 6.0);
			renk_kur(cr, (bas || ust) ? R_BASILI : R_KAGIT3);
			cairo_fill_preserve(cr);
			renk_kur(cr, (bas || ust) ? R_CIZGI_ACIK : R_CIZGI);
			cairo_set_line_width(cr, 1.0);
			cairo_stroke(cr);

			renk_kur(cr, R_MUREKKEP);
			if (u->oynatiyor) {
				cairo_rectangle(cr, ko.x + 13.0, ko.y + 9.0, 4.0, 14.0);
				cairo_rectangle(cr, ko.x + 21.0, ko.y + 9.0, 4.0, 14.0);
				cairo_fill(cr);
			} else {
				cairo_move_to(cr, ko.x + 14.0, ko.y + 9.0);
				cairo_line_to(cr, ko.x + 26.0, ko.y + 16.0);
				cairo_line_to(cr, ko.x + 14.0, ko.y + 23.0);
				cairo_close_path(cr);
				cairo_fill(cr);
			}
		}

		sure_bicimle((int64_t)u->oynatma_ms, gecen_s, sizeof(gecen_s), 1);
		sure_bicimle(g->izlenen_sure_ms, toplam_s, sizeof(toplam_s), 1);
		snprintf(sure_tam, sizeof(sure_tam), "%s / %s", gecen_s, toplam_s);
		metin_ciz(cr, u->f_mono, R_MUREKKEP,
			  u->k_oynat.x + u->k_oynat.w + 12.0, u->k_oynat.y + 7.0,
			  138.0, PANGO_ALIGN_LEFT, sure_tam);

		dugme_ciz(cr, u->k_canli, "● Canlı", u->f_dugme,
			  (u->canli_takip && g->izlenen_aktif_kayit), R_VURGU, 0,
			  u->ustunde_tur == HEDEF_CANLI, u->basili_tur == HEDEF_CANLI);

		if (g->el_bagli && !g->salt_gozlem) {
			dugme_ciz(cr, u->k_el,
				  g->el_etkin ? "El: Canlı" : "El: Hazır",
				  u->f_dugme, g->el_etkin, R_HATIRLANAN, 0,
				  u->ustunde_tur == HEDEF_EL_ANAHTARI,
				  u->basili_tur == HEDEF_EL_ANAHTARI);
		}

		dugme_ciz(cr, u->k_katman,
			  u->katman_acik ? "Algı: Açık" : "Algı: Gizli",
			  u->f_dugme, u->katman_acik, R_HATIRLANAN, 0,
			  u->ustunde_tur == HEDEF_KATMAN_ANAHTARI,
			  u->basili_tur == HEDEF_KATMAN_ANAHTARI);

		dugme_ciz(cr, u->k_dallan, "Buradan dallan", u->f_dugme,
			  1, R_VURGU, (g->bolum_sayisi == 0u),
			  u->ustunde_tur == HEDEF_DALLAN, u->basili_tur == HEDEF_DALLAN);
	}

	/* 5. Sağ şerit: Parça 2 Uyanan Anı + Parça 3 Neden Bu Karar + Bölümler */
	{
		double rx = sol_w + 18.0;
		double rw = W - sol_w - 36.0;
		double y = ust_bar_h + 12.0;
		char dal_baslik[160];
		char dal_alt[96];
		const char *g_durum;
		const char *g_hareket;
		const char *g_neden;
		const char *g_insan;
		uint64_t g_makine;
		size_t g_on_ek = g->izlenen_halka;
		ui_renk g_ton = R_NOTR_BOLUM;

		snprintf(dal_baslik, sizeof(dal_baslik), "Dal #%llu — %s",
			 (unsigned long long)g->izlenen_dal_no, g->izlenen_ad);
		metin_ciz(cr, u->f_baslik, R_MUREKKEP, rx, y, rw - 92.0, PANGO_ALIGN_LEFT, dal_baslik);
		snprintf(dal_alt, sizeof(dal_alt), "%zu zn · %zu hl", g->izlenen_zincir, g->izlenen_halka);
		metin_ciz(cr, u->f_mono_kucuk, R_SOLUK, rx + rw - 90.0, y + 3.0, 90.0,
			  PANGO_ALIGN_RIGHT, dal_alt);
		y += 26.0;

		renk_kur(cr, R_CIZGI);
		cairo_set_line_width(cr, 1.0);
		cairo_move_to(cr, rx, y + 0.5);
		cairo_line_to(cr, rx + rw, y + 0.5);
		cairo_stroke(cr);
		y += 10.0;

		/* --- 5a. PARÇA 2: AKLINA GELEN ESKİ AN (Görsel bellek!) --- */
		{
			const echo_uyanan_ani_goruntusu *ua = &g->p2_uyanan_ani;
			metin_ciz(cr, u->f_etiket, ua->mevcut ? R_HATIRLANAN : R_SOLUK,
				  rx, y, rw, PANGO_ALIGN_LEFT,
				  ua->mevcut ? "AKLINA GELEN ESKİ AN (PARÇA 2)" : "ESKİ ANI BELLEĞİ (PARÇA 2)");
			y += 16.0;

			if (ua->mevcut) {
				double tw = floor((rw - 10.0) * 0.5);
				double th = floor(tw * ((double)ECHO_P4_ANI_H / (double)ECHO_P4_ANI_W));
				char alt_yazi[160];

				/* Sol küçük kare: HATIRLANAN AN */
				if (ua->ani_karesi_var) {
					cairo_surface_t *s1 = cairo_image_surface_create_for_data(
						(unsigned char *)ua->ani_argb, CAIRO_FORMAT_ARGB32,
						ECHO_P4_ANI_W, ECHO_P4_ANI_H, ECHO_P4_ANI_W * 4);
					cairo_save(cr);
					yuvarlak_kutu(cr, rx, y, tw, th, 4.0);
					cairo_clip(cr);
					cairo_translate(cr, rx, y);
					cairo_scale(cr, tw / (double)ECHO_P4_ANI_W, th / (double)ECHO_P4_ANI_H);
					cairo_set_source_surface(cr, s1, 0.0, 0.0);
					cairo_paint(cr);
					cairo_restore(cr);
					cairo_surface_destroy(s1);
				} else {
					yuvarlak_kutu(cr, rx, y, tw, th, 4.0);
					renk_kur(cr, R_KAGIT);
					cairo_fill(cr);
				}
				yuvarlak_kutu(cr, rx + 0.5, y + 0.5, tw - 1.0, th - 1.0, 4.0);
				renk_kur(cr, R_HATIRLANAN);
				cairo_set_line_width(cr, 1.1);
				cairo_stroke(cr);
				{
					char et[48];
					snprintf(et, sizeof(et), "%.1f sn önce", ua->kac_sn_once);
					cairo_set_source_rgba(cr, 0.078, 0.075, 0.071, 0.80);
					cairo_rectangle(cr, rx + 1.0, y + th - 18.0, tw - 2.0, 17.0);
					cairo_fill(cr);
					metin_ciz(cr, u->f_etiket, R_MUREKKEP, rx + 6.0, y + th - 16.0,
						  tw - 12.0, PANGO_ALIGN_LEFT, et);
				}

				/* Sağ küçük kare: SONRASINDA NE OLMUŞTU? */
				{
					double rx2 = rx + tw + 10.0;
					if (ua->sonrasi_karesi_var) {
						cairo_surface_t *s2 = cairo_image_surface_create_for_data(
							(unsigned char *)ua->sonrasi_argb, CAIRO_FORMAT_ARGB32,
							ECHO_P4_ANI_W, ECHO_P4_ANI_H, ECHO_P4_ANI_W * 4);
						cairo_save(cr);
						yuvarlak_kutu(cr, rx2, y, tw, th, 4.0);
						cairo_clip(cr);
						cairo_translate(cr, rx2, y);
						cairo_scale(cr, tw / (double)ECHO_P4_ANI_W, th / (double)ECHO_P4_ANI_H);
						cairo_set_source_surface(cr, s2, 0.0, 0.0);
						cairo_paint(cr);
						cairo_restore(cr);
						cairo_surface_destroy(s2);
					} else {
						yuvarlak_kutu(cr, rx2, y, tw, th, 4.0);
						renk_kur(cr, R_KAGIT);
						cairo_fill(cr);
						metin_ciz(cr, u->f_etiket, R_SOLUK, rx2 + 8.0, y + th * 0.5 - 7.0,
							  tw - 16.0, PANGO_ALIGN_CENTER, "Devam karesi yok");
					}
					yuvarlak_kutu(cr, rx2 + 0.5, y + 0.5, tw - 1.0, th - 1.0, 4.0);
					renk_kur(cr, R_CIZGI_ACIK);
					cairo_set_line_width(cr, 1.0);
					cairo_stroke(cr);
					cairo_set_source_rgba(cr, 0.078, 0.075, 0.071, 0.80);
					cairo_rectangle(cr, rx2 + 1.0, y + th - 18.0, tw - 2.0, 17.0);
					cairo_fill(cr);
					metin_ciz(cr, u->f_etiket, R_IKINCIL, rx2 + 6.0, y + th - 16.0,
						  tw - 12.0, PANGO_ALIGN_LEFT, "Sonrasında ne olmuştu?");
				}

				y += th + 6.0;
				if (ua->yapilan_hareket_var) {
					snprintf(alt_yazi, sizeof(alt_yazi), "Zincir #%llu · O anıda: %s",
						 (unsigned long long)ua->zincir_no, ua->yapilan_hareket);
				} else {
					snprintf(alt_yazi, sizeof(alt_yazi), "Zincir #%llu · Halka #%llu uyandı",
						 (unsigned long long)ua->zincir_no, (unsigned long long)ua->halka_no);
				}
				metin_ciz(cr, u->f_kucuk, R_IKINCIL, rx, y, rw, PANGO_ALIGN_LEFT, alt_yazi);
				y += 22.0;
			} else {
				yuvarlak_kutu(cr, rx + 0.5, y + 0.5, rw - 1.0, 38.0, 5.0);
				renk_kur(cr, R_KAGIT);
				cairo_fill_preserve(cr);
				renk_kur(cr, R_CIZGI);
				cairo_set_line_width(cr, 1.0);
				cairo_stroke(cr);
				metin_ciz(cr, u->f_kucuk, R_SOLUK, rx + 10.0, y + 11.0, rw - 20.0,
					  PANGO_ALIGN_LEFT, "Yeni sahne — henüz eşleşen eski anı uyanmadı");
				y += 46.0;
			}
		}

		renk_kur(cr, R_CIZGI);
		cairo_set_line_width(cr, 1.0);
		cairo_move_to(cr, rx, y + 0.5);
		cairo_line_to(cr, rx + rw, y + 0.5);
		cairo_stroke(cr);
		y += 10.0;

		/* --- 5b. PARÇA 3: NEDEN BU KARAR? --- */
		if (u->canli_takip && g->izlenen_aktif_kayit && g->canli_karar_var) {
			g_durum = g->canli_durum_adi;
			g_hareket = g->canli_hareket;
			g_neden = g->canli_neden;
			g_insan = g->canli_insan_zamani;
			g_makine = g->canli_makine_ns;
			g_ton = bolum_rengi(ECHO_BOLUM_KESIF, 1, g->canli_durum);
		} else if (g->bolum_sayisi > 0u) {
			size_t bi = (u->etkin_bolum_indisi < g->bolum_sayisi)
				? u->etkin_bolum_indisi : (g->bolum_sayisi - 1u);
			const ui_bolum_kopya *b = &g->bolumler[bi];
			g_durum = b->durum_adi;
			g_hareket = b->hareket_metin;
			g_neden = b->neden_metni;
			g_insan = b->insan_zamani;
			g_makine = b->makine_ns;
			g_on_ek = b->halka_siniri;
			g_ton = bolum_rengi(b->tur, b->karar_var, b->karar_durumu);
		} else {
			g_durum = g->canli_durum_adi;
			g_hareket = g->canli_hareket;
			g_neden = g->canli_neden;
			g_insan = g->canli_insan_zamani;
			g_makine = g->canli_makine_ns;
		}

		metin_ciz(cr, u->f_etiket, R_SOLUK, rx, y, rw * 0.5, PANGO_ALIGN_LEFT, "KARAR (PARÇA 3)");
		metin_ciz(cr, u->f_etiket, R_SOLUK, rx + rw * 0.45, y, rw * 0.55,
			  PANGO_ALIGN_RIGHT, g_insan);
		y += 17.0;

		renk_kur(cr, g_ton);
		cairo_arc(cr, rx + 5.0, y + 10.0, 4.5, 0.0, 6.28318530718);
		cairo_fill(cr);
		metin_ciz(cr, u->f_durum, R_MUREKKEP, rx + 16.0, y, rw - 16.0, PANGO_ALIGN_LEFT, g_durum);
		y += 24.0;

		{
			char har_satir[128];
			snprintf(har_satir, sizeof(har_satir), "Seçilen hareket: %s", g_hareket);
			metin_ciz(cr, u->f_govde, R_MUREKKEP, rx, y, rw, PANGO_ALIGN_LEFT, har_satir);
			y += 22.0;
		}

		/* Düz Türkçe neden açıklaması (insanın anında anlaması için) */
		y += metin_satirli_ciz(cr, u->f_kucuk, R_IKINCIL, rx, y, rw, 2, g_neden) + 8.0;

		/* Açılır Ayrıntılar (Makine zamanı + olasılık çubukları — kapalıyken sıfır kalabalık) */
		u->k_ayrinti = (ui_kutu){ rx, y, rw, 24.0 };
		{
			int ust = (u->ustunde_tur == HEDEF_AYRINTI);
			int bas = (u->basili_tur == HEDEF_AYRINTI);
			yuvarlak_kutu(cr, rx, y, rw, 24.0, 5.0);
			renk_kur(cr, (bas || ust) ? R_KAGIT3 : R_KAGIT2);
			cairo_fill(cr);
			metin_ciz(cr, u->f_kucuk, ust ? R_MUREKKEP : R_SOLUK,
				  rx + 6.0, y + 4.0, rw - 12.0, PANGO_ALIGN_LEFT,
				  u->ayrinti_acik ? "▾ Ayrıntılar (Makine zamanı & olasılıklar)"
						  : "▸ Ayrıntılar (Makine zamanı & olasılıklar)");
		}
		y += 28.0;

		if (u->ayrinti_acik) {
			char mk_s[128];
			snprintf(mk_s, sizeof(mk_s), "Makine zamanı: %llu ns · Ön ek: %zu halka",
				 (unsigned long long)g_makine, g_on_ek);
			metin_ciz(cr, u->f_mono_kucuk, R_IKINCIL, rx + 6.0, y, rw - 12.0,
				  PANGO_ALIGN_LEFT, mk_s);
			y += 18.0;

			if (g->aday_sayisi > 0u) {
				size_t ai;
				size_t n = (g->aday_sayisi < 3u) ? g->aday_sayisi : 3u;
				for (ai = 0; ai < n; ai++) {
					char sat[128];
					double oran = g->adaylar[ai].olasilik;
					if (oran < 0.02) oran = 0.02;
					if (oran > 1.0) oran = 1.0;
					yuvarlak_kutu(cr, rx + 6.0, y, rw - 12.0, 19.0, 4.0);
					renk_kur(cr, R_KAGIT);
					cairo_fill(cr);
					yuvarlak_kutu(cr, rx + 6.0, y, (rw - 12.0) * oran, 19.0, 4.0);
					cairo_set_source_rgba(cr, R_HATIRLANAN.r, R_HATIRLANAN.g, R_HATIRLANAN.b, 0.25);
					cairo_fill(cr);
					snprintf(sat, sizeof(sat), "[%s] %s · %%%.0f",
						 g->adaylar[ai].koken, g->adaylar[ai].hareket,
						 g->adaylar[ai].olasilik * 100.0);
					metin_ciz(cr, u->f_kucuk, R_IKINCIL, rx + 10.0, y + 2.0,
						  rw - 20.0, PANGO_ALIGN_LEFT, sat);
					y += 22.0;
				}
			}
		}

		/* --- 5c. BÖLÜMLER (yalnız gerçek geçişler) --- */
		renk_kur(cr, R_CIZGI);
		cairo_set_line_width(cr, 1.0);
		cairo_move_to(cr, rx, y + 3.5);
		cairo_line_to(cr, rx + rw, y + 3.5);
		cairo_stroke(cr);
		y += 11.0;

		{
			char say_s[32];
			metin_ciz(cr, u->f_etiket, R_SOLUK, rx, y, rw - 60.0, PANGO_ALIGN_LEFT, "BÖLÜMLER");
			snprintf(say_s, sizeof(say_s), "%zu", g->bolum_sayisi);
			metin_ciz(cr, u->f_mono_kucuk, R_SOLUK, rx + rw - 48.0, y - 1.0, 48.0,
				  PANGO_ALIGN_RIGHT, say_s);
			y += 20.0;
		}

		{
			double liste_y = y;
			double liste_h = orta_alt_y - liste_y - 8.0;
			double satir_h = 31.0;
			double toplam_h = (double)g->bolum_sayisi * satir_h;

			if (liste_h < 32.0) liste_h = 32.0;
			if (u->bolum_kaydir_y > toplam_h - liste_h) u->bolum_kaydir_y = toplam_h - liste_h;
			if (u->bolum_kaydir_y < 0.0) u->bolum_kaydir_y = 0.0;

			if (g->bolum_sayisi > u->k_bolum_kap) {
				size_t yk = (u->k_bolum_kap == 0u) ? 16u : u->k_bolum_kap * 2u;
				while (yk < g->bolum_sayisi) yk *= 2u;
				{
					ui_kutu *yeni = (ui_kutu *)realloc(
						u->k_bolum_satirlari, yk * sizeof(ui_kutu));
					if (yeni != NULL) {
						u->k_bolum_satirlari = yeni;
						u->k_bolum_kap = yk;
					}
				}
			}

			cairo_save(cr);
			cairo_rectangle(cr, rx - 4.0, liste_y, rw + 8.0, liste_h);
			cairo_clip(cr);

			for (i = 0; i < g->bolum_sayisi; i++) {
				const ui_bolum_kopya *b = &g->bolumler[i];
				double sy = liste_y + (double)i * satir_h - u->bolum_kaydir_y;
				ui_kutu ks = { rx, sy, rw, satir_h - 3.0 };
				int etkin = (i == u->etkin_bolum_indisi);
				int ust = (u->ustunde_tur == HEDEF_BOLUM_SATIRI && u->ustunde_indis == (int)i);
				int bas = (u->basili_tur == HEDEF_BOLUM_SATIRI && u->basili_indis == (int)i);
				ui_renk ton = bolum_rengi(b->tur, b->karar_var, b->karar_durumu);
				char ts[24];

				if (i < u->k_bolum_kap) {
					if (sy + satir_h > liste_y && sy < liste_y + liste_h) {
						u->k_bolum_satirlari[i] = ks;
					} else {
						u->k_bolum_satirlari[i] = (ui_kutu){ 0, 0, 0, 0 };
					}
				}
				if (sy + satir_h < liste_y || sy > liste_y + liste_h) continue;

				if (etkin || ust || bas) {
					yuvarlak_kutu(cr, ks.x, ks.y, ks.w, ks.h, 5.0);
					renk_kur(cr, bas ? R_BASILI : R_KAGIT3);
					cairo_fill(cr);
				}
				if (etkin) {
					yuvarlak_kutu(cr, ks.x, ks.y + 4.0, 2.5, ks.h - 8.0, 1.5);
					renk_kur(cr, R_VURGU);
					cairo_fill(cr);
				}

				sure_bicimle(b->zaman_ms, ts, sizeof(ts), 0);
				metin_ciz(cr, u->f_mono_kucuk, etkin ? R_MUREKKEP : R_SOLUK,
					  ks.x + 10.0, ks.y + 6.5, 42.0, PANGO_ALIGN_LEFT, ts);

				renk_kur(cr, ton);
				cairo_arc(cr, ks.x + 60.0, ks.y + ks.h * 0.5, 3.6, 0.0, 6.28318530718);
				cairo_fill(cr);

				metin_ciz(cr, etkin ? u->f_dugme : u->f_kucuk,
					  etkin ? R_MUREKKEP : R_IKINCIL,
					  ks.x + 72.0, ks.y + 5.5, ks.w - 80.0,
					  PANGO_ALIGN_LEFT, b->durum_adi);
			}
			cairo_restore(cr);
		}
	}

	/* 6. Alt şerit — Her zaman görünür Dal ağacı + Seçili dalları karıştır */
	{
		char bas[96];
		char karistir_etiket[64];

		snprintf(bas, sizeof(bas), "DAL AĞACI · %zu dal", g->dal_sayisi);
		metin_ciz(cr, u->f_etiket, R_SOLUK, 16.0, orta_alt_y + 13.0, 260.0,
			  PANGO_ALIGN_LEFT, bas);

		if (u->secili_sayisi >= 2u) {
			snprintf(karistir_etiket, sizeof(karistir_etiket),
				 "Seçili dalları karıştır (%zu)", u->secili_sayisi);
		} else {
			snprintf(karistir_etiket, sizeof(karistir_etiket), "Seçili dalları karıştır");
		}
		dugme_ciz(cr, u->k_karistir, karistir_etiket, u->f_dugme,
			  (u->secili_sayisi >= 2u), R_KARISIM,
			  (u->secili_sayisi < 2u),
			  u->ustunde_tur == HEDEF_KARISTIR, u->basili_tur == HEDEF_KARISTIR);

		if (g->dal_sayisi > 0u) {
			ui_kutu ka = u->k_agac_alani;
			double aralik = 14.0;
			double dugum_w = 204.0;
			double dugum_h = 62.0;
			double toplam_w;

			{
				double sigan_w = (ka.w - aralik * (double)(g->dal_sayisi - 1u))
					/ (double)g->dal_sayisi;
				if (sigan_w < dugum_w && sigan_w >= 156.0) dugum_w = floor(sigan_w);
				else if (sigan_w < 156.0) dugum_w = 156.0;
			}
			toplam_w = (double)g->dal_sayisi * dugum_w +
				(double)(g->dal_sayisi - 1u) * aralik;
			if (u->agac_kaydir_x > toplam_w - ka.w) u->agac_kaydir_x = toplam_w - ka.w;
			if (u->agac_kaydir_x < 0.0) u->agac_kaydir_x = 0.0;

			if (g->dal_sayisi > u->k_dal_kap) {
				size_t yk = (u->k_dal_kap == 0u) ? 8u : u->k_dal_kap * 2u;
				while (yk < g->dal_sayisi) yk *= 2u;
				{
					ui_kutu *yk1 = (ui_kutu *)realloc(u->k_dal_kartlari, yk * sizeof(ui_kutu));
					ui_kutu *yk2 = (ui_kutu *)realloc(u->k_dal_onaylar, yk * sizeof(ui_kutu));
					if (yk1 != NULL && yk2 != NULL) {
						u->k_dal_kartlari = yk1;
						u->k_dal_onaylar = yk2;
						u->k_dal_kap = yk;
					} else {
						free(yk1);
						free(yk2);
					}
				}
			}

			cairo_save(cr);
			cairo_rectangle(cr, ka.x, ka.y, ka.w, ka.h);
			cairo_clip(cr);

			for (i = 0; i < g->dal_sayisi; i++) {
				const ui_dal_kopya *d = &g->dallar[i];
				double x2 = ka.x + (double)i * (dugum_w + aralik) - u->agac_kaydir_x + dugum_w * 0.5;
				double y2 = ka.y + dugum_h;
				size_t ki;

				for (ki = 0; ki < d->kaynak_dal_sayisi; ki++) {
					uint64_t kno = d->kaynak_dallar[ki];
					size_t j;
					for (j = 0; j < g->dal_sayisi; j++) {
						if (g->dallar[j].dal_no == kno) {
							double x1 = ka.x + (double)j * (dugum_w + aralik)
								- u->agac_kaydir_x + dugum_w * 0.5;
							double y1 = ka.y + dugum_h;
							double yay = y1 + 13.0 + (double)(ki % 3u) * 5.0;
							ui_renk c = d->karistirma_dali ? R_KARISIM : R_YENI_DAL;
							cairo_set_source_rgba(cr, c.r, c.g, c.b, 0.72);
							cairo_set_line_width(cr, d->karistirma_dali ? 1.8 : 1.3);
							cairo_move_to(cr, x1, y1);
							cairo_curve_to(cr, x1, yay, x2, yay, x2, y2);
							cairo_stroke(cr);
							break;
						}
					}
				}
			}

			for (i = 0; i < g->dal_sayisi; i++) {
				const ui_dal_kopya *d = &g->dallar[i];
				double dx = ka.x + (double)i * (dugum_w + aralik) - u->agac_kaydir_x;
				double dy = ka.y;
				ui_kutu kd = { dx, dy, dugum_w, dugum_h };
				ui_kutu ko = { dx + 6.0, dy + 6.0, 24.0, 24.0 };
				int izlenen = (d->dal_no == g->izlenen_dal_no);
				int secili = dal_secili_mi(u, d->dal_no);
				int ust = (u->ustunde_tur == HEDEF_DAL_KARTI && u->ustunde_indis == (int)i);
				int bas = (u->basili_tur == HEDEF_DAL_KARTI && u->basili_indis == (int)i);
				char ust_yazi[96];
				char rol_yazi[32];
				char istat_yazi[96];

				if (i < u->k_dal_kap) {
					u->k_dal_kartlari[i] = kd;
					u->k_dal_onaylar[i] = ko;
				}
				if (dx + dugum_w < ka.x || dx > ka.x + ka.w) continue;

				yuvarlak_kutu(cr, kd.x + 0.5, kd.y + 0.5, kd.w - 1.0, kd.h - 1.0, 7.0);
				renk_kur(cr, bas ? R_BASILI : ((izlenen || ust) ? R_KAGIT3 : R_KAGIT));
				cairo_fill_preserve(cr);
				if (izlenen) {
					renk_kur(cr, R_VURGU);
					cairo_set_line_width(cr, 1.5);
				} else if (secili) {
					renk_kur(cr, R_KARISIM);
					cairo_set_line_width(cr, 1.3);
				} else {
					renk_kur(cr, ust ? R_CIZGI_ACIK : R_CIZGI);
					cairo_set_line_width(cr, 1.0);
				}
				cairo_stroke(cr);

				{
					double cx = dx + 10.0;
					double cy = dy + 9.0;
					yuvarlak_kutu(cr, cx, cy, 16.0, 16.0, 3.5);
					if (secili) {
						renk_kur(cr, R_KARISIM);
						cairo_fill(cr);
						renk_kur(cr, R_KAGIT);
						cairo_set_line_width(cr, 2.0);
						cairo_move_to(cr, cx + 3.5, cy + 8.5);
						cairo_line_to(cr, cx + 6.8, cy + 11.8);
						cairo_line_to(cr, cx + 12.8, cy + 4.8);
						cairo_stroke(cr);
					} else {
						renk_kur(cr, R_KAGIT2);
						cairo_fill_preserve(cr);
						renk_kur(cr, (u->ustunde_tur == HEDEF_DAL_ONAY && u->ustunde_indis == (int)i)
								 ? R_MUREKKEP : R_CIZGI_ACIK);
						cairo_set_line_width(cr, 1.1);
						cairo_stroke(cr);
					}
				}

				if (d->karistirma_dali) {
					snprintf(rol_yazi, sizeof(rol_yazi), "%zu dal karışım", d->toplam_kaynak_dal);
				} else if (d->toplam_kaynak_dal == 0u) {
					snprintf(rol_yazi, sizeof(rol_yazi), "Kök");
				} else if (d->sistem_acti) {
					snprintf(rol_yazi, sizeof(rol_yazi), "Sistem");
				} else {
					snprintf(rol_yazi, sizeof(rol_yazi), "Bölüm #%llu",
						 (unsigned long long)d->kaynak_bolum_no);
				}
				metin_ciz(cr, u->f_etiket, d->karistirma_dali ? R_KARISIM : R_SOLUK,
					  dx + dugum_w - 86.0, dy + 10.0, 76.0, PANGO_ALIGN_RIGHT, rol_yazi);

				snprintf(ust_yazi, sizeof(ust_yazi), "Dal #%llu",
					 (unsigned long long)d->dal_no);
				{
					double nw = metin_ciz(cr, u->f_dugme, R_MUREKKEP, dx + 32.0, dy + 9.0,
							      dugum_w - 118.0, PANGO_ALIGN_LEFT, ust_yazi);
					if (d->aktif_kayit) {
						renk_kur(cr, R_VURGU);
						cairo_arc(cr, dx + 32.0 + nw + 8.0, dy + 17.0, 3.2, 0.0, 6.28318530718);
						cairo_fill(cr);
					}
				}

				metin_ciz(cr, u->f_kucuk, R_IKINCIL, dx + 10.0, dy + 28.0,
					  dugum_w - 20.0, PANGO_ALIGN_LEFT, d->ad);
				snprintf(istat_yazi, sizeof(istat_yazi), "%zu zn · %zu blm · %.1f sn",
					 d->zincir_sayisi, d->bolum_sayisi, (double)d->sure_ms / 1000.0);
				metin_ciz(cr, u->f_etiket, R_SOLUK, dx + 10.0, dy + 44.0,
					  dugum_w - 20.0, PANGO_ALIGN_LEFT, istat_yazi);
			}
			cairo_restore(cr);
		}
	}

	if (u->bildirim_kalan_sn > 0.0 && u->bildirim[0] != '\0') {
		double alfa = (u->bildirim_kalan_sn < 0.4) ? (u->bildirim_kalan_sn / 0.4) : 1.0;
		double tw = metin_genisligi(cr, u->f_kucuk, u->bildirim) + 24.0;
		double bx = u->k_video.x + u->k_video.w - tw - 12.0;
		double by = u->k_video.y + 12.0;
		if (bx < u->k_video.x + 12.0) bx = u->k_video.x + 12.0;

		yuvarlak_kutu(cr, bx, by, tw, 28.0, 6.0);
		cairo_set_source_rgba(cr, R_KAGIT2.r, R_KAGIT2.g, R_KAGIT2.b, 0.94 * alfa);
		cairo_fill_preserve(cr);
		cairo_set_source_rgba(cr, R_VURGU.r, R_VURGU.g, R_VURGU.b, 0.90 * alfa);
		cairo_set_line_width(cr, 1.0);
		cairo_stroke(cr);

		{
			ui_renk yr = R_MUREKKEP;
			yr.a = alfa;
			metin_ciz(cr, u->f_kucuk, yr, bx + 12.0, by + 6.0, tw - 24.0,
				  PANGO_ALIGN_LEFT, u->bildirim);
		}
	}
}

/* ------------------------------------------- fare hedefi ve eylemler */

static void hedef_bul(const ui_durum *u, double x, double y,
		      ui_hedef_turu *tur, int *indis)
{
	size_t i;

	*tur = HEDEF_YOK;
	*indis = -1;

	if (icinde_mi(u->k_oynat, x, y))  { *tur = HEDEF_OYNAT_DURAKLAT; return; }
	if (icinde_mi(u->k_canli, x, y))  { *tur = HEDEF_CANLI; return; }
	if (u->gorunum.el_bagli && !u->gorunum.salt_gozlem && icinde_mi(u->k_el, x, y)) {
		*tur = HEDEF_EL_ANAHTARI;
		return;
	}
	if (icinde_mi(u->k_katman, x, y))   { *tur = HEDEF_KATMAN_ANAHTARI; return; }
	if (icinde_mi(u->k_dallan, x, y))   { *tur = HEDEF_DALLAN; return; }
	if (icinde_mi(u->k_karistir, x, y)) { *tur = HEDEF_KARISTIR; return; }
	if (icinde_mi(u->k_ayrinti, x, y))  { *tur = HEDEF_AYRINTI; return; }
	if (icinde_mi(u->k_cubuk, x, y))    { *tur = HEDEF_ZAMAN_CUBUGU; return; }

	for (i = 0; i < u->gorunum.bolum_sayisi && i < u->k_bolum_kap; i++) {
		if (u->k_bolum_satirlari[i].w > 0.0 && icinde_mi(u->k_bolum_satirlari[i], x, y)) {
			*tur = HEDEF_BOLUM_SATIRI;
			*indis = (int)i;
			return;
		}
	}
	for (i = 0; i < u->gorunum.dal_sayisi && i < u->k_dal_kap; i++) {
		if (icinde_mi(u->k_dal_onaylar[i], x, y)) {
			*tur = HEDEF_DAL_ONAY;
			*indis = (int)i;
			return;
		}
		if (icinde_mi(u->k_dal_kartlari[i], x, y)) {
			*tur = HEDEF_DAL_KARTI;
			*indis = (int)i;
			return;
		}
	}
}

static void zaman_cubugundan_sar(ui_durum *u, double mx)
{
	double oran = (mx - u->k_cubuk.x) / ((u->k_cubuk.w > 1.0) ? u->k_cubuk.w : 1.0);
	double toplam = (u->gorunum.izlenen_sure_ms > 0) ? (double)u->gorunum.izlenen_sure_ms : 0.0;

	if (oran < 0.0) oran = 0.0;
	if (oran > 1.0) oran = 1.0;
	u->canli_takip = 0;
	u->oynatma_ms = oran * toplam;
	u->imlec_x_yay.deger = oran * u->k_cubuk.w;
	u->imlec_x_yay.hedef = u->imlec_x_yay.deger;
	u->imlec_x_yay.hiz = 0.0;
}

static void bolume_zipla(ui_durum *u, size_t bolum_indisi)
{
	if (bolum_indisi >= u->gorunum.bolum_sayisi) return;
	u->canli_takip = 0;
	u->etkin_bolum_indisi = bolum_indisi;
	u->oynatma_ms = (double)u->gorunum.bolumler[bolum_indisi].zaman_ms;
}

static void buradan_dallan_eylemi(echo_parca4_motor *m, ui_durum *u)
{
	size_t yeni_indis = 0u;
	size_t bi;
	uint64_t kaynak_no = u->gorunum.izlenen_dal_no;
	size_t kaynak_indis = u->gorunum.izlenen_dal_indisi;
	uint64_t bol_no = 1ULL;

	if (u->gorunum.bolum_sayisi == 0u) return;
	u->oynatiyor = 0;
	bi = (u->etkin_bolum_indisi < u->gorunum.bolum_sayisi)
		? u->etkin_bolum_indisi : (u->gorunum.bolum_sayisi - 1u);
	bol_no = u->gorunum.bolumler[bi].bolum_no;

	if (echo_parca4_bolumden_dallan(m, kaynak_indis, bi, NULL, NULL, &yeni_indis) == 0) {
		uint64_t yeni_no = 0ULL;
		char msg[160];
		pthread_mutex_lock(&m->kilit);
		if (yeni_indis < m->p3.dal_sayisi) yeni_no = m->p3.dallar[yeni_indis].dal_no;
		pthread_mutex_unlock(&m->kilit);
		u->izlenen_dal_no = yeni_no;
		u->son_gorulen_aktif_dal_no = yeni_no;
		u->etkin_bolum_indisi = 0u;
		u->bolum_kaydir_y = 0.0;
		u->imlec_yay_basladi = 0;
		u->oynatma_ms = 0.0;
		u->oynatiyor = 1;
		u->canli_takip = 1;
		snprintf(msg, sizeof(msg), "Dal #%llu · Bölüm #%llu anından Dal #%llu açıldı",
			 (unsigned long long)kaynak_no, (unsigned long long)bol_no,
			 (unsigned long long)yeni_no);
		bildirim_kur(u, msg);
	}
}

static void secili_dallari_karistir_eylemi(echo_parca4_motor *m, ui_durum *u)
{
	size_t *indisler;
	size_t sayi = 0u;
	size_t i;
	size_t j;
	size_t yeni_indis = 0u;

	if (u->secili_sayisi < 2u) return;
	indisler = (size_t *)malloc(u->secili_sayisi * sizeof(size_t));
	if (indisler == NULL) return;

	pthread_mutex_lock(&m->kilit);
	for (i = 0; i < u->secili_sayisi; i++) {
		for (j = 0; j < m->p3.dal_sayisi; j++) {
			if (m->p3.dallar[j].dal_no == u->secili_dallar[i]) {
				indisler[sayi++] = j;
				break;
			}
		}
	}
	pthread_mutex_unlock(&m->kilit);

	if (sayi >= 2u &&
	    echo_parca4_dallari_karistir(m, indisler, sayi, NULL, NULL, &yeni_indis) == 0) {
		uint64_t yeni_no = 0ULL;
		char msg[160];
		pthread_mutex_lock(&m->kilit);
		if (yeni_indis < m->p3.dal_sayisi) yeni_no = m->p3.dallar[yeni_indis].dal_no;
		pthread_mutex_unlock(&m->kilit);
		u->secili_sayisi = 0u;
		u->izlenen_dal_no = yeni_no;
		u->son_gorulen_aktif_dal_no = yeni_no;
		u->etkin_bolum_indisi = 0u;
		u->bolum_kaydir_y = 0.0;
		u->imlec_yay_basladi = 0;
		u->oynatma_ms = 0.0;
		u->oynatiyor = 1;
		u->canli_takip = 1;
		snprintf(msg, sizeof(msg), "%zu dal harmanlanarak Dal #%llu oluşturuldu",
			 sayi, (unsigned long long)yeni_no);
		bildirim_kur(u, msg);
	}
	free(indisler);
}

static void pencere_konumunu_bildir(SDL_Window *pencere, echo_parca4_motor *m)
{
	int x = 0, y = 0, w = 0, h = 0;
	SDL_GetWindowPosition(pencere, &x, &y);
	SDL_GetWindowSize(pencere, &w, &h);
	atomic_store(&m->pencere_x, x);
	atomic_store(&m->pencere_y, y);
	atomic_store(&m->pencere_w, w);
	atomic_store(&m->pencere_h, h);
}

/* ------------------------------------------- ana native pencere döngüsü */

int echo_parca4_pencere_calistir(echo_parca4_motor *m,
				 const echo_parca4_pencere_ayar *ayar)
{
	SDL_Window *pencere = NULL;
	SDL_Renderer *cizici = NULL;
	SDL_Texture *doku = NULL;
	cairo_surface_t *yuzey = NULL;
	cairo_t *cr = NULL;
	echo_pencere_kaydedici kayit;
	ui_durum u;
	int32_t bas_w = (ayar != NULL && ayar->genislik > 640) ? ayar->genislik : 1600;
	int32_t bas_h = (ayar != NULL && ayar->yukseklik > 480) ? ayar->yukseklik : 960;
	uint64_t son_tick_ns;
	uint64_t kayit_bas_ns;
	int calis = 1;

	if (m == NULL) return -1;
	memset(&u, 0, sizeof(u));
	memset(&kayit, 0, sizeof(kayit));
	u.win_w = bas_w;
	u.win_h = bas_h;
	u.ekran_g = m->ekran_genislik;
	u.ekran_y = m->ekran_yukseklik;
	u.oynatiyor = 1;
	u.canli_takip = 1;
	u.katman_acik = 1;
	u.cubuk_kalinlik_yay.deger = 7.0;
	u.cubuk_kalinlik_yay.hedef = 7.0;
	u.cubuk_kalinlik_yay.tepki_sn = 0.16;
	u.imlec_x_yay.tepki_sn = 0.18;
	echo_video_cozucu_baslat(&u.cozucu);

	/* KWin/X11 masaüstü kompozitörünü ASLA kapatma (görev çubuğu kararmasını önler) */
	SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
	if (SDL_Init(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "echo: SDL2 başlatılamadı: %s\n", SDL_GetError());
		return -1;
	}
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

	pencere = SDL_CreateWindow("echo — Birleşik Canlı Motor ve Dallanan İzleyici",
				   SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
				   bas_w, bas_h,
				   SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN);
	if (pencere == NULL) {
		fprintf(stderr, "echo: native pencere açılamadı: %s\n", SDL_GetError());
		SDL_Quit();
		return -1;
	}
	SDL_SetWindowMinimumSize(pencere, 1080, 660);

	/* 2D yazılım çizici: KWin GLX bağlamıyla çakışmadan 60fps akıcı blit */
	cizici = SDL_CreateRenderer(pencere, -1, SDL_RENDERER_SOFTWARE);
	if (cizici == NULL) {
		fprintf(stderr, "echo: SDL2 çizici oluşturulamadı: %s\n", SDL_GetError());
		SDL_DestroyWindow(pencere);
		SDL_Quit();
		return -1;
	}

	u.f_baslik     = pango_font_description_from_string("Fira Sans Bold 13");
	u.f_durum      = pango_font_description_from_string("Fira Sans SemiBold 12.5");
	u.f_govde      = pango_font_description_from_string("Fira Sans Regular 10.5");
	u.f_dugme      = pango_font_description_from_string("Fira Sans Medium 10");
	u.f_etiket     = pango_font_description_from_string("Fira Sans SemiBold 8.5");
	u.f_kucuk      = pango_font_description_from_string("Fira Sans Regular 9.5");
	u.f_mono       = pango_font_description_from_string("Cascadia Code Medium 10.5");
	u.f_mono_kucuk = pango_font_description_from_string("Cascadia Code Regular 8.8");

	yuzey = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, u.win_w, u.win_h);
	cr = cairo_create(yuzey);
	doku = SDL_CreateTexture(cizici, SDL_PIXELFORMAT_ARGB8888,
				 SDL_TEXTUREACCESS_STREAMING, u.win_w, u.win_h);

	if (ayar != NULL && ayar->kayit_mp4_yolu != NULL && ayar->kayit_mp4_yolu[0] != '\0') {
		(void)echo_pencere_kaydedici_baslat(&kayit, ayar->kayit_mp4_yolu,
						    u.win_w, u.win_h, 30);
	}

	yerlesim_hesapla(&u, m->ekran_genislik, m->ekran_yukseklik);
	pencere_konumunu_bildir(pencere, m);
	son_tick_ns = echo_zaman_simdi().tekduze_ns;
	kayit_bas_ns = son_tick_ns;

	while (calis) {
		SDL_Event ev;
		uint64_t simdi_ns;
		double dt_sn;

		if (ayar != NULL && ayar->durdur_bayragi != NULL &&
		    atomic_load(ayar->durdur_bayragi)) {
			break;
		}

		while (SDL_PollEvent(&ev)) {
			if (ev.type == SDL_QUIT) {
				calis = 0;
			} else if (ev.type == SDL_WINDOWEVENT) {
				if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
					int32_t nw = ev.window.data1;
					int32_t nh = ev.window.data2;
					if (nw > 320 && nh > 240 && (nw != u.win_w || nh != u.win_h)) {
						u.win_w = nw;
						u.win_h = nh;
						cairo_destroy(cr);
						cairo_surface_destroy(yuzey);
						SDL_DestroyTexture(doku);
						yuzey = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, nw, nh);
						cr = cairo_create(yuzey);
						doku = SDL_CreateTexture(cizici, SDL_PIXELFORMAT_ARGB8888,
									 SDL_TEXTUREACCESS_STREAMING, nw, nh);
						yerlesim_hesapla(&u, m->ekran_genislik, m->ekran_yukseklik);
					}
					pencere_konumunu_bildir(pencere, m);
				} else if (ev.window.event == SDL_WINDOWEVENT_MOVED) {
					pencere_konumunu_bildir(pencere, m);
				}
			} else if (ev.type == SDL_MOUSEMOTION) {
				u.fare_x = (double)ev.motion.x;
				u.fare_y = (double)ev.motion.y;
				if (u.zaman_surukleniyor) {
					zaman_cubugundan_sar(&u, u.fare_x);
				} else {
					hedef_bul(&u, u.fare_x, u.fare_y,
						  &u.ustunde_tur, &u.ustunde_indis);
				}
			} else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
				u.fare_x = (double)ev.button.x;
				u.fare_y = (double)ev.button.y;
				hedef_bul(&u, u.fare_x, u.fare_y, &u.basili_tur, &u.basili_indis);
				if (u.basili_tur == HEDEF_ZAMAN_CUBUGU) {
					u.zaman_surukleniyor = 1;
					zaman_cubugundan_sar(&u, u.fare_x);
				}
			} else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
				ui_hedef_turu birak_tur = HEDEF_YOK;
				int birak_indis = -1;
				u.fare_x = (double)ev.button.x;
				u.fare_y = (double)ev.button.y;
				hedef_bul(&u, u.fare_x, u.fare_y, &birak_tur, &birak_indis);

				if (u.zaman_surukleniyor) {
					u.zaman_surukleniyor = 0;
				} else if (u.basili_tur != HEDEF_YOK &&
					   birak_tur == u.basili_tur &&
					   birak_indis == u.basili_indis) {
					if (birak_tur == HEDEF_OYNAT_DURAKLAT) {
						if (u.oynatiyor) {
							u.oynatiyor = 0;
							u.canli_takip = 0;
						} else {
							if (u.oynatma_ms >= (double)u.gorunum.izlenen_sure_ms - 40.0 &&
							    !u.gorunum.izlenen_aktif_kayit) {
								u.oynatma_ms = 0.0;
							}
							u.oynatiyor = 1;
						}
					} else if (birak_tur == HEDEF_CANLI) {
						u.izlenen_dal_no = u.gorunum.aktif_motor_dal_no;
						u.canli_takip = 1;
						u.oynatiyor = 1;
					} else if (birak_tur == HEDEF_EL_ANAHTARI) {
						int yeni = atomic_load(&m->el_cikisi_etkin) ? 0 : 1;
						atomic_store(&m->el_cikisi_etkin, yeni);
						bildirim_kur(&u, yeni ? "El motor çıkışı etkin (masaüstü korumalı)"
								      : "El motor çıkışı beklemeye alındı");
					} else if (birak_tur == HEDEF_KATMAN_ANAHTARI) {
						u.katman_acik = !u.katman_acik;
					} else if (birak_tur == HEDEF_DALLAN) {
						buradan_dallan_eylemi(m, &u);
					} else if (birak_tur == HEDEF_KARISTIR) {
						secili_dallari_karistir_eylemi(m, &u);
					} else if (birak_tur == HEDEF_AYRINTI) {
						u.ayrinti_acik = !u.ayrinti_acik;
					} else if (birak_tur == HEDEF_BOLUM_SATIRI && birak_indis >= 0) {
						bolume_zipla(&u, (size_t)birak_indis);
					} else if (birak_tur == HEDEF_DAL_ONAY && birak_indis >= 0 &&
						   (size_t)birak_indis < u.gorunum.dal_sayisi) {
						dal_secimi_degistir(&u, u.gorunum.dallar[birak_indis].dal_no);
					} else if (birak_tur == HEDEF_DAL_KARTI && birak_indis >= 0 &&
						   (size_t)birak_indis < u.gorunum.dal_sayisi) {
						const ui_dal_kopya *sd = &u.gorunum.dallar[birak_indis];
						u.izlenen_dal_no = sd->dal_no;
						u.etkin_bolum_indisi = 0u;
						u.bolum_kaydir_y = 0.0;
						u.imlec_yay_basladi = 0;
						if (sd->aktif_kayit) {
							u.canli_takip = 1;
							u.oynatiyor = 1;
						} else {
							u.canli_takip = 0;
							u.oynatma_ms = 0.0;
							u.oynatiyor = 1;
						}
					}
				}
				u.basili_tur = HEDEF_YOK;
				u.basili_indis = -1;
			} else if (ev.type == SDL_MOUSEWHEEL) {
				if (icinde_mi(u.k_agac_alani, u.fare_x, u.fare_y)) {
					u.agac_kaydir_x -= (double)ev.wheel.y * 44.0;
				} else if (icinde_mi(u.k_bolum_alani, u.fare_x, u.fare_y)) {
					u.bolum_kaydir_y -= (double)ev.wheel.y * 31.0;
				}
			} else if (ev.type == SDL_KEYDOWN) {
				SDL_Keycode sym = ev.key.keysym.sym;
				if (sym == SDLK_q || sym == SDLK_ESCAPE) {
					calis = 0;
				} else if (sym == SDLK_SPACE) {
					if (u.oynatiyor) { u.oynatiyor = 0; u.canli_takip = 0; }
					else {
						if (u.oynatma_ms >= (double)u.gorunum.izlenen_sure_ms - 40.0 &&
						    !u.gorunum.izlenen_aktif_kayit) u.oynatma_ms = 0.0;
						u.oynatiyor = 1;
					}
				} else if (sym == SDLK_LEFT && u.etkin_bolum_indisi > 0u) {
					bolume_zipla(&u, u.etkin_bolum_indisi - 1u);
				} else if (sym == SDLK_RIGHT && u.etkin_bolum_indisi + 1u < u.gorunum.bolum_sayisi) {
					bolume_zipla(&u, u.etkin_bolum_indisi + 1u);
				} else if (sym == SDLK_f) {
					buradan_dallan_eylemi(m, &u);
				} else if (sym == SDLK_m) {
					secili_dallari_karistir_eylemi(m, &u);
				} else if (sym == SDLK_l) {
					u.izlenen_dal_no = u.gorunum.aktif_motor_dal_no;
					u.canli_takip = 1;
					u.oynatiyor = 1;
				} else if (sym == SDLK_d) {
					u.ayrinti_acik = !u.ayrinti_acik;
				} else if (sym == SDLK_o) {
					u.katman_acik = !u.katman_acik;
				}
			}
		}

		simdi_ns = echo_zaman_simdi().tekduze_ns;
		dt_sn = (double)(simdi_ns - son_tick_ns) / 1e9;
		son_tick_ns = simdi_ns;
		if (dt_sn < 0.0 || dt_sn > 0.25) dt_sn = 0.016;

		if (u.bildirim_kalan_sn > 0.0) {
			u.bildirim_kalan_sn -= dt_sn;
			if (u.bildirim_kalan_sn < 0.0) u.bildirim_kalan_sn = 0.0;
		}

		motordan_durum_ve_kare_al(m, &u, dt_sn);

		u.cubuk_kalinlik_yay.hedef =
			(u.zaman_surukleniyor || u.ustunde_tur == HEDEF_ZAMAN_CUBUGU) ? 11.0 : 7.0;
		yay_guncelle(&u.cubuk_kalinlik_yay, dt_sn);

		{
			double toplam_ms = (u.gorunum.izlenen_sure_ms > 1)
				? (double)u.gorunum.izlenen_sure_ms : 1.0;
			double hedef_x = (u.oynatma_ms / toplam_ms) * u.k_cubuk.w;
			if (u.zaman_surukleniyor) {
				u.imlec_x_yay.deger = hedef_x;
				u.imlec_x_yay.hedef = hedef_x;
				u.imlec_x_yay.hiz = 0.0;
			} else {
				u.imlec_x_yay.hedef = hedef_x;
				yay_guncelle(&u.imlec_x_yay, dt_sn);
			}
		}

		sahne_ciz(cr, &u);
		cairo_surface_flush(yuzey);

		{
			const uint8_t *veri = cairo_image_surface_get_data(yuzey);
			int stride = cairo_image_surface_get_stride(yuzey);
			SDL_UpdateTexture(doku, NULL, veri, stride);
			SDL_RenderClear(cizici);
			SDL_RenderCopy(cizici, doku, NULL, NULL);
			SDL_RenderPresent(cizici);

			if (kayit.hazir && u.win_w >= kayit.genislik && u.win_h >= kayit.yukseklik) {
				int64_t k_ms = (int64_t)((simdi_ns - kayit_bas_ns) / 1000000ULL);
				(void)echo_pencere_kaydedici_kare_yaz(&kayit, veri, stride, k_ms);
			}
		}

		SDL_Delay(16);
	}

	if (kayit.hazir) echo_pencere_kaydedici_kapat(&kayit);

	pango_font_description_free(u.f_baslik);
	pango_font_description_free(u.f_durum);
	pango_font_description_free(u.f_govde);
	pango_font_description_free(u.f_dugme);
	pango_font_description_free(u.f_etiket);
	pango_font_description_free(u.f_kucuk);
	pango_font_description_free(u.f_mono);
	pango_font_description_free(u.f_mono_kucuk);

	echo_video_cozucu_yoket(&u.cozucu);
	free(u.canli_argb);
	free(u.secili_dallar);
	free(u.k_bolum_satirlari);
	free(u.k_dal_kartlari);
	free(u.k_dal_onaylar);
	free(u.gorunum.dallar);
	free(u.gorunum.bolumler);

	cairo_destroy(cr);
	cairo_surface_destroy(yuzey);
	SDL_DestroyTexture(doku);
	SDL_DestroyRenderer(cizici);
	SDL_DestroyWindow(pencere);
	SDL_Quit();
	return 0;
}
