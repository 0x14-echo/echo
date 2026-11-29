/*
 * test_parca1.c — echo Parça 1 kapsamlı ASan + UBSan doğrulama testleri.
 */
#define _POSIX_C_SOURCE 200809L

#include "../src/echo_parca1.h"

#include <assert.h>
#include <math.h>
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

/* Köşe ve kenar üreten dama deseni */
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

static void test_protokoller(void)
{
	echo_goz_olayi g;
	echo_el_olayi e;

	assert(echo_goz_satir_ayristir("[120, 340, 10, 20, 30]\n", &g) == 1);
	assert(g.x == 120 && g.y == 340 && g.r == 10 && g.g == 20 && g.b == 30);
	assert(echo_goz_satir_ayristir("  # yorum satırı\n", &g) == 0);
	assert(echo_goz_satir_ayristir("\n", &g) == 0);
	assert(echo_goz_satir_ayristir("[1, 2, 300, 0, 0]", &g) == -1);
	assert(echo_goz_satir_ayristir("bozuk", &g) == -1);

	assert(echo_el_satir_ayristir("MOVE_ABS 960 600\n", &e) == 1);
	assert(e.tur == ECHO_EL_MOVE_ABS && e.a == 960 && e.b == 600);
	assert(echo_el_satir_ayristir("MOVE_REL -16 24", &e) == 1);
	assert(e.tur == ECHO_EL_MOVE_REL && e.a == -16 && e.b == 24);
	assert(echo_el_satir_ayristir("BTN_DOWN L", &e) == 1);
	assert(e.tur == ECHO_EL_BTN_DOWN && e.buton == ECHO_EL_BTN_SOL);
	assert(echo_el_satir_ayristir("BTN_UP R", &e) == 1);
	assert(e.tur == ECHO_EL_BTN_UP && e.buton == ECHO_EL_BTN_SAG);
	assert(echo_el_satir_ayristir("KEY_DOWN 28", &e) == 1);
	assert(e.tur == ECHO_EL_KEY_DOWN && e.a == 28);
	assert(echo_el_satir_ayristir("KEY_UP 249", &e) == -1);
	assert(echo_el_satir_ayristir("# yorum", &e) == 0);
}

static void test_ikili_zaman(void)
{
	echo_zaman z = echo_zaman_simdi();

	assert(z.makine_ns > 0);
	assert(z.tekduze_ns > 0);
	assert(strlen(z.insan_zamani) > 10);
	/* Z'li ISO biçimi yasaktır */
	assert(strchr(z.insan_zamani, 'Z') == NULL);
	assert(strstr(z.insan_zamani, " - ") != NULL);
	assert(strstr(z.insan_zamani, "AM") != NULL || strstr(z.insan_zamani, "PM") != NULL);
}

static int ornek_ortam_topla(void *baglam, const echo_zaman *zaman, echo_ortam_eklenti *cikti)
{
	int *sayac = (int *)baglam;
	(*sayac)++;
	snprintf(cikti->katman_adi, sizeof(cikti->katman_adi), "Ortam sesi yuvası");
	snprintf(cikti->ozet, sizeof(cikti->ozet),
		 "Örnek #%d (%s)", *sayac, zaman->insan_zamani);
	return 0;
}

