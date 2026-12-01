/*
 * test_parca2.c — echo Parça 2 kapsamlı ASan + UBSan doğrulama testleri.
 *
 * Parça 1'in gerçek motoru ve tam çözünürlüklü algı paketleriyle beslenerek
 * tüm 5 Parça 2 işlemini ve kesin yasaklara uyumu doğrular.
 */
#define _POSIX_C_SOURCE 200809L

#include "../src/echo_parca2.h"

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
		uint8_t v = (((y / bant) % 2) == 0) ? 215u : 55u;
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
			uint8_t v = (((x / bant) % 2) == 0) ? 215u : 55u;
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

/* İşlem 1: İki ayrı akışı zaman çizgisinde hizalama + sıra dışı varış + sabit penceresiz süre */
static void test_zaman_hizalama_ve_sira_disi_varis(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare k0;
	echo_kare k1;
	echo_el_olayi el;
	echo_zaman taban = echo_zaman_simdi();
	echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
	echo_zaman z_el = zaman_yap(taban.makine_ns, 100000000ULL);        /* +100 ms */
	echo_zaman z_gozlem = zaman_yap(taban.makine_ns, 45100000000ULL);  /* +45.1 sn (45 sn sonra!) */
	const echo_algi_paketi *pkt0;
	const echo_algi_paketi *pkt1;
	const echo_zincir_halkasi *h_el;

	assert(echo_parca1_baslat(&p1, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&k0, 200, 160) == 0);
	assert(echo_kare_olustur(&k1, 200, 160) == 0);

	dikdortgen_boya(&k0, 0, 0, 200, 160, 30, 34, 40);
	dama_ciz(&k0, 16, 16, 48, 48, 8);
	assert(echo_kare_kopyala(&k1, &k0) == 0);
	dama_ciz(&k1, 90, 60, 48, 48, 8);

	/* İlk sahne Parça 1 -> Parça 2 */
	pkt0 = echo_parca1_kare_degerlendir(&p1, &k0, &z0);
	assert(pkt0 != NULL);
	assert(echo_parca2_gozlem_ekle(&p2, pkt0) != NULL);

	/* Parça 1'de eylem zamanı işlendi ama Parça 2'ye gözlem paketi El'den ÖNCE ulaşsın */
	assert(echo_el_satir_ayristir("BTN_DOWN L", &el) == 1);
	assert(echo_parca1_el_olayi_isle(&p1, &el, &z_el) == 0);
	pkt1 = echo_parca1_kare_degerlendir(&p1, &k1, &z_gozlem);
	assert(pkt1 != NULL);
	assert(echo_parca2_gozlem_ekle(&p2, pkt1) != NULL);

	/* Şimdi gecikmeli olarak El -> Sinaps -> ML sinyali ulaşsın */
	h_el = echo_parca2_el_hareketi_ekle(&p2, &el, &z_el);
	assert(h_el != NULL);

	/* Kronolojik sıra: [0]=ilk gözlem (0ns), [1]=El (+100ms), [2]=ikinci gözlem (+45.1sn) */
	assert(p2.zincir_sayisi == 1);
	assert(p2.zincirler[0].halka_sayisi == 3);
	assert(p2.zaman_cizgisi_sayisi == 3);
	assert(p2.zincirler[0].halkalar[0].tur == ECHO_HALKA_GOZLEM);
	assert(p2.zincirler[0].halkalar[1].tur == ECHO_HALKA_HAREKET);
	assert(p2.zincirler[0].halkalar[2].tur == ECHO_HALKA_GOZLEM);

	/* Küresel zaman çizgisi de Makine zamanına göre sıralı olmalı */
	assert(p2.zaman_cizgisi[0].zaman.makine_ns == z0.makine_ns);
	assert(p2.zaman_cizgisi[1].zaman.makine_ns == z_el.makine_ns);
	assert(p2.zaman_cizgisi[2].zaman.makine_ns == z_gozlem.makine_ns);

	/* 45 saniyelik ham süre hiçbir sabit zaman penceresine takılmadan halkanın üstünde olmalı */
	assert(p2.zincirler[0].halkalar[2].ilgili_hareket_var == 1);
	assert(p2.zincirler[0].halkalar[2].son_hareketten_gecen_ns == 45000000000ULL);
	assert(p2.zincirler[0].halkalar[2].onceki_halkadan_gecen_ns == 45000000000ULL);

	/* Sıra dışı varışta bile geriye dönük zenginleştirme hareket halkasına işlenmiş olmalı */
	assert(p2.zincirler[0].halkalar[1].zenginlestirme_sayisi == 1);
	assert(p2.zincirler[0].halkalar[1].zenginlestirmeler[0].eylemden_gecen_ns == 45000000000ULL);
	assert(p2.zincirler[0].halkalar[1].zenginlestirmeler[0].ilk_sahneye_gore_fark.yeni_beliren_yapi > 0);

	echo_kare_yoket(&k0);
	echo_kare_yoket(&k1);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/* İşlem 2: Sabit eşiksiz içerik eşleştirme (kesme çizgisi olmadan tüm geçmiş halkalar) */
static void test_sabit_esiksiz_icerik_eslestirme(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare k_dama;
	echo_kare k_yatay;
	echo_kare k_dikey;
	echo_kare k_dama2;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;
	const echo_zincir_halkasi *son;
	size_t i;

	assert(echo_parca1_baslat(&p1, 160, 120, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&k_dama, 160, 120) == 0);
	assert(echo_kare_olustur(&k_yatay, 160, 120) == 0);
	assert(echo_kare_olustur(&k_dikey, 160, 120) == 0);
	assert(echo_kare_olustur(&k_dama2, 160, 120) == 0);

	dikdortgen_boya(&k_dama, 0, 0, 160, 120, 30, 30, 30);
	dama_ciz(&k_dama, 20, 20, 64, 64, 8);
	yatay_serit_ciz(&k_yatay, 0, 0, 160, 120, 10);
	dikey_serit_ciz(&k_dikey, 0, 0, 160, 120, 10);
	assert(echo_kare_kopyala(&k_dama2, &k_dama) == 0);
	dama_ciz(&k_dama2, 96, 30, 48, 48, 8);

	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 0ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 10000000ULL);
		echo_zaman z3 = zaman_yap(taban.makine_ns, 20000000ULL);
		echo_zaman z4 = zaman_yap(taban.makine_ns, 30000000ULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &k_dama, &z1);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &k_yatay, &z2);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &k_dikey, &z3);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &k_dama2, &z4);
		son = echo_parca2_gozlem_ekle(&p2, pkt);
		assert(son != NULL);
	}

	/* Yapay kesme çizgisi yok: önceki TÜM 3 gözlem halkasıyla ham eşleştirme saklanmalı */
	assert(son->eslesme_sayisi == 3);
	for (i = 0; i < son->eslesme_sayisi; i++) {
		assert(son->eslesmeler[i].birlesik_ham_yakinlik >= 0.0);
		assert(son->eslesmeler[i].birlesik_ham_yakinlik <= 1.0);
	}
	/* Dama sahnesiyle (ilk gözlem) yapısal örtüşme var, yatay/dikey şeritlerle yok */
	assert(son->eslesmeler[0].genel_sahne_olcusu.icerik_ortustu == 1);
	assert(son->eslesmeler[1].genel_sahne_olcusu.icerik_ortustu == 0);
	assert(son->eslesmeler[2].genel_sahne_olcusu.icerik_ortustu == 0);

	echo_kare_yoket(&k_dama);
	echo_kare_yoket(&k_yatay);
	echo_kare_yoket(&k_dikey);
	echo_kare_yoket(&k_dama2);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/* İşlem 3 ve 4: Tam 1920x1200 çok adımlı deneyim zinciri + geriye dönük zenginleştirme */
