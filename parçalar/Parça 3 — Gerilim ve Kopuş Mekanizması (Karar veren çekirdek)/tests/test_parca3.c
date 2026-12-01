/*
 * test_parca3.c — echo Parça 3 kapsamlı ASan + UBSan doğrulama testleri.
 *
 * Parça 1'in gerçek görsel algı motoru ve Parça 2'nin canlı zincir/hatırlama
 * motoru üzerinde PRNG'siz, sayaç tablosuz Parça 3 kriterlerini sınar:
 *   1. Hatırlanan yoldan seçim (1 -> hareket -> 2 -> 3 -> 1) ve El protokolü
 *   2. Boş hareketten sabit eşiksiz, zar atmasız Kopuş & Enkazdan deneme + ritme uyum
 *   3. Doygunlukla determinist kilitlenme olmaması ve sıfır-olmayan çekiş dağılımı
 *   4. Sınırsız (N-yönlü) dallanma ve çoklu dal karıştırma (3 dal ve 10 dal; sıfır silme)
 *   5. Arı Türkçe çıktı, ikili zaman (Z'li ISO yok) ve açık uçlu Serbest mod
 *   6. PRNG'siz görsel-yapısal hedefleme (Parça 1 köşe/değişim odaklı) ve
 *      genelleme varsayımı yokluğu (alakasız bağlamda sayaç dayatması yok)
 */
#define _POSIX_C_SOURCE 200809L

#include "../src/echo_parca3.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void dikdortgen_boya(echo_kare *k, int32_t x0, int32_t y0,
			   int32_t w, int32_t h, uint8_t r, uint8_t g, uint8_t b)
{
	int32_t y;
	int32_t x;
	for (y = y0; y < y0 + h; y++) {
		for (x = x0; x < x0 + w; x++) {
			size_t idx = ((size_t)y * (size_t)k->genislik + (size_t)x) * 3u;
			k->piksel[idx + 0u] = r;
			k->piksel[idx + 1u] = g;
			k->piksel[idx + 2u] = b;
		}
	}
}

static void dama_ciz(echo_kare *k, int32_t x0, int32_t y0,
		     int32_t w, int32_t h, int32_t adim)
{
	int32_t y;
	int32_t x;
	for (y = 0; y < h; y++) {
		for (x = 0; x < w; x++) {
			int beyaz = (((x / adim) + (y / adim)) % 2) == 0;
			uint8_t v = beyaz ? 235u : 25u;
			size_t idx = ((size_t)(y0 + y) * (size_t)k->genislik +
				      (size_t)(x0 + x)) * 3u;
			k->piksel[idx + 0u] = v;
			k->piksel[idx + 1u] = v;
			k->piksel[idx + 2u] = v;
		}
	}
}

static void yatay_serit_ciz(echo_kare *k, int32_t x0, int32_t y0,
			    int32_t w, int32_t h, int32_t bant)
{
	int32_t y;
	int32_t x;
	for (y = 0; y < h; y++) {
		uint8_t v = (((y / bant) % 2) == 0) ? 220u : 40u;
		for (x = 0; x < w; x++) {
			size_t idx = ((size_t)(y0 + y) * (size_t)k->genislik +
				      (size_t)(x0 + x)) * 3u;
			k->piksel[idx + 0u] = v;
			k->piksel[idx + 1u] = v;
			k->piksel[idx + 2u] = v;
		}
	}
}

static void dikey_serit_ciz(echo_kare *k, int32_t x0, int32_t y0,
			    int32_t w, int32_t h, int32_t bant)
{
	int32_t y;
	int32_t x;
	for (y = 0; y < h; y++) {
		for (x = 0; x < w; x++) {
			uint8_t v = (((x / bant) % 2) == 0) ? 210u : 50u;
			size_t idx = ((size_t)(y0 + y) * (size_t)k->genislik +
				      (size_t)(x0 + x)) * 3u;
			k->piksel[idx + 0u] = v;
			k->piksel[idx + 1u] = v;
			k->piksel[idx + 2u] = v;
		}
	}
}

static echo_zaman zaman_yap(uint64_t taban_ns, uint64_t artis_ns)
{
	echo_zaman z;
	z.makine_ns = taban_ns + artis_ns;
	z.tekduze_ns = 1000000000ULL + artis_ns;
	echo_zaman_insan_bicimle(z.makine_ns, z.insan_zamani, sizeof(z.insan_zamani));
	return z;
}

static void duzen_1_hazirla(echo_kare *k)
{
	dikdortgen_boya(k, 0, 0, k->genislik, k->yukseklik, 24, 30, 42);
	dama_ciz(k, 16, 16, 64, 64, 8);
}

static void duzen_2_hazirla(echo_kare *k)
{
	dikdortgen_boya(k, 0, 0, k->genislik, k->yukseklik, 34, 48, 36);
	dama_ciz(k, 16, 16, 64, 64, 8);
	dama_ciz(k, 112, 80, 64, 64, 8);
}

static void duzen_3_hazirla(echo_kare *k)
{
	dikdortgen_boya(k, 0, 0, k->genislik, k->yukseklik, 52, 28, 30);
	yatay_serit_ciz(k, 20, 20, 160, 120, 10);
}

