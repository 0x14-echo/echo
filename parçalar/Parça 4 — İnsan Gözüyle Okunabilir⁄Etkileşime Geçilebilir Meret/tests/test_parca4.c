/*
 * test_parca4.c — echo Parça 4 (Saf Native C) ASan + UBSan doğrulama testleri.
 *
 * Doğrulanan kriterler:
 *   1. Bölüm (chapter) spam'i yok: 20 ardışık aynı karar durumu yalnız 1 bölüm
 *      açar; yeni bölüm yalnız gerçek durum/olay geçişinde açılır.
 *   2. 0-gecikmeli bellek içi H.264 çözücü ileri/geri sarma ve gömülü
 *      `AVChapter` + `ffmetadata` MP4 tutarlılığı.
 *   3. Bölüm anından canlı fork (`Buradan dallan`): yapay kimlik olmadan
 *      yalnız o bölümün canlı ön ekini miras alır, eski dalı/videoyu korur.
 *   4. Farklı deneyimli 3 ve 4 dalın N-yönlü karıştırılması (`Seçili dalları
 *      karıştır`), canlı `Parça 3 -> Sinaps -> El` tepki kancası ve arı Türkçe
 *      rapor denetimi.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca4.h"

#include <libavformat/avformat.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static echo_zaman test_zamani(uint64_t ms_ofset)
{
	echo_zaman z = echo_zaman_simdi();
	z.tekduze_ns += ms_ofset * 1000000ULL;
	z.makine_ns += ms_ofset * 1000000ULL;
	return z;
}

static void kare_doldur(echo_kare *k, uint8_t r, uint8_t g, uint8_t b,
			int bx, int by, int bw, int bh,
			uint8_t br, uint8_t bg, uint8_t bb)
{
	int y;
	int x;
	for (y = 0; y < k->yukseklik; y++) {
		for (x = 0; x < k->genislik; x++) {
			size_t off = ((size_t)y * (size_t)k->genislik + (size_t)x) * 3u;
			int ic = (x >= bx && x < bx + bw && y >= by && y < by + bh);
			k->piksel[off + 0u] = ic ? br : r;
			k->piksel[off + 1u] = ic ? bg : g;
			k->piksel[off + 2u] = ic ? bb : b;
		}
	}
}

typedef struct tepki_sayaci {
	size_t toplam;
	int el_komutu_gordu;
} tepki_sayaci;

static void test_tepki_yakala(void *baglam, echo_kanal_turu kanal, const char *satir)
{
	tepki_sayaci *ts = (tepki_sayaci *)baglam;
	(void)kanal;
	if (ts == NULL || satir == NULL) return;
	ts->toplam++;
	if (strncmp(satir, "MOVE_", 5) == 0 ||
	    strncmp(satir, "BTN_", 4) == 0 ||
	    strncmp(satir, "KEY_", 4) == 0) {
		ts->el_komutu_gordu = 1;
	}
}

static void test_bolum_spam_yok_ve_cozucu_sarma(void)
{
	const char *dizin = "/tmp/echo_p4_native_test_1";
	echo_parca4_motor m;
	echo_kare k1;
	echo_kare k2;
	echo_kare k3;
	echo_video_cozucu coz;
	echo_zaman t0;
	tepki_sayaci ts = { 0u, 0 };
	int i;
	size_t kesif_bolum_sayisi = 0u;
	size_t bi;

	assert(echo_kare_olustur(&k1, 320, 200) == 0);
	assert(echo_kare_olustur(&k2, 320, 200) == 0);
	assert(echo_kare_olustur(&k3, 320, 200) == 0);
	kare_doldur(&k1, 20, 40, 180, 40, 40, 80, 60, 220, 220, 60);
	kare_doldur(&k2, 180, 40, 30, 160, 80, 90, 60, 40, 220, 120);
	kare_doldur(&k3, 30, 160, 90, 90, 50, 100, 80, 230, 90, 190);

	assert(echo_parca4_baslat(&m, 320, 200, ECHO_AKIS_STANDART, dizin, 1) == 0);
	m.otomatik_dallan = 0;
	echo_parca3_tohum_ayarla(&m.p3, 1234567ULL);
	echo_parca3_tepki_kancasi_tak(&m.p3, test_tepki_yakala, &ts);

	t0 = test_zamani(0);
	/* 20 ardışık farklı sahne/keşif adımı: 20 Keşif kararı YALNIZ 1 Keşif bölümü açmalı */
	for (i = 0; i < 20; i++) {
		echo_zaman tz = t0;
		echo_kare *k = (i < 10) ? &k1 : &k2;
		tz.tekduze_ns += (uint64_t)(i + 1) * 150000000ULL;
		tz.makine_ns += (uint64_t)(i + 1) * 150000000ULL;
		if (i > 0 && i < 10) {
			kare_doldur(&k1, 20, 40, 180, 20 + i * 16, 40, 80, 60, 220, 220, 60);
		} else if (i > 10) {
			kare_doldur(&k2, 180, 40, 30, 20 + (i - 10) * 16, 80, 90, 60, 40, 220, 120);
		}
		assert(echo_parca4_kare_isle(&m, k, &tz, 1) == 0);
	}

	assert(ts.toplam > 0u);
	assert(ts.el_komutu_gordu == 1);

	/* 20 adımda ardışık aynı karar durumu bölüm SPAM'i oluşturmamalı */
	for (bi = 0; bi < m.dal_kayitlari[0].bolum_sayisi; bi++) {
		if (bi > 0u && m.dal_kayitlari[0].bolumler[bi].karar_var &&
		    m.dal_kayitlari[0].bolumler[bi - 1u].karar_var) {
			assert(m.dal_kayitlari[0].bolumler[bi].karar_durumu !=
			       m.dal_kayitlari[0].bolumler[bi - 1u].karar_durumu);
		}
		if (m.dal_kayitlari[0].bolumler[bi].tur == ECHO_BOLUM_KESIF) {
			kesif_bolum_sayisi++;
		}
	}
	assert(kesif_bolum_sayisi == 1u);
	assert(m.dal_kayitlari[0].bolum_sayisi <= 4u);

	/* 0-gecikmeli native H.264 çözücü: ileri ve geri sarma piksel doğrulaması */
	echo_video_cozucu_baslat(&coz);
	assert(echo_video_cozucu_kare_getir(&coz, &m.dal_kayitlari[0].video,
					    m.dal_kayitlari[0].video.paketler[0].pts_ms,
					    160, 100) == 0);
	/* k1 arka plan mavi-ağırlıklı (B > R) */
	assert(coz.argb_tampon[0] > coz.argb_tampon[2] + 40);

	/* İleri sar (k2: kırmızı-ağırlıklı, R > B) */
	assert(echo_video_cozucu_kare_getir(&coz, &m.dal_kayitlari[0].video,
					    m.dal_kayitlari[0].video.son_pts_ms,
					    160, 100) == 0);
	assert(coz.argb_tampon[2] > coz.argb_tampon[0] + 40);

	/* Geri sar (tekrar k1: B > R) */
	assert(echo_video_cozucu_kare_getir(&coz, &m.dal_kayitlari[0].video,
					    m.dal_kayitlari[0].video.paketler[0].pts_ms,
					    160, 100) == 0);
	assert(coz.argb_tampon[0] > coz.argb_tampon[2] + 40);
	echo_video_cozucu_yoket(&coz);

	/* MP4 mühürleme ve gömülü AVChapter doğrulaması */
	assert(echo_parca4_tum_videolari_muhurle(&m) == 0);
	{
		AVFormatContext *ic = NULL;
		assert(avformat_open_input(&ic, m.dal_kayitlari[0].video.video_yolu, NULL, NULL) == 0);
		assert(avformat_find_stream_info(ic, NULL) >= 0);
		assert(ic->nb_chapters == (unsigned int)m.dal_kayitlari[0].bolum_sayisi);
		avformat_close_input(&ic);
	}

	echo_parca4_yoket(&m);
	echo_kare_yoket(&k1);
	echo_kare_yoket(&k2);
	echo_kare_yoket(&k3);
	printf("  [GEÇTİ] Kriter 1-2: Bölüm spam'i yok (%zu Keşif bölümü / 20 adım), 0-gecikme ileri/geri sarma ve gömülü AVChapter MP4\n",
	       kesif_bolum_sayisi);
}