static void test_cok_adimli_zincir_ve_geriye_donuk_zenginlestirme(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare taban_kare;
	echo_kare panel_kare;
	echo_el_olayi el;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;
	const echo_zincir_halkasi *hareket_h;
	const echo_zincir_halkasi *ref_h;

	/* Gerçek 1920x1200 tam çözünürlük (küçültme yok) */
	assert(echo_parca1_baslat(&p1, 1920, 1200, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&taban_kare, 1920, 1200) == 0);
	assert(echo_kare_olustur(&panel_kare, 1920, 1200) == 0);

	dikdortgen_boya(&taban_kare, 0, 0, 1920, 1200, 26, 30, 36);
	dama_ciz(&taban_kare, 60, 60, 96, 96, 12);
	assert(echo_kare_kopyala(&panel_kare, &taban_kare) == 0);
	dama_ciz(&panel_kare, 900, 520, 96, 96, 8);

	/* 1. İlk sahne */
	{
		echo_zaman z = zaman_yap(taban.makine_ns, 0ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &taban_kare, &z);
		assert(pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
	}
	/* 2. Sağ üst köşeye git */
	{
		echo_zaman z = zaman_yap(taban.makine_ns, 50000000ULL);
		assert(echo_el_satir_ayristir("MOVE_ABS 1870 30", &el) == 1);
		assert(echo_parca1_el_olayi_isle(&p1, &el, &z) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &el, &z) != NULL);
	}
	/* 3. Sağ üst köşeye tıkla */
	{
		echo_zaman z = zaman_yap(taban.makine_ns, 110000000ULL);
		assert(echo_el_satir_ayristir("BTN_DOWN L", &el) == 1);
		assert(echo_parca1_el_olayi_isle(&p1, &el, &z) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &el, &z) != NULL);
	}
	/* 4. Ekranın ortasında değişim (panel belirir) */
	{
		echo_zaman z = zaman_yap(taban.makine_ns, 640000000ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &panel_kare, &z);
		assert(pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
	}
	/* 5. Ardından ortadaki değişim kaybolur */
	{
		echo_zaman z = zaman_yap(taban.makine_ns, 2900000000ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &taban_kare, &z);
		assert(pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
	}

	/* Tüm adımlar TEK bir çok adımlı zincirde bağlanmış olmalı */
	assert(p2.zincir_sayisi == 1);
	assert(p2.zincirler[0].halka_sayisi == 5);
	assert(p2.zincirler[0].gozlem_sayisi == 3);
	assert(p2.zincirler[0].hareket_sayisi == 2);

	/* Geriye dönük zenginleştirme: hem hareket halkası (indis 2) hem referans sahne (indis 0) */
	ref_h = &p2.zincirler[0].halkalar[0];
	hareket_h = &p2.zincirler[0].halkalar[2];
	assert(hareket_h->tur == ECHO_HALKA_HAREKET);
	assert(hareket_h->zenginlestirme_sayisi == 2);
	assert(ref_h->tur == ECHO_HALKA_GOZLEM);
	assert(ref_h->zenginlestirme_sayisi == 2);

	/* İlk zenginleştirme: ortada yeni yapılar belirdi, arka plan sabit kaldı */
	assert(hareket_h->zenginlestirmeler[0].eylemden_gecen_ns == 530000000ULL);
	assert(hareket_h->zenginlestirmeler[0].ilk_sahneye_gore_fark.yeni_beliren_yapi > 0);
	assert(hareket_h->zenginlestirmeler[0].ilk_sahneye_gore_fark.sabit_kalan_yapi > 0);
	assert(hareket_h->zenginlestirmeler[0].referansa_gore_degisen_px == 96u * 96u);

	/* İkinci zenginleştirme: panel kayboldu, ilk sahneye geri döndü (önceki zenginleştirme silinmedi!) */
	assert(hareket_h->zenginlestirmeler[1].eylemden_gecen_ns == 2790000000ULL);
	assert(hareket_h->zenginlestirmeler[1].referansa_gore_degisen_px == 0ULL);
	assert(hareket_h->zenginlestirmeler[1].ilk_sahneye_gore_fark.yeni_beliren_yapi == 0);
	assert(hareket_h->zenginlestirmeler[1].ilk_sahneye_gore_fark.kaybolan_yapi == 0);

	echo_kare_yoket(&taban_kare);
	echo_kare_yoket(&panel_kare);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/* İşlem 5: Silmesiz ve unutmasız hatırlama, yakınlık sırası ve farklı bağlamda hatırlamama */
static void test_silmesiz_hatirlama_ve_hatirlamama(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare k_a;
	echo_kare k_a_panel;
	echo_kare k_a_kismi;
	echo_kare k_b;
	echo_kare k_yabanci;
	echo_el_olayi el_sol;
	echo_el_olayi el_tus;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;

	assert(echo_parca1_baslat(&p1, 200, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&k_a, 200, 160) == 0);
	assert(echo_kare_olustur(&k_a_panel, 200, 160) == 0);
	assert(echo_kare_olustur(&k_a_kismi, 200, 160) == 0);
	assert(echo_kare_olustur(&k_b, 200, 160) == 0);
	assert(echo_kare_olustur(&k_yabanci, 200, 160) == 0);

	dikdortgen_boya(&k_a, 0, 0, 200, 160, 25, 30, 35);
	dama_ciz(&k_a, 12, 12, 48, 48, 8);

	assert(echo_kare_kopyala(&k_a_panel, &k_a) == 0);
	dama_ciz(&k_a_panel, 80, 56, 48, 48, 8);

	/* Kısmi örtüşmeli sahne: farklı parlaklık ama ortak köşe deseni */
	dikdortgen_boya(&k_a_kismi, 0, 0, 200, 160, 90, 95, 100);
	dama_ciz(&k_a_kismi, 12, 12, 48, 48, 8);

	/* Tamamen ayrı bağlam: yatay şeritler */
	yatay_serit_ciz(&k_b, 0, 0, 200, 160, 10);

	/* Yabancı bağlam: düz renkli yüzey */
	dikdortgen_boya(&k_yabanci, 0, 0, 200, 160, 160, 120, 70);

	assert(echo_el_satir_ayristir("BTN_DOWN L", &el_sol) == 1);
	assert(echo_el_satir_ayristir("KEY_DOWN 28", &el_tus) == 1);

	/* Zincir #1: Tam eşleşecek hedef bağlam (k_a + BTN_DOWN L + k_a_panel) */
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 0ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 10000000ULL);
		echo_zaman z3 = zaman_yap(taban.makine_ns, 20000000ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_a, &z1);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &el_sol, &z2) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &el_sol, &z2) != NULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_a_panel, &z3);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
	}

	/* Zincir #2: Kısmi örtüşen geçmiş zincir */
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 100000000ULL);
		assert(echo_parca2_yeni_zincir_baslat(&p2, "Kısmi ortak bağlam", &z1) == 0);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_a_kismi, &z1);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
	}

	/* Zincir #3: Bambaşka bağlam (yatay şerit + klavye) */
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 200000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 210000000ULL);
		assert(echo_parca2_yeni_zincir_baslat(&p2, "Yatay şerit bağlamı", &z1) == 0);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_b, &z1);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &el_tus, &z2) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &el_tus, &z2) != NULL);
	}

	/* Sorgu 1 (HATIRLAMA + YAKINLIK SIRASI): k_a + BTN_DOWN L + k_a_panel */
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 300000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 310000000ULL);
		echo_zaman z3 = zaman_yap(taban.makine_ns, 320000000ULL);
		assert(echo_parca2_yeni_zincir_baslat(&p2, "Hatırlama sorgusu", &z1) == 0);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_a, &z1);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &el_sol, &z2) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &el_sol, &z2) != NULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_a_panel, &z3);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

		/* Zincir #1 kesinlikle en üst sırada uyanmalı; Zincir #3 (yatay şerit) uyanmamalı */
		assert(p2.son_hatirlama.uyanan_sayisi >= 1);
		assert(p2.son_hatirlama.uyananlar[0].zincir_no == 1ULL);
		assert(p2.son_hatirlama.uyananlar[0].hareket_ortusmesi_var == 1);
		if (p2.son_hatirlama.uyanan_sayisi >= 2) {
			assert(p2.son_hatirlama.uyananlar[0].ham_yakinlik_derecesi >=
			       p2.son_hatirlama.uyananlar[1].ham_yakinlik_derecesi);
		}
		{
			size_t i;
			for (i = 0; i < p2.son_hatirlama.uyanan_sayisi; i++) {
				assert(p2.son_hatirlama.uyananlar[i].zincir_no != 3ULL);
			}
		}
	}

	/* Sorgu 2 (HATIRLAMAMA): tamamen yabancı düz sahne -> zorla eşleştirme YOK */
	{
		echo_zaman z1 = zaman_yap(taban.makine_ns, 400000000ULL);
		assert(echo_parca2_yeni_zincir_baslat(&p2, "Yabancı bağlam", &z1) == 0);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_yabanci, &z1);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

		assert(p2.son_hatirlama.uyanan_sayisi == 0);
		/* Hiçbir geçmiş zincir silinmedi: 5 zincir eksiksiz ağda durur */
		assert(p2.zincir_sayisi == 5);
	}

	echo_kare_yoket(&k_a);
	echo_kare_yoket(&k_a_panel);
	echo_kare_yoket(&k_a_kismi);
	echo_kare_yoket(&k_b);
	echo_kare_yoket(&k_yabanci);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