static void duzen_4_hazirla(echo_kare *k)
{
	dikdortgen_boya(k, 0, 0, k->genislik, k->yukseklik, 30, 32, 60);
	dikey_serit_ciz(k, 30, 24, 140, 110, 10);
}

typedef struct tepki_yakala_bg {
	size_t sayi;
	char son_satir[128];
	int gecerli_hepsi;
} tepki_yakala_bg;

static void tepki_yakala(void *baglam, echo_kanal_turu kanal, const char *satir)
{
	tepki_yakala_bg *bg = (tepki_yakala_bg *)baglam;
	echo_el_olayi test_olay;

	assert(kanal == ECHO_KANAL_TEPKI);
	if (echo_el_satir_ayristir(satir, &test_olay) != 1) {
		bg->gecerli_hepsi = 0;
	}
	snprintf(bg->son_satir, sizeof(bg->son_satir), "%s", satir);
	bg->sayi++;
}

/*
 * Kriter 1: Hatırlanan yoldan seçim (1 -> hareket -> 2 -> 3 -> 1)
 * ve Parça 3 -> Sinaps -> El protokol çıkışı (PRNG'siz).
 */
static void test_kriter1_hatirlanan_yol(void)
{
	echo_parca1_motor p1;
	echo_parca3_motor p3;
	echo_kare k1, k2, k3;
	echo_el_olayi el_hedef;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;
	tepki_yakala_bg tepki_bg;
	size_t hatirlanan_secim_sayisi = 0u;
	size_t kesif_secim_sayisi = 0u;
	size_t i;

	memset(&tepki_bg, 0, sizeof(tepki_bg));
	tepki_bg.gecerli_hepsi = 1;

	assert(echo_parca1_baslat(&p1, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca3_baslat(&p3, 200, 160, ECHO_AKIS_STANDART) == 0);
	echo_parca3_tepki_kancasi_tak(&p3, tepki_yakala, &tepki_bg);

	assert(echo_kare_olustur(&k1, 200, 160) == 0);
	assert(echo_kare_olustur(&k2, 200, 160) == 0);
	assert(echo_kare_olustur(&k3, 200, 160) == 0);
	duzen_1_hazirla(&k1);
	duzen_2_hazirla(&k2);
	duzen_3_hazirla(&k3);

	{
		echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k1, &z0);
		assert(pkt != NULL);
		assert(echo_parca3_gozlem_isle(&p3, pkt) != NULL);
	}

	assert(echo_el_satir_ayristir("MOVE_ABS 120 80", &el_hedef) == 1);
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 100000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 250000000ULL);
		assert(echo_parca1_el_olayi_isle(&p1, &el_hedef, &z1) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3, &el_hedef, &z1) != NULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k2, &z2);
		assert(pkt != NULL);
		assert(echo_parca3_gozlem_isle(&p3, pkt) != NULL);
	}

	{
		echo_zaman z3 = zaman_yap(taban.makine_ns, 500000000ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k3, &z3);
		assert(pkt != NULL);
		assert(echo_parca3_gozlem_isle(&p3, pkt) != NULL);
	}

	{
		echo_zaman z4 = zaman_yap(taban.makine_ns, 800000000ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k1, &z4);
		assert(pkt != NULL);
		assert(echo_parca3_gozlem_isle(&p3, pkt) != NULL);
	}

	assert(echo_parca3_aktif_dal_salt(&p3)->bellek.son_hatirlama.uyanan_sayisi > 0u);

	for (i = 0; i < 40u; i++) {
		echo_zaman zk = zaman_yap(taban.makine_ns, 900000000ULL + i * 1000000ULL);
		const echo_karar_kaydi *k = echo_parca3_karar_ver(&p3, pkt, &zk);
		size_t ai;
		double top_pay = 0.0;

		assert(k != NULL);
		assert(k->hareket_secildi == 1);
		assert(k->aday_sayisi >= 4u);

		/* İlk dönüşte anında hatırlanan yol seçilmeli */
		if (i == 0u) {
			assert(k->durum == ECHO_KARAR_HATIRLANAN_YOL);
			assert(k->secilen_hareket.tur == ECHO_EL_MOVE_ABS);
			assert(k->secilen_hareket.a == 120 && k->secilen_hareket.b == 80);
		}

		for (ai = 0; ai < k->aday_sayisi; ai++) {
			assert(k->adaylar[ai].cekis_payi > 0.0);
			top_pay += k->adaylar[ai].cekis_payi;
		}
		assert(top_pay > 0.999 && top_pay < 1.001);

		if (k->durum == ECHO_KARAR_HATIRLANAN_YOL &&
		    k->secilen_hareket.tur == ECHO_EL_MOVE_ABS &&
		    k->secilen_hareket.a == 120 &&
		    k->secilen_hareket.b == 80) {
			assert(k->kaynak_zincir_no > 0ULL);
			assert(k->kaynak_halka_no > 0ULL);
			hatirlanan_secim_sayisi++;
		} else if (k->durum == ECHO_KARAR_KESIF) {
			kesif_secim_sayisi++;
		}
	}

	/* Hatırlanan yol baskın olmalı, doygunlukla keşif de nefes almalı */
	assert(hatirlanan_secim_sayisi >= 22u);
	assert(kesif_secim_sayisi > 0u);
	assert(tepki_bg.sayi >= 40u);
	assert(tepki_bg.gecerli_hepsi == 1);

	echo_kare_yoket(&k1);
	echo_kare_yoket(&k2);
	echo_kare_yoket(&k3);
	echo_parca3_yoket(&p3);
	echo_parca1_yoket(&p1);
	printf("  [GEÇTİ] Kriter 1 : PRNG'siz Hatırlanan yol (%zu/40 Hatırlanan, %zu/40 Keşif) ve El protokolü\n",
	       hatirlanan_secim_sayisi, kesif_secim_sayisi);
}

