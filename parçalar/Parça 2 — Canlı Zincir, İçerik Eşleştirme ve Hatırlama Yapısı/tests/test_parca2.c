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

	/* Şimdi gecikmeli olarak El -> Sinaps -> Parça 2 sinyali ulaşsın */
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

/* Budamasız dinamik büyüme (maxlen yok), açık uçlu serbest mod ve Türkçe çıktı denetimi */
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

	/* Yasaklı ifadeler kullanıcı çıktısında kesinlikle bulunmamalı */
	assert(strstr(metin, "snapshot_id") == NULL);
	assert(strstr(metin, "öğrendi") == NULL);
	assert(strstr(metin, "başarısız") == NULL);
	assert(strstr(metin, "reward") == NULL);
	assert(strstr(metin, "00Z") == NULL);

	echo_kare_yoket(&k);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
}

int main(void)
{
	test_zaman_hizalama_ve_sira_disi_varis();
	test_sabit_esiksiz_icerik_eslestirme();
	test_cok_adimli_zincir_ve_geriye_donuk_zenginlestirme();
	test_silmesiz_hatirlama_ve_hatirlamama();
	test_budamasiz_buyume_serbest_mod_ve_turkce_cikti();
	printf("echo Parça 2: tüm ASan/UBSan doğrulama testleri başarıyla geçti.\n");
	return 0;
}