static void ornek_olay_kancasi(void *baglam,
			       const echo_zincir_halkasi *son_halka,
			       const echo_hatirlama_sonucu *uyananlar)
{
	int *sayac = (int *)baglam;
	assert(son_halka != NULL);
	assert(uyananlar != NULL);
	(*sayac)++;
}

/* Budamasız dinamik büyüme, açık uçlu serbest mod ve Türkçe çıktı denetimi */
static void test_budamasiz_buyume_serbest_mod_ve_turkce_cikti(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare k;
	echo_el_olayi el;
	echo_zaman taban = echo_zaman_simdi();
	int kanca_sayaci = 0;
	int i;
	FILE *gecici;
	char metin[32768];
	size_t okunan;

	assert(echo_parca1_baslat(&p1, 64, 64, ECHO_AKIS_SERBEST) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_SERBEST) == 0);
	echo_parca2_olay_kancasi_tak(&p2, ornek_olay_kancasi, &kanca_sayaci);
	assert(echo_kare_olustur(&k, 64, 64) == 0);
	dikdortgen_boya(&k, 0, 0, 64, 64, 20, 24, 28);
	dama_ciz(&k, 8, 8, 32, 32, 8);
	assert(echo_el_satir_ayristir("MOVE_REL 4 -2", &el) == 1);

	/* 140 olay ekle: hiçbiri silinmemeli veya budanmamalı */
	for (i = 0; i < 70; i++) {
		echo_zaman z_g = zaman_yap(taban.makine_ns, (uint64_t)(i * 2) * 1000000ULL);
		echo_zaman z_e = zaman_yap(taban.makine_ns, (uint64_t)(i * 2 + 1) * 1000000ULL);
		const echo_algi_paketi *pkt = echo_parca1_kare_degerlendir(&p1, &k, &z_g);
		assert(pkt != NULL);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(echo_parca2_el_hareketi_ekle(&p2, &el, &z_e) != NULL);
	}

	assert(p2.zaman_cizgisi_sayisi == 140);
	assert(p2.zincirler[0].halka_sayisi == 140);
	assert(kanca_sayaci == 140);

	/* Arı Türkçe çıktı ve kesin yasak denetimi */
	gecici = tmpfile();
	assert(gecici != NULL);
	echo_parca2_durum_yazdir(&p2, gecici);
	rewind(gecici);
	okunan = fread(metin, 1, sizeof(metin) - 1, gecici);
	metin[okunan] = '\0';
	fclose(gecici);

	assert(strstr(metin, "Makine zamanı:") != NULL);
	assert(strstr(metin, "İnsan zamanı:") != NULL);
	assert(strstr(metin, "Canlı zincir ağı") != NULL);
	assert(strstr(metin, "Şu an uyanan zincirler") != NULL);
	assert(strstr(metin, "Son halka olayı:") != NULL);
	assert(strstr(metin, "Serbest mod") != NULL);

	/* Kullanıcıya görünen çıktıda yasaklı ifade veya alt çizgili alan bulunmamalı */
	assert(strchr(metin, '_') == NULL);
	assert(strstr(metin, "öğrendi") == NULL);
	assert(strstr(metin, "başarısız") == NULL);
	assert(strstr(metin, "00Z") == NULL);

	echo_kare_yoket(&k);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/* Kriter 1: Hareketten 1 kare sonra da 50 kare sonra da tepkinin kaçırılmaması */