/*
 * Kriter 2: Sabit eşiksiz, zar atmasız Kopuş, Enkazdan deneme ve
 * sistemin kendi geçmiş çözüm ritmine göreli uyum kanıtı.
 */
static void test_kriter2_kopus_ve_enkazdan_deneme(void)
{
	echo_parca1_motor p1_hizli, p1_yavas;
	echo_parca3_motor p3_hizli, p3_yavas;
	echo_kare kx, ky, kd;
	echo_el_olayi el_enkaz, el_bos;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;
	double hizli_gerilim = 0.0;
	double yavas_gerilim = 0.0;
	int kopus_goruldu = 0;
	int enkaz_goruldu = 0;
	int farkli_tur_goruldu = 0;
	uint64_t t_ns = 0ULL;
	size_t i;

	assert(echo_parca1_baslat(&p1_hizli, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca3_baslat(&p3_hizli, 200, 160, ECHO_AKIS_STANDART) == 0);

	assert(echo_parca1_baslat(&p1_yavas, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca3_baslat(&p3_yavas, 200, 160, ECHO_AKIS_STANDART) == 0);

	assert(echo_kare_olustur(&kx, 200, 160) == 0);
	assert(echo_kare_olustur(&ky, 200, 160) == 0);
	assert(echo_kare_olustur(&kd, 200, 160) == 0);
	duzen_1_hazirla(&kx);
	duzen_2_hazirla(&ky);
	duzen_4_hazirla(&kd);

	assert(echo_el_satir_ayristir("KEY_DOWN 28", &el_enkaz) == 1);
	assert(echo_el_satir_ayristir("MOVE_ABS 10 10", &el_bos) == 1);

	/* A) Hızlı ritimli motor: 4 kez 0 boş adımla anında değişim */
	for (i = 0; i < 4u; i++) {
		echo_zaman za = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
		echo_zaman ze = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
		echo_zaman zb = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
		pkt = echo_parca1_kare_degerlendir(&p1_hizli, &kx, &za);
		assert(echo_parca3_gozlem_isle(&p3_hizli, pkt) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1_hizli, &el_enkaz, &ze) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3_hizli, &el_enkaz, &ze) != NULL);
		pkt = echo_parca1_kare_degerlendir(&p1_hizli, &ky, &zb);
		assert(echo_parca3_gozlem_isle(&p3_hizli, pkt) != NULL);
	}

	/* B) Yavaş ritimli motor: 2 kez her değişimden önce 8 karşılıksız adım */
	t_ns = 0ULL;
	for (i = 0; i < 2u; i++) {
		size_t b;
		echo_zaman za = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
		pkt = echo_parca1_kare_degerlendir(&p1_yavas, &kx, &za);
		assert(echo_parca3_gozlem_isle(&p3_yavas, pkt) != NULL);
		for (b = 0; b < 8u; b++) {
			echo_zaman ze = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
			echo_zaman zg = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
			assert(echo_parca1_el_olayi_isle(&p1_yavas, &el_bos, &ze) == 0);
			assert(echo_parca3_el_hareketi_isle(&p3_yavas, &el_bos, &ze) != NULL);
			pkt = echo_parca1_kare_degerlendir(&p1_yavas, &kx, &zg);
			assert(echo_parca3_gozlem_isle(&p3_yavas, pkt) != NULL);
		}
		{
			echo_zaman ze = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
			echo_zaman zb = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
			assert(echo_parca1_el_olayi_isle(&p1_yavas, &el_enkaz, &ze) == 0);
			assert(echo_parca3_el_hareketi_isle(&p3_yavas, &el_enkaz, &ze) != NULL);
			pkt = echo_parca1_kare_degerlendir(&p1_yavas, &ky, &zb);
			assert(echo_parca3_gozlem_isle(&p3_yavas, pkt) != NULL);
		}
	}

	/*
	 * Aynı durgun bağlamda 2 karşılıksız adımda:
	 *   - Hızlı ritimli motor kendi 0-adımlık ritmini aştığı için kopuşa/enkaza geçer
	 *   - Yavaş ritimli motor kendi 8-adımlık ritmini aşmadığı için erken kopmaz
	 */
	{
		echo_zaman zd = zaman_yap(taban.makine_ns, t_ns += 100000000ULL);
		const echo_algi_paketi *ph = echo_parca1_kare_degerlendir(&p1_hizli, &kd, &zd);
		const echo_algi_paketi *py = echo_parca1_kare_degerlendir(&p1_yavas, &kd, &zd);
		assert(echo_parca3_gozlem_isle(&p3_hizli, ph) != NULL);
		assert(echo_parca3_gozlem_isle(&p3_yavas, py) != NULL);

		for (i = 0; i < 2u; i++) {
			echo_zaman ze = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
			echo_zaman zg = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
			assert(echo_parca1_el_olayi_isle(&p1_hizli, &el_bos, &ze) == 0);
			assert(echo_parca3_el_hareketi_isle(&p3_hizli, &el_bos, &ze) != NULL);
			ph = echo_parca1_kare_degerlendir(&p1_hizli, &kd, &zg);
			assert(echo_parca3_gozlem_isle(&p3_hizli, ph) != NULL);

			assert(echo_parca1_el_olayi_isle(&p1_yavas, &el_bos, &ze) == 0);
			assert(echo_parca3_el_hareketi_isle(&p3_yavas, &el_bos, &ze) != NULL);
			py = echo_parca1_kare_degerlendir(&p1_yavas, &kd, &zg);
			assert(echo_parca3_gozlem_isle(&p3_yavas, py) != NULL);
		}

		{
			echo_zaman zk = zaman_yap(taban.makine_ns, t_ns += 50000000ULL);
			const echo_karar_kaydi *kh = echo_parca3_karar_ver(&p3_hizli, ph, &zk);
			const echo_karar_kaydi *ky_k = echo_parca3_karar_ver(&p3_yavas, py, &zk);
			assert(kh != NULL && ky_k != NULL);
			hizli_gerilim = kh->goreli_gerilim;
			yavas_gerilim = ky_k->goreli_gerilim;
			assert(hizli_gerilim > yavas_gerilim);
			assert(kh->durum == ECHO_KARAR_KOPUS ||
			       kh->durum == ECHO_KARAR_ENKAZDAN_DENEME);
			assert(ky_k->durum == ECHO_KARAR_KESIF);
		}
	}

	/* Durgunluk sürdükçe hem Enkazdan deneme hem farklı türe Kopuş üretmeli */
	for (i = 0; i < 30u; i++) {
		echo_zaman ze = zaman_yap(taban.makine_ns, t_ns += 40000000ULL);
		echo_zaman zg = zaman_yap(taban.makine_ns, t_ns += 40000000ULL);
		echo_zaman zk = zaman_yap(taban.makine_ns, t_ns += 40000000ULL);
		const echo_karar_kaydi *k;

		assert(echo_parca1_el_olayi_isle(&p1_hizli, &el_bos, &ze) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3_hizli, &el_bos, &ze) != NULL);
		pkt = echo_parca1_kare_degerlendir(&p1_hizli, &kd, &zg);
		assert(echo_parca3_gozlem_isle(&p3_hizli, pkt) != NULL);

		k = echo_parca3_karar_ver(&p3_hizli, pkt, &zk);
		assert(k != NULL);
		if (k->durum == ECHO_KARAR_KOPUS) {
			kopus_goruldu = 1;
			if (k->secilen_hareket.tur != ECHO_EL_MOVE_ABS) {
				farkli_tur_goruldu = 1;
			}
		} else if (k->durum == ECHO_KARAR_ENKAZDAN_DENEME) {
			enkaz_goruldu = 1;
			assert(k->secilen_hareket.tur == ECHO_EL_KEY_DOWN);
			assert(k->secilen_hareket.a == 28);
			assert(k->kaynak_zincir_no > 0ULL);
		}
	}

	assert(kopus_goruldu == 1);
	assert(farkli_tur_goruldu == 1);
	assert(enkaz_goruldu == 1);

	echo_kare_yoket(&kx);
	echo_kare_yoket(&ky);
	echo_kare_yoket(&kd);
	echo_parca3_yoket(&p3_hizli);
	echo_parca1_yoket(&p1_hizli);
	echo_parca3_yoket(&p3_yavas);
	echo_parca1_yoket(&p1_yavas);
	printf("  [GEÇTİ] Kriter 2 : Sabit eşiksiz, zar atmasız Kopuş & Enkazdan deneme (ritim: hızlı=%.1f%% > yavaş=%.1f%%)\n",
	       hizli_gerilim * 100.0, yavas_gerilim * 100.0);
}