static void test_tam_cozunurluk_ve_bes_islem(void)
{
	echo_parca1_motor motor;
	echo_kare kare0;
	echo_kare kare1;
	echo_kare kare2;
	echo_kare kare3;
	const echo_algi_paketi *p0;
	const echo_algi_paketi *p1;
	const echo_algi_paketi *p2;
	const echo_algi_paketi *p3;
	echo_el_olayi el_olay;
	int ortam_sayac = 0;
	echo_ortam_yuvasi yuva;
	FILE *gecici;
	char cikti_metni[16384];
	size_t okunan;

	/* Gerçek 1920x1200 tam çözünürlük */
	assert(echo_parca1_baslat(&motor, 1920, 1200, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&kare0, 1920, 1200) == 0);
	assert(echo_kare_olustur(&kare1, 1920, 1200) == 0);
	assert(echo_kare_olustur(&kare2, 1920, 1200) == 0);
	assert(echo_kare_olustur(&kare3, 1920, 1200) == 0);

	yuva.katman_adi = "Ortam sesi yuvası";
	yuva.topla = ornek_ortam_topla;
	yuva.baglam = &ortam_sayac;
	echo_parca1_ortam_yuvasi_tak(&motor, &yuva);

	/* Arka plan sahnesi (değişmeyen bütünlük) */
	dikdortgen_boya(&kare0, 0, 0, 1920, 1200, 30, 35, 42);
	dama_ciz(&kare0, 80, 80, 120, 120, 15);
	assert(echo_kare_kopyala(&kare1, &kare0) == 0);

	/* İlk kare: taban sahne */
	p0 = echo_parca1_kare_degerlendir(&motor, &kare0, NULL);
	assert(p0 != NULL);
	assert(p0->durgun == 1);
	assert(p0->genel_sahne.genislik == 1920 && p0->genel_sahne.yukseklik == 1200);
	assert(p0->genel_sahne.anahtar_nokta_sayisi > 0);
	assert(p0->ortam_eklentisi_var == 1);

	/* İşlem 1: Hiç değişim yoksa durgunluk korunur */
	p1 = echo_parca1_kare_degerlendir(&motor, &kare1, NULL);
	assert(p1 != NULL);
	assert(p1->durgun == 1);
	assert(p1->toplam_degisen_piksel == 0);
	assert(p1->degisen_parca_sayisi == 0);

	/* İşlem 2: Aynı anda 3 ayrı yerde değişim — tek kutuda birleştirilmemeli! */
	assert(echo_kare_kopyala(&kare2, &kare1) == 0);
	dama_ciz(&kare2, 400, 200, 48, 48, 8);
	dikdortgen_boya(&kare2, 1400, 900, 30, 20, 220, 40, 40);
	/* Tek bir 1-seviyelik piksel değişimi: sabit eşik olmadığı için yakalanmalı */
	dikdortgen_boya(&kare2, 1800, 1100, 1, 1, 31, 35, 42);

	p2 = echo_parca1_kare_degerlendir(&motor, &kare2, NULL);
	assert(p2 != NULL);
	assert(p2->durgun == 0);
	assert(p2->degisen_parca_sayisi == 3);
	assert(p2->degisen_parcalar[0].x == 400 && p2->degisen_parcalar[0].y == 200);
	assert(p2->degisen_parcalar[0].genislik == 48 && p2->degisen_parcalar[0].yukseklik == 48);
	assert(p2->degisen_parcalar[0].onceki_icerik.genislik == 48);
	assert(p2->degisen_parcalar[0].sonraki_icerik.genislik == 48);
	assert(p2->degisen_parcalar[0].sonraki_icerik.anahtar_nokta_sayisi > 0);
	assert(p2->degisen_parcalar[1].x == 1400 && p2->degisen_parcalar[1].y == 900);
	assert(p2->degisen_parcalar[1].genislik == 30 && p2->degisen_parcalar[1].yukseklik == 20);
	assert(p2->degisen_parcalar[2].x == 1800 && p2->degisen_parcalar[2].y == 1100);
	assert(p2->degisen_parcalar[2].genislik == 1 && p2->degisen_parcalar[2].yukseklik == 1);

	/* İşlem 4: El hareket sinyali -> ilk referans sahne kilitlenir -> yeni sahne karşılaştırılır */
	assert(echo_el_satir_ayristir("BTN_DOWN L", &el_olay) == 1);
	assert(echo_parca1_el_olayi_isle(&motor, &el_olay, NULL) == 0);

	assert(echo_kare_kopyala(&kare3, &kare2) == 0);
	/* Yeni bir yapı belirsin */
	dama_ciz(&kare3, 900, 500, 64, 64, 8);
	p3 = echo_parca1_kare_degerlendir(&motor, &kare3, NULL);
	assert(p3 != NULL);
	assert(p3->eylem_karsilastirma.mevcut == 1);
	assert(p3->eylem_karsilastirma.referansa_gore_degisen_px == 64u * 64u);
	assert(p3->eylem_karsilastirma.yeni_beliren_bolge_sayisi == 1);
	assert(p3->eylem_karsilastirma.sahne_farki.yeni_beliren_yapi > 0);
	assert(p3->eylem_karsilastirma.sahne_farki.sabit_kalan_yapi > 0);

	/* Budamasız tarihçe doğrulaması: 4 kare -> 4 kayıt eksiksiz korunur */
	assert(motor.gecmis.sayi == 4);
	assert(ortam_sayac == 4);

	/* Kullanıcıya görünen Türkçe çıktı denetimi */
	gecici = tmpfile();
	assert(gecici != NULL);
	echo_algi_paketi_yazdir(p3, gecici);
	rewind(gecici);
	okunan = fread(cikti_metni, 1, sizeof(cikti_metni) - 1, gecici);
	cikti_metni[okunan] = '\0';
	fclose(gecici);

	assert(strstr(cikti_metni, "Makine zamanı:") != NULL);
	assert(strstr(cikti_metni, "İnsan zamanı:") != NULL);
	assert(strstr(cikti_metni, "Genel sahne içeriği:") != NULL);
	assert(strstr(cikti_metni, "Değişen parçalar") != NULL);
	assert(strstr(cikti_metni, "Ekrandaki yeri ve boyutu:") != NULL);
	assert(strstr(cikti_metni, "Değişim şiddeti:") != NULL);
	assert(strstr(cikti_metni, "Değişmeden önceki içerik:") != NULL);
	assert(strstr(cikti_metni, "Değiştikten sonraki içerik:") != NULL);
	assert(strstr(cikti_metni, "Eylem öncesiyle karşılaştırma:") != NULL);
	assert(strstr(cikti_metni, "snapshot_id") == NULL);

	echo_kare_yoket(&kare0);
	echo_kare_yoket(&kare1);
	echo_kare_yoket(&kare2);
	echo_kare_yoket(&kare3);
	echo_parca1_yoket(&motor);
}