static void test_bir_kare_ve_elli_kare_sonra_tepki(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare taban_kare;
	echo_kare tepki_kare;
	echo_el_olayi el;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;
	const echo_zincir_halkasi *h_bir_kare;
	const echo_zincir_halkasi *h_elli_kare;
	int kare_no;

	assert(echo_parca1_baslat(&p1, 160, 120, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&taban_kare, 160, 120) == 0);
	assert(echo_kare_olustur(&tepki_kare, 160, 120) == 0);

	dikdortgen_boya(&taban_kare, 0, 0, 160, 120, 30, 32, 36);
	dama_ciz(&taban_kare, 12, 12, 40, 40, 8);
	assert(echo_kare_kopyala(&tepki_kare, &taban_kare) == 0);
	dama_ciz(&tepki_kare, 84, 48, 40, 40, 8);
	assert(echo_el_satir_ayristir("BTN_DOWN L", &el) == 1);

	/* Deneme A: Hareketten hemen 1 kare sonra (+16 ms) tepki */
	{
		echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
		echo_zaman z_el = zaman_yap(taban.makine_ns, 10000000ULL);
		echo_zaman z_t1 = zaman_yap(taban.makine_ns, 26000000ULL); /* +16 ms */

		pkt = echo_parca1_kare_degerlendir(&p1, &taban_kare, &z0);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &el, &z_el) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &el, &z_el) != NULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &tepki_kare, &z_t1);
		h_bir_kare = echo_parca2_gozlem_ekle(&p2, pkt);
		assert(h_bir_kare != NULL);
		assert(h_bir_kare->ilgili_hareket_var == 1);
		assert(h_bir_kare->son_hareketten_gecen_ns == 16000000ULL);
		assert(p2.zincirler[0].halkalar[1].zenginlestirme_sayisi == 1);
	}

	/* Deneme B: Hareketten sonra 49 durgun kare geçip 50. karede (+8.5 sn) tepki */
	{
		echo_zaman z_bas = zaman_yap(taban.makine_ns, 1000000000ULL);
		echo_zaman z_el = zaman_yap(taban.makine_ns, 1100000000ULL);

		assert(echo_parca2_yeni_zincir_baslat(&p2, "50 kare gecikmeli tepki", &z_bas) == 0);
		pkt = echo_parca1_kare_degerlendir(&p1, &taban_kare, &z_bas);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &el, &z_el) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &el, &z_el) != NULL);

		for (kare_no = 1; kare_no <= 49; kare_no++) {
			echo_zaman z_ara = zaman_yap(taban.makine_ns,
				1100000000ULL + (uint64_t)kare_no * 170000000ULL);
			pkt = echo_parca1_kare_degerlendir(&p1, &taban_kare, &z_ara);
			assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		}

		/* 50. karede gerçek görsel değişim gelir (+8.5 sn = 8500000000 ns sonra) */
		{
			echo_zaman z_50 = zaman_yap(taban.makine_ns, 1100000000ULL + 8500000000ULL);
			pkt = echo_parca1_kare_degerlendir(&p1, &tepki_kare, &z_50);
			h_elli_kare = echo_parca2_gozlem_ekle(&p2, pkt);
			assert(h_elli_kare != NULL);
			assert(h_elli_kare->ilgili_hareket_var == 1);
			assert(h_elli_kare->son_hareketten_gecen_ns == 8500000000ULL);
			assert(p2.zincir_sayisi == 2);
			assert(p2.zincirler[1].halka_sayisi == 52);
			assert(p2.zincirler[1].halkalar[1].zenginlestirme_sayisi == 50);
			assert(p2.zincirler[1].halkalar[1].zenginlestirmeler[49].eylemden_gecen_ns == 8500000000ULL);
			assert(p2.zincirler[1].halkalar[1].zenginlestirmeler[49].ilk_sahneye_gore_fark.yeni_beliren_yapi > 0);
		}
	}

	echo_kare_yoket(&taban_kare);
	echo_kare_yoket(&tepki_kare);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/* Kriter 2: Aynı başlangıç sahnesinde iki farklı hareketin ayrışması (Evet / Hayır) */