/*
 * Kriter 3: Determinist kilitlenme olmaması (aynı bağlam ve aynı zincir ağı
 * üstünde PRNG olmadan doygunluk çekişiyle tüm yolların ve keşfin yaşaması).
 */
static void test_kriter3_determinist_kilitlenme_yok(void)
{
	echo_parca1_motor p1;
	echo_parca3_motor p3;
	echo_kare k1, k2, k3, k4;
	echo_el_olayi el1, el2;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt_1;
	echo_el_olayi ilk_secim;
	int ilk_var = 0;
	int farkli_secim_goruldu = 0;
	int yol1_goruldu = 0;
	int yol2_goruldu = 0;
	int kesif_goruldu = 0;
	size_t i;

	assert(echo_parca1_baslat(&p1, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca3_baslat(&p3, 200, 160, ECHO_AKIS_STANDART) == 0);

	assert(echo_kare_olustur(&k1, 200, 160) == 0);
	assert(echo_kare_olustur(&k2, 200, 160) == 0);
	assert(echo_kare_olustur(&k3, 200, 160) == 0);
	assert(echo_kare_olustur(&k4, 200, 160) == 0);
	duzen_1_hazirla(&k1);
	duzen_2_hazirla(&k2);
	duzen_3_hazirla(&k3);
	duzen_4_hazirla(&k4);

	assert(echo_el_satir_ayristir("BTN_DOWN L", &el1) == 1);
	assert(echo_el_satir_ayristir("KEY_DOWN 57", &el2) == 1);

	{
		echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
		echo_zaman z1 = zaman_yap(taban.makine_ns, 50000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 100000000ULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k1, &z0)) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &el1, &z1) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3, &el1, &z1) != NULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k2, &z2)) != NULL);
	}
	{
		echo_zaman z3 = zaman_yap(taban.makine_ns, 200000000ULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k3, &z3)) != NULL);
	}
	{
		echo_zaman z4 = zaman_yap(taban.makine_ns, 300000000ULL);
		echo_zaman z5 = zaman_yap(taban.makine_ns, 350000000ULL);
		echo_zaman z6 = zaman_yap(taban.makine_ns, 400000000ULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k1, &z4)) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &el2, &z5) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3, &el2, &z5) != NULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k4, &z6)) != NULL);
	}
	{
		echo_zaman z7 = zaman_yap(taban.makine_ns, 500000000ULL);
		echo_zaman z8 = zaman_yap(taban.makine_ns, 600000000ULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k3, &z7)) != NULL);
		pkt_1 = echo_parca1_kare_degerlendir(&p1, &k1, &z8);
		assert(echo_parca3_gozlem_isle(&p3, pkt_1) != NULL);
	}

	memset(&ilk_secim, 0, sizeof(ilk_secim));
	for (i = 0; i < 60u; i++) {
		echo_zaman zk = zaman_yap(taban.makine_ns, 700000000ULL + i * 1000000ULL);
		const echo_karar_kaydi *k = echo_parca3_karar_ver(&p3, pkt_1, &zk);
		size_t ai;

		assert(k != NULL);
		for (ai = 0; ai < k->aday_sayisi; ai++) {
			assert(k->adaylar[ai].cekis_payi > 0.0);
		}
		if (!ilk_var) {
			ilk_secim = k->secilen_hareket;
			ilk_var = 1;
		} else if (k->secilen_hareket.tur != ilk_secim.tur ||
			   k->secilen_hareket.a != ilk_secim.a ||
			   k->secilen_hareket.b != ilk_secim.b ||
			   k->secilen_hareket.buton != ilk_secim.buton) {
			farkli_secim_goruldu = 1;
		}

		if (k->secilen_hareket.tur == ECHO_EL_BTN_DOWN &&
		    k->secilen_hareket.buton == ECHO_EL_BTN_SOL) {
			yol1_goruldu++;
		} else if (k->secilen_hareket.tur == ECHO_EL_KEY_DOWN &&
			   k->secilen_hareket.a == 57) {
			yol2_goruldu++;
		} else if (k->durum == ECHO_KARAR_KESIF) {
			kesif_goruldu++;
		}
	}

	assert(farkli_secim_goruldu == 1);
	assert(yol1_goruldu > 0);
	assert(yol2_goruldu > 0);
	assert(kesif_goruldu > 0);

	echo_kare_yoket(&k1);
	echo_kare_yoket(&k2);
	echo_kare_yoket(&k3);
	echo_kare_yoket(&k4);
	echo_parca3_yoket(&p3);
	echo_parca1_yoket(&p1);
	printf("  [GEÇTİ] Kriter 3 : PRNG'siz doygunlukla kilitlenme yok (Yol1=%d, Yol2=%d, Keşif=%d / 60 çağrı)\n",
	       yol1_goruldu, yol2_goruldu, kesif_goruldu);
}