static void test_canli_fork_ve_n_yonlu_karistirma(void)
{
	const char *dizin = "/tmp/echo_p4_native_test_2";
	echo_parca4_motor m;
	echo_kare ka, kb, kc, kd;
	echo_el_olayi e1, e2, e3;
	echo_zaman t;
	size_t d2 = 0u, d3 = 0u, d4 = 0u, karma3 = 0u, karma4 = 0u;
	size_t kaynak3[3];
	size_t kaynak4[4];
	char *rapor = NULL;
	size_t rapor_len = 0u;
	FILE *mem;

	assert(echo_kare_olustur(&ka, 256, 160) == 0);
	assert(echo_kare_olustur(&kb, 256, 160) == 0);
	assert(echo_kare_olustur(&kc, 256, 160) == 0);
	assert(echo_kare_olustur(&kd, 256, 160) == 0);
	kare_doldur(&ka, 25, 30, 45, 20, 20, 60, 50, 240, 120, 40);
	kare_doldur(&kb, 30, 60, 40, 120, 40, 70, 60, 60, 210, 190);
	kare_doldur(&kc, 60, 25, 45, 60, 80, 90, 50, 220, 200, 60);
	kare_doldur(&kd, 40, 40, 70, 140, 20, 80, 80, 200, 80, 220);

	assert(echo_el_satir_ayristir("MOVE_ABS 120 80", &e1) == 1);
	assert(echo_el_satir_ayristir("BTN_DOWN L", &e2) == 1);
	assert(echo_el_satir_ayristir("KEY_DOWN 28", &e3) == 1);

	assert(echo_parca4_baslat(&m, 256, 160, ECHO_AKIS_SERBEST, dizin, 1) == 0);
	m.otomatik_dallan = 0;

	/* Dal #1: temel deneyim */
	t = test_zamani(100); assert(echo_parca4_kare_isle(&m, &ka, &t, 1) == 0);
	t = test_zamani(300); assert(echo_parca4_el_hareketi_isle(&m, &e1, &t) == 0);
	t = test_zamani(500); assert(echo_parca4_kare_isle(&m, &kb, &t, 1) == 0);
	t = test_zamani(700); assert(echo_parca4_kare_isle(&m, &kc, &t, 1) == 0);
	{
		size_t dal1_tam_halka = m.p3.dallar[0].bellek.zaman_cizgisi_sayisi;
		assert(dal1_tam_halka >= 4u);

		/* Bölüm #1 anından canlı fork (ön ek < tam halka) */
		t = test_zamani(900);
		assert(echo_parca4_bolumden_dallan(&m, 0u, 1u, "Dal İki", &t, &d2) == 0);
		assert(m.p3.dallar[0].bellek.zaman_cizgisi_sayisi == dal1_tam_halka);
		assert(m.p3.dallar[d2].bellek.zaman_cizgisi_sayisi < dal1_tam_halka);
	}

	/* Dal #2, #3, #4 her biri GERÇEKTEN FARKLI deneyimler biriktirir */
	t = test_zamani(1100); assert(echo_parca4_el_hareketi_isle(&m, &e2, &t) == 0);
	t = test_zamani(1300); assert(echo_parca4_kare_isle(&m, &kc, &t, 1) == 0);

	t = test_zamani(1500);
	assert(echo_parca4_bolumden_dallan(&m, 0u, 0u, "Dal Üç", &t, &d3) == 0);
	t = test_zamani(1700); assert(echo_parca4_kare_isle(&m, &kb, &t, 1) == 0);
	t = test_zamani(1900); assert(echo_parca4_el_hareketi_isle(&m, &e3, &t) == 0);
	t = test_zamani(2100); assert(echo_parca4_kare_isle(&m, &kd, &t, 1) == 0);

	t = test_zamani(2300);
	assert(echo_parca4_bolumden_dallan(&m, d2, 0u, "Dal Dört", &t, &d4) == 0);
	t = test_zamani(2500); assert(echo_parca4_kare_isle(&m, &kd, &t, 1) == 0);
	t = test_zamani(2700); assert(echo_parca4_el_hareketi_isle(&m, &e1, &t) == 0);
	t = test_zamani(2900); assert(echo_parca4_kare_isle(&m, &ka, &t, 1) == 0);

	/* 3 farklı deneyimli dalı karıştır (2 dal sınırı yok) */
	kaynak3[0] = d2; kaynak3[1] = d3; kaynak3[2] = d4;
	t = test_zamani(3100);
	assert(echo_parca4_dallari_karistir(&m, kaynak3, 3u, "Üçlü karma", &t, &karma3) == 0);
	assert(m.p3.dallar[karma3].kaynak_dal_sayisi == 3u);
	assert(m.p3.dallar[karma3].bellek.zaman_cizgisi_sayisi >=
	       m.p3.dallar[d2].bellek.zaman_cizgisi_sayisi +
	       m.p3.dallar[d3].bellek.zaman_cizgisi_sayisi);

	/* 4 dalı birden karıştır (sınırsız N-yönlü, sıfır silme) */
	kaynak4[0] = 0u; kaynak4[1] = d2; kaynak4[2] = d3; kaynak4[3] = d4;
	t = test_zamani(3300);
	assert(echo_parca4_dallari_karistir(&m, kaynak4, 4u, "Dörtlü karma", &t, &karma4) == 0);
	assert(m.p3.dallar[karma4].kaynak_dal_sayisi == 4u);
	assert(m.p3.dal_sayisi == 6u);

	/* Sinaps canlı dürtüsü, Parça 1 bölge kutuları ve Parça 2 görsel anı arşivi */
	t = test_zamani(3500);
	assert(echo_parca4_sinaps_sinyali_isle(&m, &e1, &t) == 0);
	assert(m.sinaps_sinyal_sayisi == 1ULL);
	t = test_zamani(3650);
	assert(echo_parca4_kare_isle(&m, &kb, &t, 1) == 0);
	assert(m.p1_son_bolge_sayisi > 0u);
	t = test_zamani(3800);
	assert(echo_parca4_kare_isle(&m, &ka, &t, 1) == 0);
	assert(m.ani_kare_sayisi >= 6u);
	assert(m.p1_son_bolge_sayisi > 0u);
	assert(m.p2_uyanan_ani.mevcut == 1 && m.p2_uyanan_ani.ani_karesi_var == 1);

	/* Arı Türkçe ve yasak metin denetimi */
	mem = open_memstream(&rapor, &rapor_len);
	assert(mem != NULL);
	echo_parca4_ozet_yazdir(&m, mem);
	fclose(mem);
	assert(strstr(rapor, "Makine zamanı:") != NULL);
	assert(strstr(rapor, "İnsan zamanı:") != NULL);
	assert(strstr(rapor, "Aktif dal:") != NULL);
	assert(strstr(rapor, "Dal ağacı") != NULL);
	assert(strstr(rapor, "snapshot_id") == NULL);
	assert(strstr(rapor, "http://") == NULL);
	assert(strstr(rapor, "8784") == NULL);
	free(rapor);

	echo_parca4_yoket(&m);
	echo_kare_yoket(&ka);
	echo_kare_yoket(&kb);
	echo_kare_yoket(&kc);
	echo_kare_yoket(&kd);
	printf("  [GEÇTİ] Kriter 3-4: Ön ekli canlı fork, farklı deneyimli 3+4 dal N-yönlü karıştırma ve arı Türkçe/sıfır-HTTP denetimi\n");
}

int main(void)
{
	test_bolum_spam_yok_ve_cozucu_sarma();
	test_canli_fork_ve_n_yonlu_karistirma();
	return 0;
}