static void test_ayni_sahnede_evet_hayir_ayrismasi(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare s0;
	echo_kare s_evet;
	echo_kare s_hayir;
	echo_el_olayi evet_konum;
	echo_el_olayi hayir_konum;
	echo_el_olayi sol_tik;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;

	assert(echo_parca1_baslat(&p1, 240, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&s0, 240, 160) == 0);
	assert(echo_kare_olustur(&s_evet, 240, 160) == 0);
	assert(echo_kare_olustur(&s_hayir, 240, 160) == 0);

	/* Ortak başlangıç sahnesi: Evet (sol) ve Hayır (sağ) diyalog çerçevesi */
	dikdortgen_boya(&s0, 0, 0, 240, 160, 28, 32, 38);
	dama_ciz(&s0, 16, 16, 48, 32, 8);

	/* Evet sonucu: sol alt bölgede dama dokulu onay kutusu */
	assert(echo_kare_kopyala(&s_evet, &s0) == 0);
	dama_ciz(&s_evet, 24, 88, 64, 48, 8);

	/* Hayır sonucu: sağ alt bölgede yatay şeritli iptal uyarısı */
	assert(echo_kare_kopyala(&s_hayir, &s0) == 0);
	yatay_serit_ciz(&s_hayir, 140, 88, 64, 48, 6);

	assert(echo_el_satir_ayristir("MOVE_ABS 50 100", &evet_konum) == 1);
	assert(echo_el_satir_ayristir("MOVE_ABS 180 100", &hayir_konum) == 1);
	assert(echo_el_satir_ayristir("BTN_DOWN L", &sol_tik) == 1);

	/* 1. Dal (Evet): S0 -> MOVE_ABS 50 100 -> BTN_DOWN L -> S_evet -> S0'a dönüş */
	{
		echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
		echo_zaman z1 = zaman_yap(taban.makine_ns, 100000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 140000000ULL);
		echo_zaman z3 = zaman_yap(taban.makine_ns, 420000000ULL);
		echo_zaman z4 = zaman_yap(taban.makine_ns, 900000000ULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &s0, &z0);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

		assert(echo_parca1_el_olayi_isle(&p1, &evet_konum, &z1) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &evet_konum, &z1) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &sol_tik, &z2) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &sol_tik, &z2) != NULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &s_evet, &z3);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &s0, &z4);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
	}
	assert(p2.zincir_sayisi == 1);

	/*
	 * 2. Dal (Hayır): Dışarıdan yeni zincir çağrılmadan aynı S0 sahnesinde
	 * farklı hareket (MOVE_ABS 180 100 + BTN_DOWN L) -> S_hayir!
	 * Otomatik olarak Zincir #2 olarak ayrışmalı, Zincir #1 ile karışmamalı.
	 */
	{
		echo_zaman z5 = zaman_yap(taban.makine_ns, 1200000000ULL);
		echo_zaman z6 = zaman_yap(taban.makine_ns, 1250000000ULL);
		echo_zaman z7 = zaman_yap(taban.makine_ns, 1600000000ULL);

		assert(echo_parca1_el_olayi_isle(&p1, &hayir_konum, &z5) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &hayir_konum, &z5) != NULL);
		assert(echo_parca1_el_olayi_isle(&p1, &sol_tik, &z6) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &sol_tik, &z6) != NULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &s_hayir, &z7);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
	}

	/* İki ayrı zincir kurulmuş, sahte kopya halka üretilmemiş ve hareketler karışmamış olmalı */
	assert(p2.zincir_sayisi == 2);
	assert(p2.zaman_cizgisi_sayisi == 8);
	assert(p2.zincirler[0].halkalar[1].hareket.a == 50);
	assert(p2.zincirler[1].halkalar[0].hareket.a == 180);

	/* Aynı S0'da tekrar Evet hareketi geldiğinde yalnızca Zincir #1 (Evet) uyanmalı */
	{
		echo_zaman z8 = zaman_yap(taban.makine_ns, 2000000000ULL);
		echo_zaman z9 = zaman_yap(taban.makine_ns, 2050000000ULL);
		echo_zaman z10 = zaman_yap(taban.makine_ns, 2100000000ULL);

		assert(echo_parca2_yeni_zincir_baslat(&p2, "Evet hatırlama sorgusu", &z8) == 0);
		pkt = echo_parca1_kare_degerlendir(&p1, &s0, &z8);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(echo_parca2_el_hareketi_ekle(&p2, &evet_konum, &z9) != NULL);
		assert(echo_parca2_el_hareketi_ekle(&p2, &sol_tik, &z10) != NULL);

		assert(p2.son_hatirlama.uyanan_sayisi == 1);
		assert(p2.son_hatirlama.uyananlar[0].zincir_no == 1ULL);
	}

	/* Aynı S0'da tekrar Hayır hareketi geldiğinde yalnızca Zincir #2 (Hayır) uyanmalı */
	{
		echo_zaman z11 = zaman_yap(taban.makine_ns, 3000000000ULL);
		echo_zaman z12 = zaman_yap(taban.makine_ns, 3050000000ULL);
		echo_zaman z13 = zaman_yap(taban.makine_ns, 3100000000ULL);

		assert(echo_parca2_yeni_zincir_baslat(&p2, "Hayır hatırlama sorgusu", &z11) == 0);
		pkt = echo_parca1_kare_degerlendir(&p1, &s0, &z11);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(echo_parca2_el_hareketi_ekle(&p2, &hayir_konum, &z12) != NULL);
		assert(echo_parca2_el_hareketi_ekle(&p2, &sol_tik, &z13) != NULL);

		assert(p2.son_hatirlama.uyanan_sayisi == 1);
		assert(p2.son_hatirlama.uyananlar[0].zincir_no == 2ULL);
	}

	echo_kare_yoket(&s0);
	echo_kare_yoket(&s_evet);
	echo_kare_yoket(&s_hayir);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/* Kriter 5 (sıfır silme): Çok sayıda zincir ve halka eklenince hiçbir eski kayıt silinmez */