/*
 * Kriter 4: Sınırsız (N-yönlü) dallanma ve çoklu dal karıştırma (3 dal + 10 dal).
 */
static void test_kriter4_sinirsiz_dallanma_ve_karistirma(void)
{
	echo_parca1_motor p1;
	echo_parca3_motor p3;
	echo_kare k1, k2, k3, k4;
	echo_el_olayi e1, e2, e3;
	echo_zaman taban = echo_zaman_simdi();
	size_t d2 = 0u, d3 = 0u, d4 = 0u, d5_karisim = 0u;
	size_t kaynak3[3];
	const echo_algi_paketi *pkt_1;
	const echo_karar_kaydi *k;
	int e1_var = 0, e2_var = 0, e3_var = 0;
	size_t i;

	assert(echo_parca1_baslat(&p1, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca3_baslat(&p3, 200, 160, ECHO_AKIS_STANDART) == 0);

	assert(echo_kare_olustur(&k1, 200, 160) == 0);
	assert(echo_kare_olustur(&k2, 200, 160) == 0);
	assert(echo_kare_olustur(&k3, 200, 160) == 0);
	assert(echo_kare_olustur(&k4, 200, 160) == 0);
	duzen_1_hazirla(&k1);
	duzen_2_hazirla(&k2);
	duzen_3_hazirla(&k3);
	duzen_4_hazirla(&k4);

	assert(echo_el_satir_ayristir("MOVE_ABS 110 70", &e1) == 1);
	assert(echo_el_satir_ayristir("BTN_DOWN R", &e2) == 1);
	assert(echo_el_satir_ayristir("KEY_DOWN 28", &e3) == 1);

	{
		echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k1, &z0)) != NULL);
	}

	assert(echo_parca3_dal_ac(&p3, 0u, "Yol 1 — Mutlak fare", NULL, &d2) == 0);
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 100000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 150000000ULL);
		assert(echo_parca1_el_olayi_isle(&p1, &e1, &z1) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3, &e1, &z1) != NULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k2, &z2)) != NULL);
	}

	assert(echo_parca3_dal_ac(&p3, 0u, "Yol 2 — Sağ tıklama", NULL, &d3) == 0);
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 200000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 250000000ULL);
		assert(echo_parca1_el_olayi_isle(&p1, &e2, &z1) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3, &e2, &z1) != NULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k3, &z2)) != NULL);
	}

	assert(echo_parca3_dal_ac(&p3, 0u, "Yol 3 — Enter tuşu", NULL, &d4) == 0);
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 300000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 350000000ULL);
		assert(echo_parca1_el_olayi_isle(&p1, &e3, &z1) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3, &e3, &z1) != NULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k4, &z2)) != NULL);
	}

	kaynak3[0] = d2;
	kaynak3[1] = d3;
	kaynak3[2] = d4;
	assert(echo_parca3_dallari_karistir(&p3, kaynak3, 3u, "Üçlü karma dal",
					    NULL, &d5_karisim) == 0);
	assert(p3.dal_sayisi == 5u);
	assert(p3.dallar[d5_karisim].karistirma_dali == 1);
	assert(p3.dallar[d5_karisim].kaynak_dal_sayisi == 3u);
	assert(echo_parca3_son_karar(&p3)->durum == ECHO_KARAR_COKLU_DAL_KARISTIRMA);

	assert(p3.dallar[0].bellek.zaman_cizgisi_sayisi >= 1u);
	assert(p3.dallar[d2].bellek.zaman_cizgisi_sayisi >= 3u);
	assert(p3.dallar[d3].bellek.zaman_cizgisi_sayisi >= 3u);
	assert(p3.dallar[d4].bellek.zaman_cizgisi_sayisi >= 3u);

	{
		echo_zaman zc = zaman_yap(taban.makine_ns, 500000000ULL);
		echo_zaman za = zaman_yap(taban.makine_ns, 600000000ULL);
		echo_zaman zk = zaman_yap(taban.makine_ns, 650000000ULL);
		assert(echo_parca3_gozlem_isle(&p3, echo_parca1_kare_degerlendir(&p1, &k3, &zc)) != NULL);
		pkt_1 = echo_parca1_kare_degerlendir(&p1, &k1, &za);
		assert(echo_parca3_gozlem_isle(&p3, pkt_1) != NULL);

		k = echo_parca3_karar_ver(&p3, pkt_1, &zk);
		assert(k != NULL);
		for (i = 0; i < k->aday_sayisi; i++) {
			const echo_el_olayi *h = &k->adaylar[i].hareket;
			if (k->adaylar[i].koken == ECHO_ADAY_HATIRLANAN_YOL) {
				if (h->tur == ECHO_EL_MOVE_ABS && h->a == 110 && h->b == 70) e1_var = 1;
				if (h->tur == ECHO_EL_BTN_DOWN && h->buton == ECHO_EL_BTN_SAG) e2_var = 1;
				if (h->tur == ECHO_EL_KEY_DOWN && h->a == 28) e3_var = 1;
			}
		}
		assert(e1_var == 1 && e2_var == 1 && e3_var == 1);
	}

	{
		size_t kaynak10[10];
		size_t karma10 = 0u;
		size_t onceki_sayi;

		for (i = 0; i < 10u; i++) {
			char ad[64];
			snprintf(ad, sizeof(ad), "Paralel dal %zu", i + 1u);
			assert(echo_parca3_dal_ac(&p3, 0u, ad, NULL, &kaynak10[i]) == 0);
		}
		onceki_sayi = p3.dal_sayisi;
		assert(onceki_sayi == 15u);
		assert(echo_parca3_dallari_karistir(&p3, kaynak10, 10u,
						    "Onlu sınırsız karma dal",
						    NULL, &karma10) == 0);
		assert(p3.dal_sayisi == 16u);
		assert(p3.dallar[karma10].kaynak_dal_sayisi == 10u);
		assert(echo_parca3_karar_ver(&p3, pkt_1, NULL) != NULL);
	}

	echo_kare_yoket(&k1);
	echo_kare_yoket(&k2);
	echo_kare_yoket(&k3);
	echo_kare_yoket(&k4);
	echo_parca3_yoket(&p3);
	echo_parca1_yoket(&p1);
	printf("  [GEÇTİ] Kriter 4 : Sınırsız N-yönlü dallanma ve karıştırma (3 dal + 10 dal harmanlandı; 16/16 dal korundu)\n");
}

