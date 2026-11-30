/*
 * echo_test_zincir.c — Parça 2 zorunlu doğrulama modu (--test-zincir).
 *
 * Parça 1'in gerçek tam çözünürlüklü algı çıktıları (echo_parca1_motor) ve
 * El'den ayrı gelen ham hareket sinyalleri ile Parça 2'nin 5 işlemini
 * tek tek canlı olarak çalıştırır ve doğrular:
 *   1. İki ayrı ham akışı Makine zamanı ile aynı zaman çizgisinde hizalama
 *   2. Sabit eşiksiz içerik eşleştirme (echo_icerik_karsilastir)
 *   3. Çok adımlı deneyim zinciri örme (sağ üst tıklama -> ortada değişim -> kaybolma)
 *   4. Eylem öncesiyle karşılaştırma ile geriye dönük zenginleştirme
 *   5. Silmesiz ve unutmasız hatırlama / farklı bağlamda hatırlamama
 */
#include "echo_parca2.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void dikdortgen_boya(echo_kare *k, int32_t x0, int32_t y0,
			   int32_t w, int32_t h, uint8_t r, uint8_t g, uint8_t b)
{
	int32_t y;
	int32_t x;

	for (y = y0; y < y0 + h && y < k->yukseklik; y++) {
		if (y < 0) continue;
		for (x = x0; x < x0 + w && x < k->genislik; x++) {
			size_t idx;
			if (x < 0) continue;
			idx = ((size_t)y * (size_t)k->genislik + (size_t)x) * 3u;
			k->piksel[idx + 0u] = r;
			k->piksel[idx + 1u] = g;
			k->piksel[idx + 2u] = b;
		}
	}
}

/* Köşe ve yerel şekil anahtar noktaları üreten dama dokusu */
static void dama_ciz(echo_kare *k, int32_t x0, int32_t y0,
		     int32_t w, int32_t h, int32_t adim)
{
	int32_t y;
	int32_t x;

	for (y = 0; y < h && (y0 + y) < k->yukseklik; y++) {
		for (x = 0; x < w && (x0 + x) < k->genislik; x++) {
			int beyaz = (((x / adim) + (y / adim)) % 2) == 0;
			uint8_t v = beyaz ? 236u : 24u;
			size_t idx = ((size_t)(y0 + y) * (size_t)k->genislik +
				      (size_t)(x0 + x)) * 3u;
			k->piksel[idx + 0u] = v;
			k->piksel[idx + 1u] = v;
			k->piksel[idx + 2u] = v;
		}
	}
}

/* Yalnızca yatay çizgilerden oluşan (köşesiz, dikey gradyanlı) ayrı doku */
static void yatay_serit_ciz(echo_kare *k, int32_t x0, int32_t y0,
			    int32_t w, int32_t h, int32_t bant)
{
	int32_t y;
	int32_t x;

	for (y = 0; y < h && (y0 + y) < k->yukseklik; y++) {
		uint8_t v = (((y / bant) % 2) == 0) ? 210u : 60u;
		for (x = 0; x < w && (x0 + x) < k->genislik; x++) {
			size_t idx = ((size_t)(y0 + y) * (size_t)k->genislik +
				      (size_t)(x0 + x)) * 3u;
			k->piksel[idx + 0u] = v;
			k->piksel[idx + 1u] = (uint8_t)(v > 20u ? v - 15u : v);
			k->piksel[idx + 2u] = (uint8_t)(v < 235u ? v + 15u : v);
		}
	}
}

static echo_zaman zaman_ekle_ns(const echo_zaman *taban, uint64_t artis_ns)
{
	echo_zaman z;

	z.makine_ns = taban->makine_ns + artis_ns;
	z.tekduze_ns = taban->tekduze_ns + artis_ns;
	echo_zaman_insan_bicimle(z.makine_ns, z.insan_zamani, sizeof(z.insan_zamani));
	return z;
}