static void test_coklu_zincir_sifir_silme(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare k;
	echo_el_olayi el;
	echo_zaman taban = echo_zaman_simdi();
	int zi;
	int hi;
	uint64_t sayac = 0ULL;

	assert(echo_parca1_baslat(&p1, 64, 64, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&k, 64, 64) == 0);
	dikdortgen_boya(&k, 0, 0, 64, 64, 30, 34, 38);
	dama_ciz(&k, 8, 8, 32, 32, 8);
	assert(echo_el_satir_ayristir("KEY_DOWN 30", &el) == 1);

	/* 12 ayrı zincir, her birinde 20 halka = 240 halka */
	for (zi = 0; zi < 12; zi++) {
		echo_zaman zb = zaman_yap(taban.makine_ns, sayac * 1000000ULL);
		assert(echo_parca2_yeni_zincir_baslat(&p2, "Sıfır silme testi zinciri", &zb) == 0);
		for (hi = 0; hi < 10; hi++) {
			echo_zaman zg = zaman_yap(taban.makine_ns, (sayac++) * 1000000ULL);
			echo_zaman ze = zaman_yap(taban.makine_ns, (sayac++) * 1000000ULL);
			const echo_algi_paketi *pkt = echo_parca1_kare_degerlendir(&p1, &k, &zg);
			assert(pkt != NULL);
			assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
			assert(echo_parca2_el_hareketi_ekle(&p2, &el, &ze) != NULL);
		}
	}

	assert(p2.zincir_sayisi == 12);
	assert(p2.zaman_cizgisi_sayisi == 240);
	assert(p2.zincirler[0].zincir_no == 1ULL);
	assert(p2.zincirler[0].halka_sayisi == 20);
	assert(p2.zincirler[11].zincir_no == 12ULL);
	assert(p2.zincirler[11].halka_sayisi == 20);

	echo_kare_yoket(&k);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/*
 * Kriter 2c: Eşit parlaklık, eşit kenar enerjisi ve eşit kontrasta sahip fakat
 * 90 derece farklı yönlü (yatay vs dikey şerit) değişen parçaların aynı gözlemde
 * önbellek çarpışması olmadan tam doğrulukla ayrıştığını doğrular.
 */
static void test_yon_farkli_ozdes_enerjili_parca_ayrimi(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare bos;
	echo_kare gecmis_yatay;
	echo_kare yeni_iki_parca;
	echo_zaman taban = echo_zaman_simdi();
	echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
	echo_zaman z1 = zaman_yap(taban.makine_ns, 10000000ULL);
	echo_zaman z2 = zaman_yap(taban.makine_ns, 20000000ULL);
	echo_zaman z3 = zaman_yap(taban.makine_ns, 30000000ULL);
	const echo_algi_paketi *pkt;
	const echo_zincir_halkasi *h_yeni;
	size_t ei;
	int yatay_eslesme_bulundu = 0;

	assert(echo_parca1_baslat(&p1, 96, 64, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&bos, 96, 64) == 0);
	assert(echo_kare_olustur(&gecmis_yatay, 96, 64) == 0);
	assert(echo_kare_olustur(&yeni_iki_parca, 96, 64) == 0);

	dikdortgen_boya(&bos, 0, 0, 96, 64, 20, 20, 20);
	dikdortgen_boya(&gecmis_yatay, 0, 0, 96, 64, 20, 20, 20);
	yatay_serit_ciz(&gecmis_yatay, 8, 8, 24, 24, 4);

	/* Yeni karede: 1. parça dikey şerit, 2. parça geçmişle özdeş yatay şerit */
	dikdortgen_boya(&yeni_iki_parca, 0, 0, 96, 64, 20, 20, 20);
	dikey_serit_ciz(&yeni_iki_parca, 8, 8, 24, 24, 4);
	yatay_serit_ciz(&yeni_iki_parca, 56, 8, 24, 24, 4);

	/* 1. Boş sahne -> 2. Yalnızca yatay şerit belirdi */
	pkt = echo_parca1_kare_degerlendir(&p1, &bos, &z0);
	assert(pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

	pkt = echo_parca1_kare_degerlendir(&p1, &gecmis_yatay, &z1);
	assert(pkt != NULL && pkt->degisen_parca_sayisi == 1);
	assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

	/* 3. Tekrar boş sahne -> 4. Aynı karede önce dikey, sonra yatay şerit */
	pkt = echo_parca1_kare_degerlendir(&p1, &bos, &z2);
	assert(pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

	pkt = echo_parca1_kare_degerlendir(&p1, &yeni_iki_parca, &z3);
	assert(pkt != NULL && pkt->degisen_parca_sayisi == 2);
	h_yeni = echo_parca2_gozlem_ekle(&p2, pkt);
	assert(h_yeni != NULL);

	/* Halka #2 (geçmiş yatay şerit) ile 2. parçanın (yatay şerit) tam 1.0 örtüşmesi yakalanmalı */
	for (ei = 0; ei < h_yeni->eslesme_sayisi; ei++) {
		const echo_halka_eslesme *es = &h_yeni->eslesmeler[ei];
		if (es->gecmis_halka_no == 2ULL) {
			assert(es->parca_karsilastirildi == 1);
			assert(es->en_yakin_parca_olcusu.icerik_ortustu == 1);
			assert(es->en_yakin_parca_olcusu.ham_yakinlik_derecesi > 0.999);
			assert(es->en_yakin_parca_olcusu.ham_fark.yon_benzerligi > 0.999);
			/* 1. parça (dikey) örtüşmediği için ortalama 1.0'dan kesinlikle düşük olmalı */
			assert(es->tum_parcalar_ortalama_yakinlik < 0.99);
			yatay_eslesme_bulundu = 1;
		}
	}
	assert(yatay_eslesme_bulundu == 1);

	echo_kare_yoket(&yeni_iki_parca);
	echo_kare_yoket(&gecmis_yatay);
	echo_kare_yoket(&bos);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/*
 * Düzeltme 1 regresyon testi: Araya farklı bir sahne/olay girmeden aynı ekranın
 * 90 ms önceki kendi karesini (veya ufak yerel hover + bağıl fare kaymasını)
 * "eski an" diye çağırmadığını doğrular.
 */
static void test_araya_olay_girmeden_kendi_karesini_cagirmama(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare sahne_a;
	echo_kare sahne_a_ufak;
	echo_el_olayi kay;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;

	assert(echo_parca1_baslat(&p1, 240, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&sahne_a, 240, 160) == 0);
	assert(echo_kare_olustur(&sahne_a_ufak, 240, 160) == 0);

	dikdortgen_boya(&sahne_a, 0, 0, 240, 160, 24, 28, 34);
	dama_ciz(&sahne_a, 16, 16, 96, 96, 8);
	dama_ciz(&sahne_a, 128, 24, 80, 80, 8);

	/* Aynı sahnede sadece küçük bir yerel hover değişimi */
	assert(echo_kare_kopyala(&sahne_a_ufak, &sahne_a) == 0);
	dikdortgen_boya(&sahne_a_ufak, 212, 132, 12, 12, 220, 190, 40);
	assert(echo_el_satir_ayristir("MOVE_REL 16 -16", &kay) == 1);

	{
		echo_zaman z0 = zaman_yap(taban.makine_ns, 0ULL);
		echo_zaman z1 = zaman_yap(taban.makine_ns, 50000000ULL);
		echo_zaman z2 = zaman_yap(taban.makine_ns, 90000000ULL);
		echo_zaman z3 = zaman_yap(taban.makine_ns, 140000000ULL);
		echo_zaman z4 = zaman_yap(taban.makine_ns, 180000000ULL);
		echo_zaman z5 = zaman_yap(taban.makine_ns, 270000000ULL);

		pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a, &z0);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(p2.son_hatirlama.uyanan_sayisi == 0);

		assert(echo_parca1_el_olayi_isle(&p1, &kay, &z1) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &kay, &z1) != NULL);
		assert(p2.son_hatirlama.uyanan_sayisi == 0);

		pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a_ufak, &z2);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(p2.son_hatirlama.uyanan_sayisi == 0);

		pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a, &z3);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(p2.son_hatirlama.uyanan_sayisi == 0);

		/* Yeni hareket (zincir bölünse bile arada farklı sahne yok!) */
		assert(echo_parca1_el_olayi_isle(&p1, &kay, &z4) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &kay, &z4) != NULL);
		assert(p2.son_hatirlama.uyanan_sayisi == 0);

		/* 90 ms sonra yine aynı A karesi: asla 90 ms önceki kendi karesini çağırmamalı */
		pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a, &z5);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		assert(p2.son_hatirlama.uyanan_sayisi == 0);
	}

	echo_kare_yoket(&sahne_a_ufak);
	echo_kare_yoket(&sahne_a);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