/*
 * Kriter 5: Arı Türkçe çıktı, ikili zaman (Z'li ISO yok) ve Serbest mod.
 */
static void test_kriter5_turkce_bicim_ve_serbest_mod(void)
{
	echo_parca3_motor p3;
	char *metin = NULL;
	size_t boyut = 0u;
	FILE *mem = open_memstream(&metin, &boyut);
	size_t d2 = 0u, d3 = 0u, d4 = 0u;
	size_t k_indis[3];

	assert(mem != NULL);
	assert(echo_parca3_baslat(&p3, 320, 240, ECHO_AKIS_SERBEST) == 0);
	assert(echo_parca3_karar_ver(&p3, NULL, NULL) != NULL);
	assert(echo_parca3_dal_ac(&p3, 0u, "Serbest dal 1", NULL, &d2) == 0);
	assert(echo_parca3_dal_ac(&p3, 0u, "Serbest dal 2", NULL, &d3) == 0);
	k_indis[0] = 0u;
	k_indis[1] = d2;
	k_indis[2] = d3;
	assert(echo_parca3_dallari_karistir(&p3, k_indis, 3u, "Serbest karma", NULL, &d4) == 0);

	echo_parca3_durum_yazdir(&p3, mem);
	fclose(mem);
	assert(metin != NULL && boyut > 0u);

	assert(strstr(metin, "Makine zamanı:") != NULL);
	assert(strstr(metin, "İnsan zamanı:") != NULL);
	assert(strstr(metin, "Seçilen hareket:") != NULL);
	assert(strstr(metin, "Karar durumu:") != NULL);
	assert(strstr(metin, "Aktif dal:") != NULL);
	assert(strstr(metin, "Dal ağacı") != NULL);
	assert(strstr(metin, "Çoklu dal karıştırma") != NULL);
	assert(strstr(metin, "Serbest mod") != NULL);

	assert(strcmp(echo_parca3_karar_durumu_adi(ECHO_KARAR_HATIRLANAN_YOL), "Hatırlanan yol") == 0);
	assert(strcmp(echo_parca3_karar_durumu_adi(ECHO_KARAR_KESIF), "Keşif") == 0);
	assert(strcmp(echo_parca3_karar_durumu_adi(ECHO_KARAR_KOPUS), "Kopuş") == 0);
	assert(strcmp(echo_parca3_karar_durumu_adi(ECHO_KARAR_ENKAZDAN_DENEME), "Enkazdan deneme") == 0);
	assert(strcmp(echo_parca3_karar_durumu_adi(ECHO_KARAR_YENI_DAL), "Yeni dal") == 0);
	assert(strcmp(echo_parca3_karar_durumu_adi(ECHO_KARAR_COKLU_DAL_KARISTIRMA), "Çoklu dal karıştırma") == 0);

	assert(strstr(metin, "snapshot_id") == NULL);
	assert(strstr(metin, "maxlen") == NULL);
	assert(strstr(metin, "Z\n") == NULL);
	assert(strstr(metin, "selected_action") == NULL);
	assert(strstr(metin, "active_branch") == NULL);
	assert(strstr(metin, "decision_state") == NULL);
	assert(strchr(metin, '_') == NULL);

	free(metin);
	echo_parca3_yoket(&p3);
	printf("  [GEÇTİ] Kriter 5 : Arı Türkçe rapor, sıfır snake_case, Z'siz ikili zaman ve Serbest mod\n");
}