static void test_farkli_boyut_dogrudan_karsilastirma(void)
{
	echo_kare kucuk;
	echo_kare buyuk;
	echo_yapisal_icerik ic_kucuk;
	echo_yapisal_icerik ic_buyuk;
	echo_icerik_karsilastirma fark;

	/* İki farklı gerçek boyut: 80x60 ve 200x150 — boyut eşitlenmeden karşılaştırılır */
	assert(echo_kare_olustur(&kucuk, 80, 60) == 0);
	assert(echo_kare_olustur(&buyuk, 200, 150) == 0);
	dama_ciz(&kucuk, 0, 0, 80, 60, 10);
	dama_ciz(&buyuk, 0, 0, 200, 150, 25);

	assert(echo_yapisal_cikar(&kucuk, 0, 0, 80, 60, &ic_kucuk) == 0);
	assert(echo_yapisal_cikar(&buyuk, 0, 0, 200, 150, &ic_buyuk) == 0);
	assert(ic_kucuk.genislik == 80 && ic_kucuk.yukseklik == 60);
	assert(ic_buyuk.genislik == 200 && ic_buyuk.yukseklik == 150);

	fark = echo_icerik_karsilastir(&ic_kucuk, &ic_buyuk);
	assert(fark.yon_benzerligi > 0.5);
	assert(fark.sabit_kalan_yapi > 0);

	echo_yapisal_yoket(&ic_kucuk);
	echo_yapisal_yoket(&ic_buyuk);
	echo_kare_yoket(&kucuk);
	echo_kare_yoket(&buyuk);
}

static void test_satir_vurgusu_icinde_coklu_imlec_ayristirma(void)
{
	echo_parca1_motor motor;
	echo_kare onceki;
	echo_kare sonraki;
	const echo_algi_paketi *p;
	size_t i;

	assert(echo_parca1_baslat(&motor, 320, 320, ECHO_AKIS_STANDART) == 0);
	assert(echo_kare_olustur(&onceki, 320, 320) == 0);
	assert(echo_kare_olustur(&sonraki, 320, 320) == 0);

	/* Taban arka plan (#232629) */
	dikdortgen_boya(&onceki, 0, 0, 320, 320, 35, 38, 41);
	/* Üst satırda satır vurgusu (#2d3038) + 3 ayrı 3x20 imleç */
	dikdortgen_boya(&onceki, 0, 60, 320, 20, 45, 48, 56);
	dikdortgen_boya(&onceki, 40, 60, 3, 20, 220, 220, 220);
	dikdortgen_boya(&onceki, 140, 60, 3, 20, 220, 220, 220);
	dikdortgen_boya(&onceki, 240, 60, 3, 20, 220, 220, 220);

	assert(echo_parca1_kare_degerlendir(&motor, &onceki, NULL) != NULL);

	/* Alt satıra tıklama: üst satır vurgusu söner + 3 imleç silinir, alt satır vurgusu yanar + 1 yeni imleç belirir */
	dikdortgen_boya(&sonraki, 0, 0, 320, 320, 35, 38, 41);
	dikdortgen_boya(&sonraki, 0, 140, 320, 20, 45, 48, 56);
	dikdortgen_boya(&sonraki, 180, 140, 3, 20, 220, 220, 220);

	p = echo_parca1_kare_degerlendir(&motor, &sonraki, NULL);
	assert(p != NULL);
	/* 2 satırda erimemeli: 3 eski imleç + 1 yeni imleç = TAM 4 AYRI 3x20 PARÇA */
	assert(p->degisen_parca_sayisi == 4);
	for (i = 0; i < p->degisen_parca_sayisi; i++) {
		assert(p->degisen_parcalar[i].genislik == 3);
		assert(p->degisen_parcalar[i].yukseklik == 20);
	}

	echo_kare_yoket(&onceki);
	echo_kare_yoket(&sonraki);
	echo_parca1_yoket(&motor);
}

int main(void)
{
	test_protokoller();
	test_ikili_zaman();
	test_tam_cozunurluk_ve_bes_islem();
	test_farkli_boyut_dogrudan_karsilastirma();
	test_satir_vurgusu_icinde_coklu_imlec_ayristirma();
	printf("echo Parça 1: tüm ASan/UBSan doğrulama testleri başarıyla geçti.\n");
	return 0;
}