/*
 * Düzeltme 1 + Düzeltme 2 uçtan uca A -> B -> C -> A testi:
 *   - A1 anında sağ taraf boş
 *   - B1 anında (A üstünde açılan pencere/değişim) sağ taraf boş
 *   - C1 anında (bambaşka pencere) sağ taraf boş
 *   - Tekrar A'ya (A2) dönüldüğünde eski A uyanır ve devamındaki hareket + B
 *     zaman çizgisinde kesintisiz bulunur.
 */
static void test_a_b_c_a_gecmis_ani_ve_sonrasi(void)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare k_a;
	echo_kare k_b;
	echo_kare k_c;
	echo_el_olayi har_ab;
	echo_el_olayi har_bc;
	echo_el_olayi har_ca;
	echo_zaman taban = echo_zaman_simdi();
	const echo_algi_paketi *pkt;
	const echo_zincir_halkasi *h_a1;
	const echo_zincir_halkasi *h_har_ab;
	const echo_zincir_halkasi *h_b1;
	uint64_t h_a1_no;
	uint64_t h_har_ab_no;
	uint64_t h_b1_no;

	assert(echo_parca1_baslat(&p1, 240, 160, ECHO_AKIS_STANDART) == 0);
	assert(echo_parca2_baslat(&p2, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&k_a, 240, 160) == 0);
	assert(echo_kare_olustur(&k_b, 240, 160) == 0);
	assert(echo_kare_olustur(&k_c, 240, 160) == 0);

	/* A: Koyu ekran + sol üst ve orta dama dokusu */
	dikdortgen_boya(&k_a, 0, 0, 240, 160, 22, 26, 32);
	dama_ciz(&k_a, 16, 16, 80, 80, 8);
	dama_ciz(&k_a, 120, 24, 64, 64, 8);

	/* B: A'nın üstünde sağ altta yeni açılan menü/pencere */
	assert(echo_kare_kopyala(&k_b, &k_a) == 0);
	yatay_serit_ciz(&k_b, 144, 96, 80, 56, 6);

	/* C: Bambaşka bir pencere (tüm ekran farklı dikey şerit yapısı) */
	dikey_serit_ciz(&k_c, 0, 0, 240, 160, 10);

	assert(echo_el_satir_ayristir("BTN_DOWN L", &har_ab) == 1);
	assert(echo_el_satir_ayristir("KEY_DOWN 15", &har_bc) == 1);
	assert(echo_el_satir_ayristir("KEY_DOWN 15", &har_ca) == 1);

	/* 1. A ekranı */
	{
		echo_zaman z = zaman_yap(taban.makine_ns, 0ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_a, &z);
		h_a1 = echo_parca2_gozlem_ekle(&p2, pkt);
		assert(h_a1 != NULL);
		h_a1_no = h_a1->halka_no;
		assert(p2.son_hatirlama.uyanan_sayisi == 0);
	}
	/* 2. A -> B geçişi */
	{
		echo_zaman z_el = zaman_yap(taban.makine_ns, 2000000000ULL);
		echo_zaman z_b = zaman_yap(taban.makine_ns, 2300000000ULL);
		assert(echo_parca1_el_olayi_isle(&p1, &har_ab, &z_el) == 0);
		h_har_ab = echo_parca2_el_hareketi_ekle(&p2, &har_ab, &z_el);
		assert(h_har_ab != NULL);
		h_har_ab_no = h_har_ab->halka_no;
		pkt = echo_parca1_kare_degerlendir(&p1, &k_b, &z_b);
		h_b1 = echo_parca2_gozlem_ekle(&p2, pkt);
		assert(h_b1 != NULL);
		h_b1_no = h_b1->halka_no;
		assert(p2.son_hatirlama.uyanan_sayisi == 0);
	}
	/* 3. B -> C (bambaşka pencere) */
	{
		echo_zaman z_el = zaman_yap(taban.makine_ns, 5000000000ULL);
		echo_zaman z_c = zaman_yap(taban.makine_ns, 5300000000ULL);
		assert(echo_parca1_el_olayi_isle(&p1, &har_bc, &z_el) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &har_bc, &z_el) != NULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_c, &z_c);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);
		/* C yabancı bir pencere: zorla A veya B ile eşleştirilmemeli */
		assert(p2.son_hatirlama.uyanan_sayisi == 0);
	}
	/* 4. C -> tekrar A: eski A uyanmalı, devamındaki hareket (har_ab) ve B görünmeli! */
	{
		echo_zaman z_el = zaman_yap(taban.makine_ns, 9000000000ULL);
		echo_zaman z_a2 = zaman_yap(taban.makine_ns, 9300000000ULL);
		size_t ti;
		int har_ab_bulundu = 0;
		int b1_bulundu = 0;

		assert(echo_parca1_el_olayi_isle(&p1, &har_ca, &z_el) == 0);
		assert(echo_parca2_el_hareketi_ekle(&p2, &har_ca, &z_el) != NULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &k_a, &z_a2);
		assert(echo_parca2_gozlem_ekle(&p2, pkt) != NULL);

		assert(p2.son_hatirlama.uyanan_sayisi >= 1);
		assert(p2.son_hatirlama.uyananlar[0].en_yakin_halka_no == h_a1_no);

		/* Zaman çizgisinde eski A'nın hemen ardından har_ab ve B gelmeli */
		for (ti = 0; ti < p2.zaman_cizgisi_sayisi; ti++) {
			if (p2.zaman_cizgisi[ti].halka_no == h_a1_no) {
				size_t j;
				for (j = ti + 1; j < p2.zaman_cizgisi_sayisi; j++) {
					if (p2.zaman_cizgisi[j].halka_no == h_har_ab_no) {
						har_ab_bulundu = 1;
					} else if (p2.zaman_cizgisi[j].halka_no == h_b1_no) {
						b1_bulundu = 1;
						break;
					}
				}
				break;
			}
		}
		assert(har_ab_bulundu == 1);
		assert(b1_bulundu == 1);
	}

	echo_kare_yoket(&k_c);
	echo_kare_yoket(&k_b);
	echo_kare_yoket(&k_a);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