/*
 * Kriter 6: PRNG'siz görsel-yapısal hedefleme ve genelleme varsayımı yokluğu.
 *   - Parça 1'in gerçek değişen bölgesini (130..170, 90..130) doğrudan hedefler
 *     (zar atıp alakasız piksele sıçramaz).
 *   - İki özdeş motor aynı görsel akışta birebir tutarlı karar üretir.
 *   - Başka bir bağlamda işe yaramış hareket, alakasız yeni bağlamda sayaç
 *     tablosuyla "Hatırlanan yol" olarak dayatılmaz.
 */
static void test_kriter6_prng_ve_genelleme_yok(void)
{
	echo_parca1_motor p1_a, p1_b;
	echo_parca3_motor p3_a, p3_b;
	echo_kare bos_k, bolge_k, yabanci_k;
	echo_el_olayi el_gecmis;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pa;
	const echo_algi_paketi *pb;
	const echo_karar_kaydi *ka;
	const echo_karar_kaydi *kb;
	size_t i;

	assert(echo_parca1_baslat(&p1_a, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca3_baslat(&p3_a, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca1_baslat(&p1_b, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca3_baslat(&p3_b, 200, 160, ECHO_AKIS_STANDART) == 0);

	assert(echo_kare_olustur(&bos_k, 200, 160) == 0);
	assert(echo_kare_olustur(&bolge_k, 200, 160) == 0);
	assert(echo_kare_olustur(&yabanci_k, 200, 160) == 0);

	dikdortgen_boya(&bos_k, 0, 0, 200, 160, 20, 24, 30);
	dikdortgen_boya(&bolge_k, 0, 0, 200, 160, 20, 24, 30);
	dama_ciz(&bolge_k, 130, 90, 40, 40, 8);
	duzen_3_hazirla(&yabanci_k);

	/* 1. Boş taban -> [130..170, 90..130] bölgesinde gerçek değişim */
	{
		echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
		echo_zaman z1 = zaman_yap(taban.makine_ns, 50000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 60000000ULL);

		assert(echo_parca3_gozlem_isle(&p3_a, echo_parca1_kare_degerlendir(&p1_a, &bos_k, &z0)) != NULL);
		assert(echo_parca3_gozlem_isle(&p3_b, echo_parca1_kare_degerlendir(&p1_b, &bos_k, &z0)) != NULL);

		pa = echo_parca1_kare_degerlendir(&p1_a, &bolge_k, &z1);
		pb = echo_parca1_kare_degerlendir(&p1_b, &bolge_k, &z1);
		assert(echo_parca3_gozlem_isle(&p3_a, pa) != NULL);
		assert(echo_parca3_gozlem_isle(&p3_b, pb) != NULL);

		ka = echo_parca3_karar_ver(&p3_a, pa, &z2);
		kb = echo_parca3_karar_ver(&p3_b, pb, &z2);
		assert(ka != NULL && kb != NULL);

		/* Gerçek değişen bölgeye (130..170, 90..130) doğrudan görsel yönelim */
		assert(ka->secilen_hareket.tur == ECHO_EL_MOVE_ABS);
		assert(ka->secilen_hareket.a >= 130 && ka->secilen_hareket.a <= 170);
		assert(ka->secilen_hareket.b >= 90 && ka->secilen_hareket.b <= 130);

		/* Görsel akışta tam tekrarlanabilirlik */
		assert(ka->secilen_hareket.tur == kb->secilen_hareket.tur);
		assert(ka->secilen_hareket.a == kb->secilen_hareket.a);
		assert(ka->secilen_hareket.b == kb->secilen_hareket.b);
	}

	/* 2. Genelleme varsayımı yok: yatay şeritte işe yarayan tuş, dikey şerit bağlamında dayatılmaz */
	assert(echo_el_satir_ayristir("KEY_DOWN 28", &el_gecmis) == 1);
	{
		echo_parca1_motor p1_g;
		echo_parca3_motor p3_g;
		echo_kare dikey_k;
		echo_zaman z3 = zaman_yap(taban.makine_ns, 100000000ULL);
		echo_zaman z4 = zaman_yap(taban.makine_ns, 150000000ULL);
		echo_zaman z5 = zaman_yap(taban.makine_ns, 200000000ULL);
		echo_zaman z6 = zaman_yap(taban.makine_ns, 250000000ULL);
		echo_zaman z7 = zaman_yap(taban.makine_ns, 300000000ULL);

		assert(echo_parca1_baslat(&p1_g, 200, 160, ECHO_AKIS_STANDART) == 0);
		assert(echo_parca3_baslat(&p3_g, 200, 160, ECHO_AKIS_STANDART) == 0);
		assert(echo_kare_olustur(&dikey_k, 200, 160) == 0);
		duzen_4_hazirla(&dikey_k);

		/* Yatay şeritte KEY_DOWN 28 gerçek değişim üretir */
		assert(echo_parca3_gozlem_isle(&p3_g, echo_parca1_kare_degerlendir(&p1_g, &yabanci_k, &z3)) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1_g, &el_gecmis, &z4) == 0);
		assert(echo_parca3_el_hareketi_isle(&p3_g, &el_gecmis, &z4) != NULL);
		assert(echo_parca3_gozlem_isle(&p3_g, echo_parca1_kare_degerlendir(&p1_g, &bos_k, &z5)) != NULL);

		/* Tamamen ayrık yönlü dikey şerit sahnesinde uyanan zincir yok -> genelleme yok */
		pa = echo_parca1_kare_degerlendir(&p1_g, &dikey_k, &z6);
		assert(echo_parca3_gozlem_isle(&p3_g, pa) != NULL);
		assert(echo_parca3_aktif_dal_salt(&p3_g)->bellek.son_hatirlama.uyanan_sayisi == 0u);

		ka = echo_parca3_karar_ver(&p3_g, pa, &z7);
		assert(ka != NULL);
		assert(ka->durum == ECHO_KARAR_KESIF);
		for (i = 0; i < ka->aday_sayisi; i++) {
			assert(ka->adaylar[i].koken != ECHO_ADAY_HATIRLANAN_YOL);
		}

		echo_kare_yoket(&dikey_k);
		echo_parca3_yoket(&p3_g);
		echo_parca1_yoket(&p1_g);
	}

	echo_kare_yoket(&bos_k);
	echo_kare_yoket(&bolge_k);
	echo_kare_yoket(&yabanci_k);
	echo_parca3_yoket(&p3_a);
	echo_parca1_yoket(&p1_a);
	echo_parca3_yoket(&p3_b);
	echo_parca1_yoket(&p1_b);
	printf("  [GEÇTİ] Kriter 6 : PRNG'siz görsel-yapısal hedefleme ve genelleme varsayımı yokluğu\n");
}

int main(void)
{
	test_kriter1_hatirlanan_yol();
	test_kriter2_kopus_ve_enkazdan_deneme();
	test_kriter3_determinist_kilitlenme_yok();
	test_kriter4_sinirsiz_dallanma_ve_karistirma();
	test_kriter5_turkce_bicim_ve_serbest_mod();
	test_kriter6_prng_ve_genelleme_yok();

	printf("echo Parça 3: tüm PRNG'siz ASan/UBSan doğrulama testleri başarıyla geçti.\n");
	return 0;
}