static void durum_ve_kopya_yazdir(const echo_parca2_motor *m, FILE *rapor)
{
	echo_parca2_durum_yazdir(m, stdout);
	if (rapor != NULL) {
		echo_parca2_durum_yazdir(m, rapor);
	}
}

static void baslik_yaz(const char *baslik, FILE *rapor)
{
	fprintf(stdout, "\n------------------------------------------------------------\n");
	fprintf(stdout, "%s\n", baslik);
	fprintf(stdout, "------------------------------------------------------------\n");
	if (rapor != NULL) {
		fprintf(rapor, "\n------------------------------------------------------------\n");
		fprintf(rapor, "%s\n", baslik);
		fprintf(rapor, "------------------------------------------------------------\n");
	}
}

int echo_test_zincir_calistir(const echo_test_zincir_ayar *ayar)
{
	int32_t g = (ayar != NULL && ayar->genislik > 0) ? ayar->genislik : 1920;
	int32_t y = (ayar != NULL && ayar->yukseklik > 0) ? ayar->yukseklik : 1200;
	echo_akis_modu akis_modu = (ayar != NULL) ? ayar->akis_modu : ECHO_AKIS_STANDART;
	FILE *rapor = NULL;

	echo_parca1_motor p1;
	echo_parca2_motor p2;
	echo_kare sahne_a;
	echo_kare sahne_a_panel;
	echo_kare sahne_b;
	echo_kare sahne_b_degisim;
	echo_kare sahne_yabanci;

	echo_zaman taban_zaman;
	echo_zaman z_adim;
	echo_el_olayi el_olay;
	const echo_algi_paketi *pkt;
	const echo_zincir_halkasi *halka;

	int32_t sol_x = (g > 220) ? 60 : 8;
	int32_t sol_y = (y > 220) ? 60 : 8;
	int32_t sol_b = (g > 220 && y > 220) ? 96 : 32;
	int32_t orta_x = g / 2 - 48;
	int32_t orta_y = y / 2 - 48;
	int32_t orta_b = (g >= 160 && y >= 160) ? 96 : 32;
	int32_t sag_ust_x = (g > 60) ? (g - 40) : (g - 4);
	int32_t sag_ust_y = (y > 60) ? 32 : 4;

	int dogrulama_hatasi = 0;

	memset(&sahne_a, 0, sizeof(sahne_a));
	memset(&sahne_a_panel, 0, sizeof(sahne_a_panel));
	memset(&sahne_b, 0, sizeof(sahne_b));
	memset(&sahne_b_degisim, 0, sizeof(sahne_b_degisim));
	memset(&sahne_yabanci, 0, sizeof(sahne_yabanci));

	if (orta_x < 0) orta_x = 0;
	if (orta_y < 0) orta_y = 0;

	if (ayar != NULL && ayar->rapor_yolu != NULL) {
		rapor = fopen(ayar->rapor_yolu, "w");
		if (rapor == NULL) {
			fprintf(stderr, "echo Parça 2: rapor dosyası açılamadı (%s): %s\n",
				ayar->rapor_yolu, strerror(errno));
			return -1;
		}
	}

	if (echo_parca1_baslat(&p1, g, y, akis_modu) != 0 ||
	    echo_parca2_baslat(&p2, akis_modu) != 0) {
		fprintf(stderr, "echo Parça 2: motorlar başlatılamadı\n");
		if (rapor != NULL) fclose(rapor);
		return -1;
	}

	if (echo_kare_olustur(&sahne_a, g, y) != 0 ||
	    echo_kare_olustur(&sahne_a_panel, g, y) != 0 ||
	    echo_kare_olustur(&sahne_b, g, y) != 0 ||
	    echo_kare_olustur(&sahne_b_degisim, g, y) != 0 ||
	    echo_kare_olustur(&sahne_yabanci, g, y) != 0) {
		fprintf(stderr, "echo Parça 2: gerçek çözünürlüklü kareler ayrılamadı\n");
		goto temizle_hata;
	}

	/* Sahne A: Koyu zemin + sol üstte sabit yapısal köşe dokusu */
	dikdortgen_boya(&sahne_a, 0, 0, g, y, 28, 32, 38);
	dama_ciz(&sahne_a, sol_x, sol_y, sol_b, sol_b, 12);

	/* Sahne A + ekranın ortasında beliren yeni yapısal panel */
	(void)echo_kare_kopyala(&sahne_a_panel, &sahne_a);
	dama_ciz(&sahne_a_panel, orta_x, orta_y, orta_b, orta_b, 8);

	/* Sahne B: Tamamen farklı bağlam (yatay şerit dokulu aydınlık sahne) */
	yatay_serit_ciz(&sahne_b, 0, 0, g, y, 16);
	(void)echo_kare_kopyala(&sahne_b_degisim, &sahne_b);
	yatay_serit_ciz(&sahne_b_degisim, orta_x, orta_y, orta_b, orta_b, 6);

	/* Tamamen yabancı bağlam: düz renkli boş yüzey (köşe yok, kenar yok, farklı parlaklık) */
	dikdortgen_boya(&sahne_yabanci, 0, 0, g, y, 142, 110, 84);

	taban_zaman = echo_zaman_simdi();

	/* =========================================================================
	 * SENARYO 1: Çok adımlı deneyim zinciri, iki akışın zaman çizgisinde
	 * hizalanması (sabit pencere olmadan 4.125 sn gecikmeli tepki) ve
	 * geriye dönük zenginleştirme
	 * ========================================================================= */
	baslik_yaz("SENARYO 1 — Çok adımlı deneyim zinciri, zaman hizalama ve geriye dönük zenginleştirme",
		   rapor);

	/* Adım 1.1: Parça 1 -> Parça 2 ilk sahne gözlemi */
	z_adim = zaman_ekle_ns(&taban_zaman, 0ULL);
	pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a, &z_adim);
	if (pkt == NULL || echo_parca2_gozlem_ekle(&p2, pkt) == NULL) {
		goto temizle_hata;
	}

	/* Adım 1.2: El -> Sinaps -> Parça 2 ayrı ham hareketler (sağ üst köşeye git ve tıkla) */
	{
		char hareket_satiri[64];
		snprintf(hareket_satiri, sizeof(hareket_satiri), "MOVE_ABS %d %d", sag_ust_x, sag_ust_y);
		(void)echo_el_satir_ayristir(hareket_satiri, &el_olay);
	}
	z_adim = zaman_ekle_ns(&taban_zaman, 120000000ULL); /* +120 ms */
	(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &z_adim);
	if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &z_adim) == NULL) {
		goto temizle_hata;
	}

	(void)echo_el_satir_ayristir("BTN_DOWN L", &el_olay);
	z_adim = zaman_ekle_ns(&taban_zaman, 185000000ULL); /* +185 ms */
	(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &z_adim);
	if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &z_adim) == NULL) {
		goto temizle_hata;
	}

	(void)echo_el_satir_ayristir("BTN_UP L", &el_olay);
	z_adim = zaman_ekle_ns(&taban_zaman, 240000000ULL); /* +240 ms */
	(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &z_adim);
	if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &z_adim) == NULL) {
		goto temizle_hata;
	}

	/*
	 * Adım 1.3: Zenginleştirme öncesi geçmiş hareket halkası durumu (henüz 0)
	 * ve ardından sağ üst tıklamadan 4.125 saniye sonra ekranın ortasında yeni
	 * panelin belirmesi (sabit süre penceresi olmadan doğrudan bağlanır).
	 */
	{
		size_t onceki_zeng = p2.zincirler[0].halkalar[3].zenginlestirme_sayisi;
		if (onceki_zeng != 0) {
			dogrulama_hatasi++;
		}
		fprintf(stdout, "Eylem öncesiyle karşılaştırma gelmeden önce Halka #4 zenginleştirme sayısı: %zu\n",
			onceki_zeng);
		if (rapor != NULL) {
			fprintf(rapor, "Eylem öncesiyle karşılaştırma gelmeden önce Halka #4 zenginleştirme sayısı: %zu\n",
				onceki_zeng);
		}
	}

	z_adim = zaman_ekle_ns(&taban_zaman, 4365000000ULL); /* hareketten +4125 ms sonra */
	pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a_panel, &z_adim);
	halka = (pkt != NULL) ? echo_parca2_gozlem_ekle(&p2, pkt) : NULL;
	if (halka == NULL) {
		goto temizle_hata;
	}
	if (!halka->ilgili_hareket_var || halka->son_hareketten_gecen_ns != 4125000000ULL) {
		dogrulama_hatasi++;
	}

	/* Adım 1.4: Ardından ekranın ortasındaki panel kayboluyor — aynı zincirin devamı */
	z_adim = zaman_ekle_ns(&taban_zaman, 6900000000ULL);
	pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a, &z_adim);
	halka = (pkt != NULL) ? echo_parca2_gozlem_ekle(&p2, pkt) : NULL;
	if (halka == NULL) {
		goto temizle_hata;
	}

	/* Çok adımlı tek zincir ve geriye dönük zenginleştirme doğrulaması */
	if (p2.zincir_sayisi != 1 || p2.zincirler[0].halka_sayisi != 6 ||
	    p2.zincirler[0].halkalar[3].zenginlestirme_sayisi != 2) {
		dogrulama_hatasi++;
	}
	durum_ve_kopya_yazdir(&p2, rapor);

	/* İlgili geçmiş hareket halkasının geriye dönük zenginleştirilmiş hâlini göster */
	fprintf(stdout, "\nGeriye dönük zenginleştirilmiş geçmiş hareket halkası özeti:\n");
	echo_parca2_halka_yazdir(&p2.zincirler[0].halkalar[3], stdout);
	if (rapor != NULL) {
		fprintf(rapor, "\nGeriye dönük zenginleştirilmiş geçmiş hareket halkası özeti:\n");
		echo_parca2_halka_yazdir(&p2.zincirler[0].halkalar[3], rapor);
	}

	/* =========================================================================
	 * SENARYO 2: Aynı sahnede iki farklı hareketin ayrışması (Evet / Hayır)
	 * Zincir #1 ilk sahneye (sahne_a) dönmüş durumdayken dışarıdan yeni zincir
	 * çağrılmadan farklı bir hareket yapılır ve farklı sonuç alınır -> otomatik
	 * olarak Zincir #2 kurulur, Zincir #1 ile karışmaz.
	 * ========================================================================= */
	baslik_yaz("SENARYO 2 — Aynı başlangıç sahnesinde ikinci farklı hareket (Evet / Hayır ayrışması)",
		   rapor);

	(void)echo_el_satir_ayristir("MOVE_ABS 200 900", &el_olay);
	z_adim = zaman_ekle_ns(&taban_zaman, 10000000000ULL);
	(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &z_adim);
	if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &z_adim) == NULL) {
		goto temizle_hata;
	}

	(void)echo_el_satir_ayristir("BTN_DOWN R", &el_olay);
	z_adim = zaman_ekle_ns(&taban_zaman, 10050000000ULL);
	(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &z_adim);
	if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &z_adim) == NULL) {
		goto temizle_hata;
	}

	z_adim = zaman_ekle_ns(&taban_zaman, 10800000000ULL);
	pkt = echo_parca1_kare_degerlendir(&p1, &sahne_b_degisim, &z_adim);
	if (pkt == NULL || echo_parca2_gozlem_ekle(&p2, pkt) == NULL) {
		goto temizle_hata;
	}
	/* Zincir #1 bozulmadan korunmalı ve Zincir #2 otomatik ayrışmış olmalı */
	if (p2.zincir_sayisi != 2 || p2.zincirler[0].halka_sayisi != 6) {
		dogrulama_hatasi++;
	}
	durum_ve_kopya_yazdir(&p2, rapor);

	/* =========================================================================
	 * SENARYO 3: 50 kare sonra gelen tepki (sabit süre penceresi olmadan)
	 * ========================================================================= */
	baslik_yaz("SENARYO 3 — 50 kare gecikmeli tepki (sabit bekleme penceresi olmadan hizalama)",
		   rapor);

	{
		int kare_no;
		z_adim = zaman_ekle_ns(&taban_zaman, 15000000000ULL);
		if (echo_parca2_yeni_zincir_baslat(&p2, "50 kare sonra tepki veren sahne", &z_adim) != 0) {
			goto temizle_hata;
		}
		pkt = echo_parca1_kare_degerlendir(&p1, &sahne_b, &z_adim);
		if (pkt == NULL || echo_parca2_gozlem_ekle(&p2, pkt) == NULL) {
			goto temizle_hata;
		}

		(void)echo_el_satir_ayristir("KEY_DOWN 28", &el_olay);
		z_adim = zaman_ekle_ns(&taban_zaman, 15100000000ULL);
		(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &z_adim);
		if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &z_adim) == NULL) {
			goto temizle_hata;
		}

		/* 49 durgun kare geçsin */
		for (kare_no = 1; kare_no <= 49; kare_no++) {
			z_adim = zaman_ekle_ns(&taban_zaman,
				15100000000ULL + (uint64_t)kare_no * 170000000ULL);
			pkt = echo_parca1_kare_degerlendir(&p1, &sahne_b, &z_adim);
			if (pkt == NULL || echo_parca2_gozlem_ekle(&p2, pkt) == NULL) {
				goto temizle_hata;
			}
		}

		/* 50. karede (+8.5 sn sonra) değişim belirsin */
		z_adim = zaman_ekle_ns(&taban_zaman, 15100000000ULL + 8500000000ULL);
		pkt = echo_parca1_kare_degerlendir(&p1, &sahne_b_degisim, &z_adim);
		halka = (pkt != NULL) ? echo_parca2_gozlem_ekle(&p2, pkt) : NULL;
		if (halka == NULL || !halka->ilgili_hareket_var ||
		    halka->son_hareketten_gecen_ns != 8500000000ULL) {
			dogrulama_hatasi++;
		}
		durum_ve_kopya_yazdir(&p2, rapor);
	}

	/* =========================================================================
	 * SENARYO 4: Sabit eşiksiz içerik eşleştirme ve bağlam örtüşmesiyle HATIRLAMA
	 * ========================================================================= */
	baslik_yaz("SENARYO 4 — Bağlam örtüştüğünde sabit eşiksiz HATIRLAMA (Zincir #1 ilk sırada uyanmalı)",
		   rapor);

	z_adim = zaman_ekle_ns(&taban_zaman, 30000000000ULL);
	if (echo_parca2_yeni_zincir_baslat(&p2, "Yeniden karşılaşılan ilk bağlam", &z_adim) != 0) {
		goto temizle_hata;
	}
	pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a, &z_adim);
	if (pkt == NULL || echo_parca2_gozlem_ekle(&p2, pkt) == NULL) {
		goto temizle_hata;
	}

	(void)echo_el_satir_ayristir("BTN_UP L", &el_olay);
	z_adim = zaman_ekle_ns(&taban_zaman, 30300000000ULL);
	(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &z_adim);
	if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &z_adim) == NULL) {
		goto temizle_hata;
	}

	z_adim = zaman_ekle_ns(&taban_zaman, 31100000000ULL);
	pkt = echo_parca1_kare_degerlendir(&p1, &sahne_a_panel, &z_adim);
	halka = (pkt != NULL) ? echo_parca2_gozlem_ekle(&p2, pkt) : NULL;
	if (halka == NULL) {
		goto temizle_hata;
	}
	/* Zincir #1 uyanmalı ve ilk sırada olmalı; geçmiş tüm gözlemler kesilmeden kıyaslanmalı */
	if (p2.son_hatirlama.uyanan_sayisi == 0 ||
	    p2.son_hatirlama.uyananlar[0].zincir_no != 1ULL ||
	    halka->eslesme_sayisi == 0) {
		dogrulama_hatasi++;
	}
	durum_ve_kopya_yazdir(&p2, rapor);

	/* =========================================================================
	 * SENARYO 5: Farklı bağlamda HATIRLAMAMA ve sıfır silme
	 * ========================================================================= */
	baslik_yaz("SENARYO 5 — Farklı bağlamda HATIRLAMAMA (zorla eşleştirme yapılmaz, kayıt silinmez)",
		   rapor);

	z_adim = zaman_ekle_ns(&taban_zaman, 40000000000ULL);
	if (echo_parca2_yeni_zincir_baslat(&p2, "Tamamen yabancı düz yüzey bağlamı", &z_adim) != 0) {
		goto temizle_hata;
	}
	(void)echo_el_satir_ayristir("KEY_DOWN 65", &el_olay);
	(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &z_adim);
	if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &z_adim) == NULL) {
		goto temizle_hata;
	}

	z_adim = zaman_ekle_ns(&taban_zaman, 40500000000ULL);
	pkt = echo_parca1_kare_degerlendir(&p1, &sahne_yabanci, &z_adim);
	if (pkt == NULL || echo_parca2_gozlem_ekle(&p2, pkt) == NULL) {
		goto temizle_hata;
	}
	/* Farklı bağlamda uyanan zincir sayısı 0 olmalı ve önceki 4 zincir eksiksiz korunmalı */
	if (p2.son_hatirlama.uyanan_sayisi != 0 || p2.zincir_sayisi != 5) {
		dogrulama_hatasi++;
	}
	durum_ve_kopya_yazdir(&p2, rapor);

	baslik_yaz("DOĞRULAMA ÖZETİ", rapor);
	fprintf(stdout,
		"Çözünürlük: %dx%d (gerçek çözünürlük, küçültme yok)\n"
		"Toplam canlı zincir sayısı: %zu | Toplam zaman çizgisi halkası: %zu\n"
		"Doğrulama sonucu: %s\n",
		g, y, p2.zincir_sayisi, p2.zaman_cizgisi_sayisi,
		dogrulama_hatasi == 0
			? "Tüm 5 Parça 2 işlemi eksiksiz doğrulandı"
			: "Doğrulama sırasında tutarsızlık saptandı");
	if (rapor != NULL) {
		fprintf(rapor,
			"Çözünürlük: %dx%d (gerçek çözünürlük, küçültme yok)\n"
			"Toplam canlı zincir sayısı: %zu | Toplam zaman çizgisi halkası: %zu\n"
			"Doğrulama sonucu: %s\n",
			g, y, p2.zincir_sayisi, p2.zaman_cizgisi_sayisi,
			dogrulama_hatasi == 0
				? "Tüm 5 Parça 2 işlemi eksiksiz doğrulandı"
				: "Doğrulama sırasında tutarsızlık saptandı");
		fclose(rapor);
	}

	echo_kare_yoket(&sahne_a);
	echo_kare_yoket(&sahne_a_panel);
	echo_kare_yoket(&sahne_b);
	echo_kare_yoket(&sahne_b_degisim);
	echo_kare_yoket(&sahne_yabanci);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
	return dogrulama_hatasi == 0 ? 0 : -1;

temizle_hata:
	if (rapor != NULL) fclose(rapor);
	echo_kare_yoket(&sahne_a);
	echo_kare_yoket(&sahne_a_panel);
	echo_kare_yoket(&sahne_b);
	echo_kare_yoket(&sahne_b_degisim);
	echo_kare_yoket(&sahne_yabanci);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
	return -1;
}