int main(void)
{
	test_zaman_hizalama_ve_sira_disi_varis();
	printf("  [GEÇTİ] Kriter 1a: Ayrı akışların Makine zamanı ile kronolojik ve sıra dışı hizalanması\n");
	test_bir_kare_ve_elli_kare_sonra_tepki();
	printf("  [GEÇTİ] Kriter 1b: 1 kare (+16 ms) ve 50 kare (+8.5 sn) gecikmeli tepki doğrulaması\n");
	test_ayni_sahnede_evet_hayir_ayrismasi();
	printf("  [GEÇTİ] Kriter 2 : Aynı sahnede iki farklı hareketin ayrışması (Evet / Hayır testi)\n");
	test_sabit_esiksiz_icerik_eslestirme();
	printf("  [GEÇTİ] Kriter 2b: Sabit eşiksiz içerik eşleştirme (kesmesiz tüm geçmiş halkalar)\n");
	test_yon_farkli_ozdes_enerjili_parca_ayrimi();
	printf("  [GEÇTİ] Kriter 2c: Yön-farklı özdeş-enerjili parça önbellek ayrımı doğrulaması\n");
	test_cok_adimli_zincir_ve_geriye_donuk_zenginlestirme();
	printf("  [GEÇTİ] Kriter 3-4: 1920x1200 çok adımlı zincir (köşe tık -> ortada değişim -> kaybolma) ve geriye dönük zenginleştirme\n");
	test_silmesiz_hatirlama_ve_hatirlamama();
	printf("  [GEÇTİ] Kriter 5a: Silmesiz hatırlama (1. sırada uyanma) ve yabancı sahnede hatırlamama\n");
	test_coklu_zincir_sifir_silme();
	printf("  [GEÇTİ] Kriter 5b: Çoklu zincir/halka (12 zincir, 240 halka) sıfır silme doğrulaması\n");
	test_budamasiz_buyume_serbest_mod_ve_turkce_cikti();
	printf("  [GEÇTİ] Kriter 6 : Açık uçlu serbest mod, budamasız büyüme ve arı Türkçe çıktı denetimi\n");
	test_araya_olay_girmeden_kendi_karesini_cagirmama();
	printf("  [GEÇTİ] Kriter 7a: Araya farklı sahne/olay girmeden 90 ms önceki anlık kendi karesini çağırmama\n");
	test_a_b_c_a_gecmis_ani_ve_sonrasi();
	printf("  [GEÇTİ] Kriter 7b: Tek akışta A -> B -> C -> A gerçek geçmiş anı ve sonrası doğrulaması\n");
	printf("echo Parça 2: tüm ASan/UBSan doğrulama testleri başarıyla geçti.\n");
	return 0;
}
