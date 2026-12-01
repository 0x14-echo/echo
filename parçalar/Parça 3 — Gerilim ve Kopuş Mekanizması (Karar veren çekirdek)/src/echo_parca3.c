/*
 * echo_parca3.c — echo Parça 3 çekirdek motoru (PRNG'siz, sayaç tablosuz):
 *   1. Parça 2 uyanan zincirlerinden devam yollarını (SONRASINDA NE OLMUŞTU?) okuma
 *   2. Parça 1'in gerçek değişen bölgeleri ve yapısal köşe noktalarına dayalı
 *      görsel keşif ve kopuş hareketi üretimi (sıfır PRNG)
 *   3. Sabit eşiksiz, sistemin kendi geçmiş çözüm ritmine göreli Gerilim,
 *      Kopuş ve Enkazdan deneme
 *   4. Küresel sayaç tablosu ve genelleme varsayımı olmadan, yaşayan zincir
 *      rezonansı ve sahne-içi doygunluk yorgunluğuyla (tek cevaba kilitlenmeyen)
 *      dinamik çekiş seçimi
 *   5. Yapay anlık görüntü kimliği ve 2 dal sınırı olmadan sınırsız (N-yönlü)
 *      dallanma ve çoklu dal karıştırma (sıfır silme/budama)
 *   6. Açık uçlu Sinaps -> El tepki çıkışı ve Serbest mod uyumluluğu
 */
#include "echo_parca3.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Standart Linux evdev etkileşim tarama kodları (<linux/input-event-codes.h>) */
static const int32_t ETKILESIM_TUS_KODLARI[] = {
	28,  /* Enter */
	57,  /* Boşluk */
	15,  /* Sekme */
	103, /* Yukarı ok */
	108, /* Aşağı ok */
	105, /* Sol ok */
	106, /* Sağ ok */
	14,  /* Geri sil */
	104, /* Sayfa yukarı */
	109  /* Sayfa aşağı */
};

static const size_t ETKILESIM_TUS_SAYISI =
	sizeof(ETKILESIM_TUS_KODLARI) / sizeof(ETKILESIM_TUS_KODLARI[0]);

static const echo_el_komut_turu TUM_MOTOR_TURLERI[4] = {
	ECHO_EL_MOVE_ABS,
	ECHO_EL_MOVE_REL,
	ECHO_EL_BTN_DOWN,
	ECHO_EL_KEY_DOWN
};

static const size_t TUM_MOTOR_TUR_SAYISI =
	sizeof(TUM_MOTOR_TURLERI) / sizeof(TUM_MOTOR_TURLERI[0]);

/* ----------------------------------------------------- genel yardımcılar */

static uint64_t sure_farki_ns(const echo_zaman *onceki, const echo_zaman *sonraki)
{
	if (onceki == NULL || sonraki == NULL) {
		return 0ULL;
	}
	if (sonraki->tekduze_ns >= onceki->tekduze_ns &&
	    onceki->tekduze_ns != 0ULL && sonraki->tekduze_ns != 0ULL) {
		return sonraki->tekduze_ns - onceki->tekduze_ns;
	}
	if (sonraki->makine_ns >= onceki->makine_ns) {
		return sonraki->makine_ns - onceki->makine_ns;
	}
	return 0ULL;
}

static int hareket_baslangic_mi(const echo_el_olayi *olay)
{
	if (olay == NULL) {
		return 0;
	}
	return (olay->tur == ECHO_EL_MOVE_ABS ||
		olay->tur == ECHO_EL_MOVE_REL ||
		olay->tur == ECHO_EL_BTN_DOWN ||
		olay->tur == ECHO_EL_KEY_DOWN) ? 1 : 0;
}

static int hareket_ayni_mi(const echo_el_olayi *a, const echo_el_olayi *b)
{
	if (a == NULL || b == NULL || a->tur != b->tur) {
		return 0;
	}
	switch (a->tur) {
	case ECHO_EL_MOVE_ABS:
	case ECHO_EL_MOVE_REL:
		return (a->a == b->a && a->b == b->b) ? 1 : 0;
	case ECHO_EL_BTN_DOWN:
	case ECHO_EL_BTN_UP:
		return (a->buton == b->buton) ? 1 : 0;
	case ECHO_EL_KEY_DOWN:
	case ECHO_EL_KEY_UP:
		return (a->a == b->a) ? 1 : 0;
	default:
		return 0;
	}
}

static void hareket_metin_doldur(echo_el_olayi *olay)
{
	if (olay != NULL && olay->ham_metin[0] == '\0') {
		echo_el_olay_metin(olay, olay->ham_metin, sizeof(olay->ham_metin));
	}
}

static void dal_imlec_guncelle(const echo_parca3_motor *m,
			       echo_dal *dal,
			       const echo_el_olayi *olay)
{
	int32_t w;
	int32_t h;

	if (m == NULL || dal == NULL || olay == NULL) {
		return;
	}
	w = (m->ekran_genislik > 0) ? m->ekran_genislik : 1920;
	h = (m->ekran_yukseklik > 0) ? m->ekran_yukseklik : 1200;

	if (olay->tur == ECHO_EL_MOVE_ABS) {
		int32_t nx = olay->a;
		int32_t ny = olay->b;
		if (nx < 0) nx = 0;
		if (ny < 0) ny = 0;
		if (nx >= w) nx = w - 1;
		if (ny >= h) ny = h - 1;
		dal->son_imlec_x = nx;
		dal->son_imlec_y = ny;
		dal->imlec_biliniyor = 1;
	} else if (olay->tur == ECHO_EL_MOVE_REL) {
		int32_t bx = dal->imlec_biliniyor ? dal->son_imlec_x : (w / 2);
		int32_t by = dal->imlec_biliniyor ? dal->son_imlec_y : (h / 2);
		int64_t nx = (int64_t)bx + (int64_t)olay->a;
		int64_t ny = (int64_t)by + (int64_t)olay->b;
		if (nx < 0) nx = 0;
		if (ny < 0) ny = 0;
		if (nx >= w) nx = w - 1;
		if (ny >= h) ny = h - 1;
		dal->son_imlec_x = (int32_t)nx;
		dal->son_imlec_y = (int32_t)ny;
		dal->imlec_biliniyor = 1;
	}
}

static int gozlem_gercek_degisim_var_mi(const echo_algi_paketi *paket)
{
	if (paket == NULL) {
		return 0;
	}
	if (!paket->durgun && paket->toplam_degisen_piksel > 0ULL) {
		return 1;
	}
	if (paket->degisen_parca_sayisi > 0u) {
		return 1;
	}
	if (paket->eylem_karsilastirma.mevcut &&
	    paket->eylem_karsilastirma.referansa_gore_degisen_px > 0ULL) {
		return 1;
	}
	return 0;
}

/*
 * Parça 1 gözlem paketinden hiçbir sabit katsayı olmadan ham ekran değişim
 * oranını [0, 1] aralığında hesaplar.
 */
static double gozlem_degisim_orani(const echo_algi_paketi *paket)
{
	uint64_t toplam_px;
	uint64_t degisen_px;
	double px_orani = 0.0;
	double yapi_orani = 0.0;
	int bilesen = 0;
	double toplam = 0.0;

	if (paket == NULL) {
		return 0.0;
	}
	toplam_px = (paket->genel_sahne.genislik > 0 && paket->genel_sahne.yukseklik > 0)
		? ((uint64_t)paket->genel_sahne.genislik *
		   (uint64_t)paket->genel_sahne.yukseklik)
		: 0ULL;
	degisen_px = paket->toplam_degisen_piksel;
	if (paket->eylem_karsilastirma.mevcut &&
	    paket->eylem_karsilastirma.referansa_gore_degisen_px > degisen_px) {
		degisen_px = paket->eylem_karsilastirma.referansa_gore_degisen_px;
	}
	if (toplam_px > 0ULL && degisen_px > 0ULL) {
		px_orani = (double)degisen_px / (double)toplam_px;
		if (px_orani > 1.0) {
			px_orani = 1.0;
		}
		toplam += px_orani;
		bilesen++;
	}
	if (paket->eylem_karsilastirma.mevcut) {
		const echo_icerik_karsilastirma *f = &paket->eylem_karsilastirma.sahne_farki;
		size_t deg = f->yeni_beliren_yapi + f->kaybolan_yapi;
		size_t bir = deg + f->sabit_kalan_yapi;
		if (bir > 0u && deg > 0u) {
			yapi_orani = (double)deg / (double)bir;
			toplam += yapi_orani;
			bilesen++;
		}
	}
	if (bilesen > 0) {
		return toplam / (double)bilesen;
	}
	return 0.0;
}

static double iki_sahne_degisim_orani(const echo_yapisal_icerik *onceki,
				      const echo_yapisal_icerik *sonraki)
{
	echo_yakinlik_olcusu yo;
	double fark;

	if (onceki == NULL || sonraki == NULL) {
		return 0.0;
	}
	yo = echo_parca2_icerik_yakinligi(onceki, sonraki);
	fark = 1.0 - yo.ham_yakinlik_derecesi;
	return (fark > 0.0) ? fark : 0.0;
}

static const echo_zincir_halkasi *zc_halka_al(const echo_parca2_motor *p2, size_t ti)
{
	const echo_zaman_cizgisi_girdisi *g;

	if (p2 == NULL || ti >= p2->zaman_cizgisi_sayisi) {
		return NULL;
	}
	g = &p2->zaman_cizgisi[ti];
	if (g->zincir_indisi >= p2->zincir_sayisi ||
	    g->halka_indisi >= p2->zincirler[g->zincir_indisi].halka_sayisi) {
		return NULL;
	}
	return &p2->zincirler[g->zincir_indisi].halkalar[g->halka_indisi];
}

static size_t zc_halka_konumu(const echo_parca2_motor *p2, uint64_t halka_no)
{
	size_t i;

	if (p2 == NULL || halka_no == 0ULL) {
		return (p2 != NULL) ? p2->zaman_cizgisi_sayisi : 0u;
	}
	for (i = 0; i < p2->zaman_cizgisi_sayisi; i++) {
		if (p2->zaman_cizgisi[i].halka_no == halka_no) {
			return i;
		}
	}
	return p2->zaman_cizgisi_sayisi;
}

static const echo_zincir_halkasi *dalin_son_gozlemi(const echo_parca2_motor *p2)
{
	size_t ti;

	if (p2 == NULL) {
		return NULL;
	}
	for (ti = p2->zaman_cizgisi_sayisi; ti > 0u; ti--) {
		const echo_zincir_halkasi *h = zc_halka_al(p2, ti - 1u);
		if (h != NULL && h->tur == ECHO_HALKA_GOZLEM && h->gozlem_mevcut) {
			return h;
		}
	}
	return NULL;
}

/* ------------------------------------------- dal ve karar bellek yönetimi */

static void karar_kaydi_yoket(echo_karar_kaydi *k)
{
	if (k == NULL) {
		return;
	}
	free(k->adaylar);
	free(k->ilgili_dal_nolari);
	memset(k, 0, sizeof(*k));
}

static void dal_yoket(echo_dal *d)
{
	size_t i;

	if (d == NULL) {
		return;
	}
	free(d->kaynak_dal_indisleri);
	echo_parca2_yoket(&d->bellek);
	for (i = 0; i < d->karar_sayisi; i++) {
		karar_kaydi_yoket(&d->kararlar[i]);
	}
	free(d->kararlar);
	memset(d, 0, sizeof(*d));
}

static echo_karar_kaydi *dal_karar_ekle(echo_dal *d)
{
	echo_karar_kaydi *k;

	if (d == NULL) {
		return NULL;
	}
	if (d->karar_sayisi == d->karar_kapasitesi) {
		size_t yeni_kap = (d->karar_kapasitesi == 0u)
			? 16u : d->karar_kapasitesi * 2u;
		echo_karar_kaydi *yeni = (echo_karar_kaydi *)realloc(
			d->kararlar, yeni_kap * sizeof(echo_karar_kaydi));
		if (yeni == NULL) {
			return NULL;
		}
		d->kararlar = yeni;
		d->karar_kapasitesi = yeni_kap;
	}
	k = &d->kararlar[d->karar_sayisi++];
	memset(k, 0, sizeof(*k));
	return k;
}

/* --------------------------------------- Parça 2 zincirlerini dala kopyalama */

typedef struct zincir_imza {
	uint64_t baslangic_ns;
	size_t halka_sayisi;
	uint64_t ilk_halka_ns;
	uint64_t son_halka_ns;
	echo_halka_turu ilk_tur;
	echo_halka_turu son_tur;
	size_t ilk_anahtar;
	size_t son_anahtar;
	echo_el_olayi ilk_hareket;
	echo_el_olayi son_hareket;
} zincir_imza;

static zincir_imza zincir_imzasi_cikar(const echo_deneyim_zinciri *z)
{
	zincir_imza im;

	memset(&im, 0, sizeof(im));
	if (z == NULL) {
		return im;
	}
	im.baslangic_ns = z->baslangic_zamani.makine_ns;
	im.halka_sayisi = z->halka_sayisi;
	if (z->halka_sayisi > 0u) {
		const echo_zincir_halkasi *ilk = &z->halkalar[0];
		const echo_zincir_halkasi *son = &z->halkalar[z->halka_sayisi - 1u];
		im.ilk_halka_ns = ilk->zaman.makine_ns;
		im.son_halka_ns = son->zaman.makine_ns;
		im.ilk_tur = ilk->tur;
		im.son_tur = son->tur;
		if (ilk->gozlem_mevcut) {
			im.ilk_anahtar = ilk->gozlem.genel_sahne.anahtar_nokta_sayisi;
		}
		if (son->gozlem_mevcut) {
			im.son_anahtar = son->gozlem.genel_sahne.anahtar_nokta_sayisi;
		}
		if (ilk->hareket_mevcut) {
			im.ilk_hareket = ilk->hareket;
		}
		if (son->hareket_mevcut) {
			im.son_hareket = son->hareket;
		}
	}
	return im;
}

static int zincir_imzasi_ayni_mi(const zincir_imza *a, const zincir_imza *b)
{
	if (a->baslangic_ns != b->baslangic_ns ||
	    a->halka_sayisi != b->halka_sayisi ||
	    a->ilk_halka_ns != b->ilk_halka_ns ||
	    a->son_halka_ns != b->son_halka_ns ||
	    a->ilk_tur != b->ilk_tur ||
	    a->son_tur != b->son_tur ||
	    a->ilk_anahtar != b->ilk_anahtar ||
	    a->son_anahtar != b->son_anahtar) {
		return 0;
	}
	if (a->ilk_tur == ECHO_HALKA_HAREKET &&
	    !hareket_ayni_mi(&a->ilk_hareket, &b->ilk_hareket)) {
		return 0;
	}
	if (a->son_tur == ECHO_HALKA_HAREKET &&
	    !hareket_ayni_mi(&a->son_hareket, &b->son_hareket)) {
		return 0;
	}
	return 1;
}

/*
 * Bir Parça 2 zincirini tüm halkalarıyla hedef Parça 2 motoruna silmeden/
 * eksiltmeden aktarır (Parça 2'nin kendi kamu API'sini kullanır).
 */
static int parca2_zincirini_aktar(echo_parca2_motor *hedef,
				  const echo_deneyim_zinciri *z)
{
	size_t hi;

	if (hedef == NULL || z == NULL || z->halka_sayisi == 0u) {
		return 0;
	}
	if (echo_parca2_yeni_zincir_baslat(hedef, z->baslangic_notu,
					   &z->baslangic_zamani) != 0) {
		return -1;
	}
	for (hi = 0; hi < z->halka_sayisi; hi++) {
		const echo_zincir_halkasi *h = &z->halkalar[hi];
		if (h->tur == ECHO_HALKA_GOZLEM && h->gozlem_mevcut) {
			if (echo_parca2_gozlem_ekle(hedef, &h->gozlem) == NULL) {
				return -1;
			}
		} else if (h->tur == ECHO_HALKA_HAREKET && h->hareket_mevcut) {
			if (echo_parca2_el_hareketi_ekle(hedef, &h->hareket,
							 &h->zaman) == NULL) {
				return -1;
			}
		}
	}
	return 0;
}

static void dal_ritmini_ekle(echo_dal *hedef, const echo_dal *kaynak)
{
	if (hedef == NULL || kaynak == NULL) {
		return;
	}
	hedef->ritim.tamamlanan_seri_sayisi += kaynak->ritim.tamamlanan_seri_sayisi;
	hedef->ritim.toplam_seri_uzunlugu += kaynak->ritim.toplam_seri_uzunlugu;
	hedef->ritim.toplam_durgun_ns += kaynak->ritim.toplam_durgun_ns;
	hedef->ritim.toplam_adim_sayisi += kaynak->ritim.toplam_adim_sayisi;
	hedef->ritim.degisimli_adim_sayisi += kaynak->ritim.degisimli_adim_sayisi;
	hedef->ritim.bos_adim_sayisi += kaynak->ritim.bos_adim_sayisi;
}

/* ------------------------------------------- aday havuzu oluşturma & birleştirme */

typedef struct aday_havuzu {
	echo_karar_adayi *ogeler;
	size_t sayi;
	size_t kapasite;
} aday_havuzu;

static void aday_havuzu_yoket(aday_havuzu *h)
{
	if (h == NULL) {
		return;
	}
	free(h->ogeler);
	memset(h, 0, sizeof(*h));
}

static int havuzda_hareket_var_mi(const aday_havuzu *h, const echo_el_olayi *olay)
{
	size_t i;

	if (h == NULL || olay == NULL) {
		return 0;
	}
	for (i = 0; i < h->sayi; i++) {
		if (hareket_ayni_mi(&h->ogeler[i].hareket, olay)) {
			return 1;
		}
	}
	return 0;
}

static int aday_havuzuna_ekle(aday_havuzu *h,
			      const echo_el_olayi *hareket,
			      echo_aday_kokeni koken,
			      uint64_t kaynak_zincir_no,
			      uint64_t kaynak_halka_no,
			      uint64_t sonuc_halka_no,
			      double degisim_orani,
			      double ham_yakinlik,
			      double gorsel_onem)
{
	size_t i;

	if (h == NULL || hareket == NULL || !hareket_baslangic_mi(hareket)) {
		return 0;
	}

	/* Aynı hareket zaten havuzdaysa yaşayan zincir kanıtını birleştir */
	for (i = 0; i < h->sayi; i++) {
		if (hareket_ayni_mi(&h->ogeler[i].hareket, hareket)) {
			echo_karar_adayi *mevcut = &h->ogeler[i];
			if (koken == ECHO_ADAY_HATIRLANAN_YOL &&
			    mevcut->koken != ECHO_ADAY_HATIRLANAN_YOL) {
				mevcut->koken = koken;
				mevcut->kaynak_zincir_no = kaynak_zincir_no;
				mevcut->kaynak_halka_no = kaynak_halka_no;
				mevcut->sonuc_halka_no = sonuc_halka_no;
			} else if (koken == ECHO_ADAY_ENKAZDAN &&
				   (mevcut->koken == ECHO_ADAY_KESIF ||
				    mevcut->koken == ECHO_ADAY_KOPUS_TURU)) {
				mevcut->koken = koken;
				mevcut->kaynak_zincir_no = kaynak_zincir_no;
				mevcut->kaynak_halka_no = kaynak_halka_no;
				mevcut->sonuc_halka_no = sonuc_halka_no;
			}
			if (koken == ECHO_ADAY_HATIRLANAN_YOL || koken == ECHO_ADAY_ENKAZDAN) {
				double yeni_top_deg =
					mevcut->gozlenen_degisim_orani * (double)mevcut->tekrar_sayisi +
					degisim_orani;
				mevcut->tekrar_sayisi++;
				mevcut->gozlenen_degisim_orani =
					yeni_top_deg / (double)mevcut->tekrar_sayisi;
				if (ham_yakinlik > mevcut->ham_yakinlik) {
					mevcut->ham_yakinlik = ham_yakinlik;
				}
			}
			if (gorsel_onem > mevcut->gorsel_onem) {
				mevcut->gorsel_onem = gorsel_onem;
			}
			return 0;
		}
	}

	if (h->sayi == h->kapasite) {
		size_t yeni_kap = (h->kapasite == 0u) ? 16u : h->kapasite * 2u;
		echo_karar_adayi *yeni = (echo_karar_adayi *)realloc(
			h->ogeler, yeni_kap * sizeof(echo_karar_adayi));
		if (yeni == NULL) {
			return -1;
		}
		h->ogeler = yeni;
		h->kapasite = yeni_kap;
	}

	{
		echo_karar_adayi *a = &h->ogeler[h->sayi++];
		memset(a, 0, sizeof(*a));
		a->hareket = *hareket;
		hareket_metin_doldur(&a->hareket);
		a->koken = koken;
		a->kaynak_zincir_no = kaynak_zincir_no;
		a->kaynak_halka_no = kaynak_halka_no;
		a->sonuc_halka_no = sonuc_halka_no;
		a->tekrar_sayisi = (koken == ECHO_ADAY_HATIRLANAN_YOL ||
				    koken == ECHO_ADAY_ENKAZDAN) ? 1u : 0u;
		a->gozlenen_degisim_orani = degisim_orani;
		a->ham_yakinlik = ham_yakinlik;
		a->gorsel_onem = gorsel_onem;
	}
	return 0;
}

/* --------------------------------- yaşayan karar geçmişinden doygunluk okuma */

static size_t sahne_ici_hareket_tekrari(const echo_dal *dal, const echo_el_olayi *olay)
{
	size_t i;
	size_t bas;
	size_t say = 0u;

	if (dal == NULL || olay == NULL) {
		return 0u;
	}
	bas = (dal->son_degisim_karar_indisi <= dal->karar_sayisi)
		? dal->son_degisim_karar_indisi : 0u;
	for (i = bas; i < dal->karar_sayisi; i++) {
		if (dal->kararlar[i].hareket_secildi &&
		    hareket_ayni_mi(&dal->kararlar[i].secilen_hareket, olay)) {
			say++;
		}
	}
	return say;
}

static size_t toplam_hareket_tekrari(const echo_dal *dal, const echo_el_olayi *olay)
{
	size_t i;
	size_t say = 0u;

	if (dal == NULL || olay == NULL) {
		return 0u;
	}
	for (i = 0; i < dal->karar_sayisi; i++) {
		if (dal->kararlar[i].hareket_secildi &&
		    hareket_ayni_mi(&dal->kararlar[i].secilen_hareket, olay)) {
			say++;
		}
	}
	return say;
}

static size_t sahne_ici_kesif_tur_tekrari(const echo_dal *dal, echo_el_komut_turu tur)
{
	size_t i;
	size_t bas;
	size_t say = 0u;

	if (dal == NULL) {
		return 0u;
	}
	bas = (dal->son_degisim_karar_indisi <= dal->karar_sayisi)
		? dal->son_degisim_karar_indisi : 0u;
	for (i = bas; i < dal->karar_sayisi; i++) {
		const echo_karar_kaydi *k = &dal->kararlar[i];
		if (k->hareket_secildi &&
		    k->secilen_hareket.tur == tur &&
		    (k->durum == ECHO_KARAR_KESIF || k->durum == ECHO_KARAR_KOPUS)) {
			say++;
		}
	}
	return say;
}

static size_t sahne_ici_koordinat_tekrari(const echo_dal *dal, int32_t x, int32_t y)
{
	size_t i;
	size_t bas;
	size_t say = 0u;

	if (dal == NULL) {
		return 0u;
	}
	bas = (dal->son_degisim_karar_indisi <= dal->karar_sayisi)
		? dal->son_degisim_karar_indisi : 0u;
	for (i = bas; i < dal->karar_sayisi; i++) {
		const echo_karar_kaydi *k = &dal->kararlar[i];
		if (k->hareket_secildi &&
		    k->secilen_hareket.tur == ECHO_EL_MOVE_ABS &&
		    k->secilen_hareket.a == x &&
		    k->secilen_hareket.b == y) {
			say++;
		}
	}
	return say;
}

static size_t son_kullanim_mesafesi(const echo_dal *dal, const echo_el_olayi *olay)
{
	size_t i;

	if (dal == NULL || olay == NULL || dal->karar_sayisi == 0u) {
		return SIZE_MAX;
	}
	for (i = dal->karar_sayisi; i > 0u; i--) {
		const echo_karar_kaydi *k = &dal->kararlar[i - 1u];
		if (k->hareket_secildi && hareket_ayni_mi(&k->secilen_hareket, olay)) {
			return dal->karar_sayisi - (i - 1u);
		}
	}
	return SIZE_MAX;
}

/*
 * Yaşayan Parça 2 zaman çizgisinin kuyruğundan, mevcut kesintisiz durgunluk
 * serisi boyunca bu hareketin (veya hareket türünün) kaç kez karşılıksız
 * kaldığını doğrudan okur (ayrı sayaç tablosu yoktur).
 */
static size_t kuyrukta_bos_hareket_sayisi(const echo_dal *dal,
					  const echo_el_olayi *olay,
					  int tur_bazli)
{
	const echo_parca2_motor *p2;
	size_t ti;
	size_t bos_say = 0u;

	if (dal == NULL || olay == NULL || dal->ritim.ardisik_bos_adim == 0ULL) {
		return 0u;
	}
	p2 = &dal->bellek;
	if (p2->zaman_cizgisi_sayisi == 0u) {
		return 0u;
	}

	for (ti = p2->zaman_cizgisi_sayisi; ti > 0u; ti--) {
		const echo_zincir_halkasi *h = zc_halka_al(p2, ti - 1u);
		if (h == NULL) {
			continue;
		}
		if (h->tur == ECHO_HALKA_GOZLEM && h->gozlem_mevcut) {
			if (gozlem_gercek_degisim_var_mi(&h->gozlem)) {
				break;
			}
		} else if (h->tur == ECHO_HALKA_HAREKET && h->hareket_mevcut &&
			   hareket_baslangic_mi(&h->hareket)) {
			if (tur_bazli) {
				if (h->hareket.tur == olay->tur) {
					bos_say++;
				}
			} else if (hareket_ayni_mi(&h->hareket, olay)) {
				bos_say++;
			}
		}
	}
	return bos_say;
}

/* ------------------------------------------- Mekanizma 1: Uyanan yollar */

/*
 * Mekanizma 1: Parça 2'den gelen Şu an uyanan zincirler içindeki devam
 * halkalarına (SONRASINDA NE OLMUŞTU?) bakarak şimdiki sahnede daha önce
 * gerçek ekran değişimi üretmiş hareketleri aday havuzuna alır.
 */
static void uyanan_yol_adaylarini_topla(const echo_dal *dal, aday_havuzu *havuz)
{
	const echo_parca2_motor *p2;
	const echo_hatirlama_sonucu *hat;
	size_t ui;

	if (dal == NULL || havuz == NULL) {
		return;
	}
	p2 = &dal->bellek;
	hat = &p2->son_hatirlama;

	for (ui = 0; ui < hat->uyanan_sayisi; ui++) {
		const echo_uyanan_zincir *u = &hat->uyananlar[ui];
		const echo_deneyim_zinciri *z;
		const echo_zincir_halkasi *eski_h = NULL;
		size_t ti_eski;
		size_t hi_bas;
		size_t hi;
		int zincirden_bulundu = 0;

		if (u->zincir_indisi >= p2->zincir_sayisi) {
			continue;
		}
		z = &p2->zincirler[u->zincir_indisi];
		ti_eski = zc_halka_konumu(p2, u->en_yakin_halka_no);
		if (ti_eski < p2->zaman_cizgisi_sayisi) {
			eski_h = zc_halka_al(p2, ti_eski);
		}
		if (eski_h == NULL && u->en_yakin_halka_indisi < z->halka_sayisi) {
			eski_h = &z->halkalar[u->en_yakin_halka_indisi];
		}
		if (eski_h == NULL || !eski_h->gozlem_mevcut) {
			continue;
		}

		/*
		 * 1. Önce uyanan zincirin kendi içindeki devam halkalarını tara.
		 * Dallanmış zincirde başlangıç bağlamı önceki zincirden geliyorsa
		 * 0. halkadan, aynı zincirde ise en_yakin_halka_indisi + 1'den başla.
		 */
		if (z->baslangic_baglam_halka_var &&
		    (z->halka_sayisi == 0u || z->halkalar[0].halka_no != u->en_yakin_halka_no)) {
			hi_bas = 0u;
		} else {
			hi_bas = u->en_yakin_halka_indisi + 1u;
		}

		for (hi = hi_bas; hi < z->halka_sayisi; hi++) {
			const echo_zincir_halkasi *hh = &z->halkalar[hi];
			const echo_zincir_halkasi *sonraki_g = NULL;
			double degisim = 0.0;
			int gercek_degisim = 0;
			size_t nh_i;

			/* Başka bir sahneye geçildiyse bu uyanan anın devamı bitmiştir */
			if (hh->tur == ECHO_HALKA_GOZLEM && hh->gozlem_mevcut) {
				if (echo_parca2_sahne_baska_baglam_mi(
					&eski_h->gozlem.genel_sahne,
					&hh->gozlem.genel_sahne)) {
					break;
				}
				continue;
			}
			if (hh->tur != ECHO_HALKA_HAREKET || !hh->hareket_mevcut ||
			    !hareket_baslangic_mi(&hh->hareket)) {
				continue;
			}

			/* Bu hareketin geriye dönük zenginleştirmesinde gerçek değişim var mı? */
			if (hh->zenginlestirme_sayisi > 0u) {
				size_t zi_k;
				for (zi_k = 0; zi_k < hh->zenginlestirme_sayisi; zi_k++) {
					const echo_zenginlestirme_kaydi *zk =
						&hh->zenginlestirmeler[zi_k];
					if (zk->referansa_gore_degisen_px > 0ULL) {
						uint64_t top_px =
							(uint64_t)eski_h->gozlem.genel_sahne.genislik *
							(uint64_t)eski_h->gozlem.genel_sahne.yukseklik;
						double oran = (top_px > 0ULL)
							? ((double)zk->referansa_gore_degisen_px /
							   (double)top_px)
							: 1.0;
						if (oran > 1.0) oran = 1.0;
						if (oran > degisim) degisim = oran;
						gercek_degisim = 1;
					}
				}
			}

			/* Bu hareketten sonra gelen gözlem halkasında gerçek ekran değişimi ara */
			for (nh_i = hi + 1u; nh_i < z->halka_sayisi; nh_i++) {
				const echo_zincir_halkasi *nh = &z->halkalar[nh_i];
				if (nh->tur == ECHO_HALKA_GOZLEM && nh->gozlem_mevcut) {
					double d_pkt = gozlem_degisim_orani(&nh->gozlem);
					double d_sahne = iki_sahne_degisim_orani(
						&eski_h->gozlem.genel_sahne,
						&nh->gozlem.genel_sahne);
					if (gozlem_gercek_degisim_var_mi(&nh->gozlem) ||
					    echo_parca2_sahne_baska_baglam_mi(
						&eski_h->gozlem.genel_sahne,
						&nh->gozlem.genel_sahne)) {
						gercek_degisim = 1;
						if (d_pkt > degisim) degisim = d_pkt;
						if (d_sahne > degisim) degisim = d_sahne;
						sonraki_g = nh;
						break;
					}
				}
			}

			if (gercek_degisim) {
				(void)aday_havuzuna_ekle(
					havuz, &hh->hareket,
					ECHO_ADAY_HATIRLANAN_YOL,
					u->zincir_no,
					hh->halka_no,
					(sonraki_g != NULL) ? sonraki_g->halka_no : 0ULL,
					degisim,
					u->ham_yakinlik_derecesi,
					0.0);
				zincirden_bulundu = 1;
			}
		}

		/*
		 * 2. Küresel zaman çizgisi taraması: tek sürekli akışta hareket -> farklı
		 * sahne geçişi sonraki zincire düştüyse (ör. A -> hareket -> B -> C -> A),
		 * eski_h anından hemen sonraki devam hareketini küresel zaman çizgisinden oku.
		 */
		if (!zincirden_bulundu && ti_eski + 1u < p2->zaman_cizgisi_sayisi) {
			size_t ti;
			size_t ti_son = (p2->zaman_cizgisi_sayisi > 0u)
				? (p2->zaman_cizgisi_sayisi - 1u) : 0u;
			for (ti = ti_eski + 1u; ti < ti_son; ti++) {
				const echo_zincir_halkasi *th = zc_halka_al(p2, ti);
				size_t nt;
				if (th == NULL) {
					continue;
				}
				if (th->tur == ECHO_HALKA_GOZLEM && th->gozlem_mevcut) {
					if (echo_parca2_sahne_baska_baglam_mi(
						&eski_h->gozlem.genel_sahne,
						&th->gozlem.genel_sahne)) {
						break;
					}
					continue;
				}
				if (th->tur != ECHO_HALKA_HAREKET || !th->hareket_mevcut ||
				    !hareket_baslangic_mi(&th->hareket)) {
					continue;
				}
				for (nt = ti + 1u; nt <= ti_son; nt++) {
					const echo_zincir_halkasi *nh = zc_halka_al(p2, nt);
					if (nh == NULL) {
						continue;
					}
					if (nh->tur == ECHO_HALKA_GOZLEM && nh->gozlem_mevcut) {
						if (gozlem_gercek_degisim_var_mi(&nh->gozlem) ||
						    echo_parca2_sahne_baska_baglam_mi(
							&eski_h->gozlem.genel_sahne,
							&nh->gozlem.genel_sahne)) {
							double d_pkt = gozlem_degisim_orani(&nh->gozlem);
							double d_sahne = iki_sahne_degisim_orani(
								&eski_h->gozlem.genel_sahne,
								&nh->gozlem.genel_sahne);
							double deg = (d_pkt > d_sahne) ? d_pkt : d_sahne;
							(void)aday_havuzuna_ekle(
								havuz, &th->hareket,
								ECHO_ADAY_HATIRLANAN_YOL,
								u->zincir_no,
								th->halka_no,
								nh->halka_no,
								deg,
								u->ham_yakinlik_derecesi,
								0.0);
							break;
						}
					}
				}
			}
		}
	}
}

/*
 * Enkazdan deneme havuzu: Parça 2'deki TÜM geçmiş zincirlerde (başka sahnelerde
 * dâhil, hiçbirini silmeden) gerçek ekran değişimi üretmiş hareketleri toplar;
 * mevcut sahneye olan ham yapısal yakınlığı da doğrudan Parça 2'den okur.
 */
static void enkaz_adaylarini_topla(const echo_dal *dal,
				   const echo_algi_paketi *son_pkt,
				   aday_havuzu *havuz,
				   const echo_el_olayi *haric_hareket_opsiyonel)
{
	const echo_parca2_motor *p2;
	size_t zi;

	if (dal == NULL || havuz == NULL) {
		return;
	}
	p2 = &dal->bellek;

	for (zi = 0; zi < p2->zincir_sayisi; zi++) {
		const echo_deneyim_zinciri *z = &p2->zincirler[zi];
		const echo_zincir_halkasi *onceki_g = NULL;
		size_t hi;

		for (hi = 0; hi < z->halka_sayisi; hi++) {
			const echo_zincir_halkasi *h = &z->halkalar[hi];
			const echo_zincir_halkasi *sonraki_g = NULL;
			double degisim = 0.0;
			double yakinlik = 0.0;
			int gercek_degisim = 0;
			size_t nh_i;

			if (h->tur == ECHO_HALKA_GOZLEM && h->gozlem_mevcut) {
				onceki_g = h;
				continue;
			}
			if (h->tur != ECHO_HALKA_HAREKET || !h->hareket_mevcut ||
			    !hareket_baslangic_mi(&h->hareket)) {
				continue;
			}
			if (haric_hareket_opsiyonel != NULL &&
			    hareket_ayni_mi(&h->hareket, haric_hareket_opsiyonel)) {
				continue;
			}

			if (h->zenginlestirme_sayisi > 0u) {
				size_t k;
				for (k = 0; k < h->zenginlestirme_sayisi; k++) {
					if (h->zenginlestirmeler[k].referansa_gore_degisen_px > 0ULL) {
						double oran = 1.0;
						if (onceki_g != NULL && onceki_g->gozlem_mevcut) {
							uint64_t top_px =
								(uint64_t)onceki_g->gozlem.genel_sahne.genislik *
								(uint64_t)onceki_g->gozlem.genel_sahne.yukseklik;
							if (top_px > 0ULL) {
								oran = (double)h->zenginlestirmeler[k].referansa_gore_degisen_px /
								       (double)top_px;
								if (oran > 1.0) oran = 1.0;
							}
						}
						if (oran > degisim) degisim = oran;
						gercek_degisim = 1;
					}
				}
			}

			for (nh_i = hi + 1u; nh_i < z->halka_sayisi; nh_i++) {
				const echo_zincir_halkasi *nh = &z->halkalar[nh_i];
				if (nh->tur == ECHO_HALKA_HAREKET) {
					break;
				}
				if (nh->tur == ECHO_HALKA_GOZLEM && nh->gozlem_mevcut) {
					if (gozlem_gercek_degisim_var_mi(&nh->gozlem) ||
					    (onceki_g != NULL && onceki_g->gozlem_mevcut &&
					     echo_parca2_sahne_baska_baglam_mi(
						&onceki_g->gozlem.genel_sahne,
						&nh->gozlem.genel_sahne))) {
						double d_pkt = gozlem_degisim_orani(&nh->gozlem);
						double d_sahne = (onceki_g != NULL && onceki_g->gozlem_mevcut)
							? iki_sahne_degisim_orani(
								&onceki_g->gozlem.genel_sahne,
								&nh->gozlem.genel_sahne)
							: 0.0;
						if (d_pkt > degisim) degisim = d_pkt;
						if (d_sahne > degisim) degisim = d_sahne;
						sonraki_g = nh;
						gercek_degisim = 1;
						break;
					}
				}
			}

			if (gercek_degisim) {
				if (son_pkt != NULL && onceki_g != NULL && onceki_g->gozlem_mevcut) {
					echo_yakinlik_olcusu yo = echo_parca2_icerik_yakinligi(
						&onceki_g->gozlem.genel_sahne,
						&son_pkt->genel_sahne);
					yakinlik = yo.ham_yakinlik_derecesi;
				}
				(void)aday_havuzuna_ekle(
					havuz, &h->hareket,
					ECHO_ADAY_ENKAZDAN,
					z->zincir_no,
					h->halka_no,
					(sonraki_g != NULL) ? sonraki_g->halka_no : 0ULL,
					degisim,
					yakinlik,
					0.0);
			}
		}
	}
}

/* --------------------- PRNG'siz görsel-yapısal hedef ve hareket çıkarımı */

/*
 * Yalnızca ekranda hiçbir değişen bölge ve hiçbir yapısal köşe noktası yoksa
 * (tamamen düz boş ekran) saf 2'lik orta nokta bölümüyle (1/2, 1/4, 3/4...)
 * ekranda sistematik konum üretir. PRNG veya sihirli sabit içermez.
 */
static int32_t ikili_orta_nokta(uint64_t sira, int32_t boyut)
{
	uint64_t n = sira + 1ULL;
	uint64_t pay = 0ULL;
	uint64_t payda = 1ULL;
	int32_t konum;

	if (boyut <= 1) {
		return 0;
	}
	while (n > 0ULL) {
		pay = (pay << 1) | (n & 1ULL);
		payda <<= 1;
		n >>= 1;
	}
	konum = (int32_t)((pay * (uint64_t)boyut) / payda);
	if (konum < 0) konum = 0;
	if (konum >= boyut) konum = boyut - 1;
	return konum;
}

static void dortlu_agac_konumu(uint64_t adim, int32_t w, int32_t h,
			       int32_t *out_x, int32_t *out_y)
{
	uint64_t nx = 0ULL;
	uint64_t ny = 0ULL;
	uint64_t bit_x = 0ULL;
	uint64_t bit_y = 0ULL;
	uint64_t k = adim;
	int eksen = 0;

	while (k > 0ULL) {
		if (eksen == 0) {
			nx |= (k & 1ULL) << bit_x;
			bit_x++;
		} else {
			ny |= (k & 1ULL) << bit_y;
			bit_y++;
		}
		k >>= 1;
		eksen ^= 1;
	}
	*out_x = ikili_orta_nokta(nx, w);
	*out_y = ikili_orta_nokta(ny, h);
}

/*
 * Parça 1'in gerçek görsel yapısından (önce değişen bölgelerin ağırlık
 * merkezleri, ardından yapısal köşe/anahtar noktalar) sahnede en az denenmiş
 * ve en belirgin gerçek ekran konumunu çıkarır (sıfır PRNG).
 */
static void gorsel_hedef_sec(const echo_parca3_motor *m,
			     const echo_dal *dal,
			     const echo_algi_paketi *son_pkt,
			     const aday_havuzu *mevcut_havuz,
			     int32_t *out_x,
			     int32_t *out_y,
			     double *out_onem)
{
	int32_t w = (m->ekran_genislik > 0) ? m->ekran_genislik : 1920;
	int32_t h = (m->ekran_yukseklik > 0) ? m->ekran_yukseklik : 1200;
	int bulundu = 0;
	int32_t en_x = w / 2;
	int32_t en_y = h / 2;
	double en_skor = -1.0;
	double en_ham_onem = 0.0;
	size_t i;

	if (son_pkt != NULL) {
		/* 1. Parça 1'in yakaladığı gerçek değişen bölgeler */
		if (son_pkt->degisen_parca_sayisi > 0u && son_pkt->degisen_parcalar != NULL) {
			double maks_e = 0.0;
			for (i = 0; i < son_pkt->degisen_parca_sayisi; i++) {
				const echo_degisen_parca *dp = &son_pkt->degisen_parcalar[i];
				double e = (double)dp->degisen_piksel_sayisi *
					   (1.0 + dp->degisim_siddeti);
				if (e > maks_e) maks_e = e;
			}
			for (i = 0; i < son_pkt->degisen_parca_sayisi; i++) {
				const echo_degisen_parca *dp = &son_pkt->degisen_parcalar[i];
				int32_t cx = dp->x + dp->genislik / 2;
				int32_t cy = dp->y + dp->yukseklik / 2;
				echo_el_olayi aday_ev;
				size_t tekrar;
				double e;
				double norm_e;
				double skor;

				if (cx < 0) cx = 0;
				if (cy < 0) cy = 0;
				if (cx >= w) cx = w - 1;
				if (cy >= h) cy = h - 1;

				memset(&aday_ev, 0, sizeof(aday_ev));
				aday_ev.tur = ECHO_EL_MOVE_ABS;
				aday_ev.a = cx;
				aday_ev.b = cy;
				if (havuzda_hareket_var_mi(mevcut_havuz, &aday_ev)) {
					continue;
				}

				tekrar = sahne_ici_koordinat_tekrari(dal, cx, cy);
				e = (double)dp->degisen_piksel_sayisi * (1.0 + dp->degisim_siddeti);
				norm_e = (maks_e > 0.0) ? (e / maks_e) : 1.0;
				skor = (1.0 + norm_e) / (1.0 + (double)tekrar);
				if (!bulundu || skor > en_skor) {
					bulundu = 1;
					en_skor = skor;
					en_ham_onem = norm_e;
					en_x = cx;
					en_y = cy;
				}
			}
		}

		/* 2. Parça 1'in gerçek çözünürlüklü yapısal köşe / anahtar noktaları */
		if (son_pkt->genel_sahne.anahtar_nokta_sayisi > 0u &&
		    son_pkt->genel_sahne.anahtar_noktalar != NULL) {
			double maks_k = 0.0;
			for (i = 0; i < son_pkt->genel_sahne.anahtar_nokta_sayisi; i++) {
				const echo_anahtar_nokta *an =
					&son_pkt->genel_sahne.anahtar_noktalar[i];
				double e = (double)an->kose_tepkisi * (1.0 + (double)an->yerel_kontrast);
				if (e <= 0.0) e = 1.0 + (double)an->yerel_kontrast;
				if (e > maks_k) maks_k = e;
			}
			for (i = 0; i < son_pkt->genel_sahne.anahtar_nokta_sayisi; i++) {
				const echo_anahtar_nokta *an =
					&son_pkt->genel_sahne.anahtar_noktalar[i];
				int32_t kx = an->x;
				int32_t ky = an->y;
				echo_el_olayi aday_ev;
				size_t tekrar;
				double e;
				double norm_k;
				double skor;

				if (kx < 0) kx = 0;
				if (ky < 0) ky = 0;
				if (kx >= w) kx = w - 1;
				if (ky >= h) ky = h - 1;

				memset(&aday_ev, 0, sizeof(aday_ev));
				aday_ev.tur = ECHO_EL_MOVE_ABS;
				aday_ev.a = kx;
				aday_ev.b = ky;
				if (havuzda_hareket_var_mi(mevcut_havuz, &aday_ev)) {
					continue;
				}

				tekrar = sahne_ici_koordinat_tekrari(dal, kx, ky);
				e = (double)an->kose_tepkisi * (1.0 + (double)an->yerel_kontrast);
				if (e <= 0.0) e = 1.0 + (double)an->yerel_kontrast;
				norm_k = (maks_k > 0.0) ? (e / maks_k) : 1.0;
				skor = norm_k / (1.0 + (double)tekrar);
				if (!bulundu || skor > en_skor) {
					bulundu = 1;
					en_skor = skor;
					en_ham_onem = norm_k;
					en_x = kx;
					en_y = ky;
				}
			}
		}
	}

	/* 3. Tamamen düz / algısız sahnede saf geometrik ikili bölüm */
	if (!bulundu) {
		uint64_t adim = (dal != NULL) ? (uint64_t)dal->karar_sayisi : 0ULL;
		size_t deneme;
		for (deneme = 0u; deneme < 16u; deneme++) {
			echo_el_olayi aday_ev;
			dortlu_agac_konumu(adim + (uint64_t)deneme, w, h, &en_x, &en_y);
			memset(&aday_ev, 0, sizeof(aday_ev));
			aday_ev.tur = ECHO_EL_MOVE_ABS;
			aday_ev.a = en_x;
			aday_ev.b = en_y;
			if (!havuzda_hareket_var_mi(mevcut_havuz, &aday_ev) &&
			    sahne_ici_koordinat_tekrari(dal, en_x, en_y) == 0u) {
				break;
			}
		}
		en_ham_onem = 0.0;
	}

	if (out_x != NULL) *out_x = en_x;
	if (out_y != NULL) *out_y = en_y;
	if (out_onem != NULL) *out_onem = en_ham_onem;
}

/*
 * Belirli bir donanım hareket türünde PRNG'siz, Parça 1 görsel yapısına ve
 * dalın kendi karar doygunluğuna dayalı geçerli ham El olayı üretir.
 */
static echo_el_olayi tur_icin_yapisal_hareket_sec(const echo_parca3_motor *m,
						  const echo_dal *dal,
						  const echo_algi_paketi *son_pkt,
						  const aday_havuzu *mevcut_havuz,
						  echo_el_komut_turu tur,
						  double *out_onem)
{
	static const echo_el_buton BUTONLAR[3] = {
		ECHO_EL_BTN_SOL,
		ECHO_EL_BTN_SAG,
		ECHO_EL_BTN_ORTA
	};
	static const int32_t YON_X[8] = { 0,  1, 1, 1, 0, -1, -1, -1 };
	static const int32_t YON_Y[8] = {-1, -1, 0, 1, 1,  1,  0, -1 };
	echo_el_olayi olay;
	int32_t w = (m->ekran_genislik > 0) ? m->ekran_genislik : 1920;
	int32_t h = (m->ekran_yukseklik > 0) ? m->ekran_yukseklik : 1200;
	double onem = 0.0;

	memset(&olay, 0, sizeof(olay));
	olay.tur = tur;

	switch (tur) {
	case ECHO_EL_MOVE_ABS: {
		int32_t hx = 0;
		int32_t hy = 0;
		gorsel_hedef_sec(m, dal, son_pkt, mevcut_havuz, &hx, &hy, &onem);
		olay.a = hx;
		olay.b = hy;
		break;
	}

	case ECHO_EL_MOVE_REL: {
		int32_t cur_x = (dal != NULL && dal->imlec_biliniyor) ? dal->son_imlec_x : (w / 2);
		int32_t cur_y = (dal != NULL && dal->imlec_biliniyor) ? dal->son_imlec_y : (h / 2);
		int32_t hx = 0;
		int32_t hy = 0;
		int32_t dx;
		int32_t dy;

		gorsel_hedef_sec(m, dal, son_pkt, NULL, &hx, &hy, &onem);
		dx = hx - cur_x;
		dy = hy - cur_y;
		if (dx != 0 || dy != 0) {
			echo_el_olayi aday_ev;
			memset(&aday_ev, 0, sizeof(aday_ev));
			aday_ev.tur = ECHO_EL_MOVE_REL;
			aday_ev.a = dx;
			aday_ev.b = dy;
			if (!havuzda_hareket_var_mi(mevcut_havuz, &aday_ev) &&
			    sahne_ici_hareket_tekrari(dal, &aday_ev) == 0u) {
				olay.a = dx;
				olay.b = dy;
				break;
			}
		}

		/* Hedef imleçle örtüşüyorsa en az denenmiş geometrik yöne geç */
		{
			int32_t kisa = (w < h) ? w : h;
			int32_t adim = (kisa >= 8) ? (kisa / 8) : 1;
			size_t en_iyi_yi = 0u;
			size_t en_az_sahne = SIZE_MAX;
			size_t en_az_top = SIZE_MAX;
			size_t yi;

			for (yi = 0u; yi < 8u; yi++) {
				echo_el_olayi deneme;
				size_t st;
				size_t tt;
				memset(&deneme, 0, sizeof(deneme));
				deneme.tur = ECHO_EL_MOVE_REL;
				deneme.a = YON_X[yi] * adim;
				deneme.b = YON_Y[yi] * adim;
				if (havuzda_hareket_var_mi(mevcut_havuz, &deneme)) {
					continue;
				}
				st = sahne_ici_hareket_tekrari(dal, &deneme);
				tt = toplam_hareket_tekrari(dal, &deneme);
				if (st < en_az_sahne || (st == en_az_sahne && tt < en_az_top)) {
					en_az_sahne = st;
					en_az_top = tt;
					en_iyi_yi = yi;
				}
			}
			olay.a = YON_X[en_iyi_yi] * adim;
			olay.b = YON_Y[en_iyi_yi] * adim;
		}
		break;
	}

	case ECHO_EL_BTN_DOWN: {
		size_t bi;
		echo_el_buton sec_b = ECHO_EL_BTN_SOL;
		size_t en_az_sahne = SIZE_MAX;
		size_t en_az_top = SIZE_MAX;
		int bulundu = 0;

		for (bi = 0u; bi < 3u; bi++) {
			echo_el_olayi deneme;
			size_t st;
			size_t tt;
			memset(&deneme, 0, sizeof(deneme));
			deneme.tur = ECHO_EL_BTN_DOWN;
			deneme.buton = BUTONLAR[bi];
			if (havuzda_hareket_var_mi(mevcut_havuz, &deneme)) {
				continue;
			}
			st = sahne_ici_hareket_tekrari(dal, &deneme);
			tt = toplam_hareket_tekrari(dal, &deneme);
			if (!bulundu || st < en_az_sahne ||
			    (st == en_az_sahne && tt < en_az_top)) {
				bulundu = 1;
				en_az_sahne = st;
				en_az_top = tt;
				sec_b = BUTONLAR[bi];
			}
		}
		olay.buton = sec_b;
		break;
	}

	case ECHO_EL_KEY_DOWN: {
		size_t ki;
		int32_t sec_k = ETKILESIM_TUS_KODLARI[0];
		size_t en_az_sahne = SIZE_MAX;
		size_t en_az_top = SIZE_MAX;
		int bulundu = 0;

		for (ki = 0u; ki < ETKILESIM_TUS_SAYISI; ki++) {
			echo_el_olayi deneme;
			size_t st;
			size_t tt;
			memset(&deneme, 0, sizeof(deneme));
			deneme.tur = ECHO_EL_KEY_DOWN;
			deneme.a = ETKILESIM_TUS_KODLARI[ki];
			if (havuzda_hareket_var_mi(mevcut_havuz, &deneme)) {
				continue;
			}
			st = sahne_ici_hareket_tekrari(dal, &deneme);
			tt = toplam_hareket_tekrari(dal, &deneme);
			if (!bulundu || st < en_az_sahne ||
			    (st == en_az_sahne && tt < en_az_top)) {
				bulundu = 1;
				en_az_sahne = st;
				en_az_top = tt;
				sec_k = ETKILESIM_TUS_KODLARI[ki];
			}
		}
		olay.a = sec_k;
		break;
	}

	default: {
		int32_t hx = 0;
		int32_t hy = 0;
		olay.tur = ECHO_EL_MOVE_ABS;
		gorsel_hedef_sec(m, dal, son_pkt, mevcut_havuz, &hx, &hy, &onem);
		olay.a = hx;
		olay.b = hy;
		break;
	}
	}

	echo_el_olay_metin(&olay, olay.ham_metin, sizeof(olay.ham_metin));
	if (out_onem != NULL) {
		*out_onem = onem;
	}
	return olay;
}

/* ------------------------------------------- Mekanizma 3: Sabit eşiksiz gerilim */

/*
 * Sabit eşiksiz, katsayısız, süre varsayımsız ve PRNG'siz göreli gerilim ve
 * kopuş tetikleyicisi:
 *   - Sistemin kendi geçmişinde değişim öncesinde yaşadığı ortalama boş adım
 *     sayısı: ort_adim = toplam_seri_uzunlugu / tamamlanan_seri_sayisi
 *   - Güncel kesintisiz durgunluk kendi geçmiş çözüm ortalamasını aştığında
 *     (ardisik_bos_adim * tamamlanan_seri_sayisi > toplam_seri_uzunlugu
 *      veya süre ekseninde aynısı) zar atmadan doğrudan Kopuşa geçer.
 *   - Henüz hiç değişim görülmemiş soğuk başlangıçta (tamamlanan_seri_sayisi == 0)
 *     4 donanım hareket türünün tamamı karşılıksız geçtiğinde Kopuş tetiklenir.
 */
static double goreli_gerilim_hesapla(const echo_ritim_dagilimi *r,
				     double *gecmis_ortalama_cikti,
				     int *kopus_tetiklendi_cikti)
{
	double mu_bos_duz;
	double g_adim;
	double gerilim;
	int kopus = 0;

	if (r == NULL) {
		if (gecmis_ortalama_cikti != NULL) *gecmis_ortalama_cikti = 0.0;
		if (kopus_tetiklendi_cikti != NULL) *kopus_tetiklendi_cikti = 0;
		return 0.0;
	}

	mu_bos_duz = ((double)r->toplam_seri_uzunlugu + 1.0) /
		     ((double)r->tamamlanan_seri_sayisi + 1.0);
	if (gecmis_ortalama_cikti != NULL) {
		*gecmis_ortalama_cikti = (r->tamamlanan_seri_sayisi > 0ULL)
			? ((double)r->toplam_seri_uzunlugu / (double)r->tamamlanan_seri_sayisi)
			: 0.0;
	}

	if (r->ardisik_bos_adim == 0ULL) {
		if (kopus_tetiklendi_cikti != NULL) *kopus_tetiklendi_cikti = 0;
		return 0.0;
	}

	g_adim = (double)r->ardisik_bos_adim /
		 ((double)r->ardisik_bos_adim + mu_bos_duz);

	if (r->tamamlanan_seri_sayisi > 0ULL &&
	    r->toplam_durgun_ns > 0ULL &&
	    r->ardisik_bos_ns > 0ULL) {
		double mu_sure = (double)r->toplam_durgun_ns /
				 (double)r->tamamlanan_seri_sayisi;
		double g_sure = (double)r->ardisik_bos_ns /
				((double)r->ardisik_bos_ns + mu_sure);
		gerilim = (g_adim + g_sure) / 2.0;
	} else {
		gerilim = g_adim;
	}

	if (r->tamamlanan_seri_sayisi > 0ULL) {
		int adim_asti = ((double)r->ardisik_bos_adim *
				 (double)r->tamamlanan_seri_sayisi >
				 (double)r->toplam_seri_uzunlugu) ? 1 : 0;
		int sure_asti = (r->toplam_durgun_ns > 0ULL &&
				 r->ardisik_bos_ns > 0ULL &&
				 (double)r->ardisik_bos_ns *
				 (double)r->tamamlanan_seri_sayisi >
				 (double)r->toplam_durgun_ns) ? 1 : 0;
		kopus = (adim_asti || sure_asti) ? 1 : 0;
	} else {
		/* Soğuk başlangıç: tüm donanım hareket türleri (4) yanıt vermezse kop */
		kopus = (r->ardisik_bos_adim >= (uint64_t)TUM_MOTOR_TUR_SAYISI) ? 1 : 0;
	}

	if (kopus_tetiklendi_cikti != NULL) {
		*kopus_tetiklendi_cikti = kopus;
	}
	return gerilim;
}

/* --------------------- Mekanizma 2: Gerilim & doygunlukla dinamik çekiş */

/*
 * PRNG zar atma ve küresel sayaç tablosu olmadan, yaşayan Parça 2 zincir
 * rezonansı ve mevcut sahne içi doygunluk yorgunluğuyla aday seçimi:
 *   1. Hafıza / zincir rezonansı (yalnız yaşayan Parça 2 zincirlerinden):
 *      m_i = tekrar_sayisi * (ham_yakinlik > 0 ? ham_yakinlik : 1)
 *      r_yol(i) = (m_i + ort_m) / toplam_j(m_j + ort_m)
 *   2. Gözlenen gerçek ekran değişimi (yalnız ilgili zincir halkalarından):
 *      d_i = gozlenen_degisim_orani
 *      r_etki(i) = (d_i + ort_d) / toplam_j(d_j + ort_d)
 *   3. Eşit bileşenli taban çekiş (sabit katsayı yok):
 *      taban(i) = (r_yol(i) + r_etki(i)) / 2
 *   4. Sahne içi doygunluk / sinaptik yorgunluk direnci (sabit sönümleme yok):
 *      etkin_cekis(i) = taban(i) / (1 + doygunluk_yuku(i))
 *   5. Havuzu etkin çekişe göre büyükten küçüğe sıralar; en yüksek etkin
 *      çekişli aday (eşitlikte en görsel belirgin / en uzun süredir seçilmemiş)
 *      doğrudan 0. sıraya geçer. Doygunluk nedeniyle tek sabit cevaba kilitlenmez.
 */
static size_t gerilim_doygunluk_cekis_sec(const echo_dal *dal, aday_havuzu *havuz)
{
	size_t i;
	size_t j;
	size_t k;
	double m_top = 0.0;
	double d_top = 0.0;
	double ort_m;
	double ort_d;
	double payda_m = 0.0;
	double payda_d = 0.0;
	double toplam_w = 0.0;
	double *m_deger = NULL;
	double *d_deger = NULL;
	size_t *mesafeler = NULL;

	if (havuz == NULL || havuz->sayi == 0u) {
		return 0u;
	}
	k = havuz->sayi;
	m_deger = (double *)calloc(k, sizeof(double));
	d_deger = (double *)calloc(k, sizeof(double));
	mesafeler = (size_t *)calloc(k, sizeof(size_t));
	if (m_deger == NULL || d_deger == NULL || mesafeler == NULL) {
		free(m_deger);
		free(d_deger);
		free(mesafeler);
		for (i = 0; i < k; i++) {
			havuz->ogeler[i].goreli_agirlik = 1.0 / (double)k;
			havuz->ogeler[i].cekis_payi = 1.0 / (double)k;
		}
		return 0u;
	}

	for (i = 0; i < k; i++) {
		echo_karar_adayi *a = &havuz->ogeler[i];
		size_t sahne_tekrar;
		size_t bos_tekrar;

		if (a->koken == ECHO_ADAY_HATIRLANAN_YOL || a->koken == ECHO_ADAY_ENKAZDAN) {
			double yak = (a->ham_yakinlik > 0.0) ? a->ham_yakinlik : 1.0;
			m_deger[i] = (double)a->tekrar_sayisi * yak;
			d_deger[i] = a->gozlenen_degisim_orani;
			sahne_tekrar = sahne_ici_hareket_tekrari(dal, &a->hareket);
			bos_tekrar = kuyrukta_bos_hareket_sayisi(dal, &a->hareket, 0);
		} else {
			m_deger[i] = 0.0;
			d_deger[i] = 0.0;
			sahne_tekrar = sahne_ici_kesif_tur_tekrari(dal, a->hareket.tur);
			bos_tekrar = kuyrukta_bos_hareket_sayisi(dal, &a->hareket, 1);
		}

		a->doygunluk_yuku = sahne_tekrar + bos_tekrar;
		mesafeler[i] = son_kullanim_mesafesi(dal, &a->hareket);
		m_top += m_deger[i];
		d_top += d_deger[i];
	}

	ort_m = (m_top > 0.0) ? (m_top / (double)k) : 1.0;
	ort_d = (d_top > 0.0) ? (d_top / (double)k) : 1.0;

	for (i = 0; i < k; i++) {
		payda_m += (m_deger[i] + ort_m);
		payda_d += (d_deger[i] + ort_d);
	}

	for (i = 0; i < k; i++) {
		echo_karar_adayi *a = &havuz->ogeler[i];
		double r_yol = (m_deger[i] + ort_m) / payda_m;
		double r_etki = (d_deger[i] + ort_d) / payda_d;
		double taban = (r_yol + r_etki) / 2.0;
		double direnc = 1.0 + (double)a->doygunluk_yuku;
		double w = taban / direnc;

		if (w <= 0.0) {
			w = 1.0 / (double)k;
		}
		a->goreli_agirlik = w;
		toplam_w += w;
	}

	for (i = 0; i < k; i++) {
		havuz->ogeler[i].cekis_payi = havuz->ogeler[i].goreli_agirlik / toplam_w;
	}

	/*
	 * Kararlı sıralama (etkin çekiş büyükten küçüğe):
	 *   1. Yüksek etkin çekiş (`goreli_agirlik`)
	 *   2. Eşitlikte yüksek görsel belirginlik (`gorsel_onem`)
	 *   3. Eşitlikte en uzun süredir seçilmemiş aday (`mesafeler`)
	 */
	for (i = 0; i < k; i++) {
		size_t en_iyi = i;
		for (j = i + 1u; j < k; j++) {
			double fark = havuz->ogeler[j].goreli_agirlik -
				      havuz->ogeler[en_iyi].goreli_agirlik;
			int daha_iyi = 0;
			if (fark > 1e-12) {
				daha_iyi = 1;
			} else if (fabs(fark) <= 1e-12) {
				double gfark = havuz->ogeler[j].gorsel_onem -
					       havuz->ogeler[en_iyi].gorsel_onem;
				if (gfark > 1e-12) {
					daha_iyi = 1;
				} else if (fabs(gfark) <= 1e-12 &&
					   mesafeler[j] > mesafeler[en_iyi]) {
					daha_iyi = 1;
				}
			}
			if (daha_iyi) {
				en_iyi = j;
			}
		}
		if (en_iyi != i) {
			echo_karar_adayi gec_a = havuz->ogeler[i];
			size_t gec_m = mesafeler[i];
			havuz->ogeler[i] = havuz->ogeler[en_iyi];
			havuz->ogeler[en_iyi] = gec_a;
			mesafeler[i] = mesafeler[en_iyi];
			mesafeler[en_iyi] = gec_m;
		}
	}

	free(m_deger);
	free(d_deger);
	free(mesafeler);
	return 0u;
}

static void tepki_yayinla(echo_parca3_motor *m, const echo_el_olayi *olay)
{
	char satir[128];

	if (m == NULL || m->tepki_kancasi == NULL || olay == NULL ||
	    !hareket_baslangic_mi(olay)) {
		return;
	}
	if (echo_parca3_el_komut_bicimle(olay, satir, sizeof(satir)) == 0) {
		m->tepki_kancasi(m->tepki_baglami, ECHO_KANAL_TEPKI, satir);
	}
	if (echo_parca3_el_birakma_komutu_bicimle(olay, satir, sizeof(satir)) == 0) {
		m->tepki_kancasi(m->tepki_baglami, ECHO_KANAL_TEPKI, satir);
	}
}

/* ----------------------------------------------------- yaşam döngüsü ve API */

int echo_parca3_baslat(echo_parca3_motor *m,
		       int32_t ekran_genislik,
		       int32_t ekran_yukseklik,
		       echo_akis_modu akis_modu)
{
	echo_zaman bas;
	echo_dal *kok;

	if (m == NULL || ekran_genislik <= 0 || ekran_yukseklik <= 0) {
		return -1;
	}
	memset(m, 0, sizeof(*m));
	m->ekran_genislik = ekran_genislik;
	m->ekran_yukseklik = ekran_yukseklik;
	m->akis_modu = akis_modu;
	m->sonraki_dal_no = 1ULL;
	m->sonraki_karar_no = 1ULL;

	bas = echo_zaman_simdi();

	m->dallar = (echo_dal *)calloc(4u, sizeof(echo_dal));
	if (m->dallar == NULL) {
		return -1;
	}
	m->dal_kapasitesi = 4u;
	m->dal_sayisi = 1u;
	m->aktif_dal_indisi = 0u;

	kok = &m->dallar[0];
	kok->dal_no = m->sonraki_dal_no++;
	snprintf(kok->ad, sizeof(kok->ad), "Kök dal");
	kok->akis_modu = akis_modu;
	kok->olusturma_zamani = bas;
	kok->son_etkinlik_zamani = bas;
	kok->son_imlec_x = ekran_genislik / 2;
	kok->son_imlec_y = ekran_yukseklik / 2;

	if (echo_parca2_baslat(&kok->bellek, akis_modu) != 0) {
		free(m->dallar);
		memset(m, 0, sizeof(*m));
		return -1;
	}
	return 0;
}

void echo_parca3_yoket(echo_parca3_motor *m)
{
	size_t i;

	if (m == NULL) {
		return;
	}
	for (i = 0; i < m->dal_sayisi; i++) {
		dal_yoket(&m->dallar[i]);
	}
	free(m->dallar);
	memset(m, 0, sizeof(*m));
}

void echo_parca3_tepki_kancasi_tak(echo_parca3_motor *m,
				   echo_tepki_yayin_fn fn,
				   void *baglam)
{
	if (m == NULL) {
		return;
	}
	m->tepki_kancasi = fn;
	m->tepki_baglami = baglam;
}

void echo_parca3_karar_kancasi_tak(echo_parca3_motor *m,
				   echo_parca3_karar_kancasi_fn fn,
				   void *baglam)
{
	if (m == NULL) {
		return;
	}
	m->karar_kancasi = fn;
	m->karar_baglami = baglam;
}

echo_dal *echo_parca3_aktif_dal(echo_parca3_motor *m)
{
	if (m == NULL || m->dal_sayisi == 0u || m->aktif_dal_indisi >= m->dal_sayisi) {
		return NULL;
	}
	return &m->dallar[m->aktif_dal_indisi];
}

const echo_dal *echo_parca3_aktif_dal_salt(const echo_parca3_motor *m)
{
	if (m == NULL || m->dal_sayisi == 0u || m->aktif_dal_indisi >= m->dal_sayisi) {
		return NULL;
	}
	return &m->dallar[m->aktif_dal_indisi];
}

const echo_karar_kaydi *echo_parca3_son_karar(const echo_parca3_motor *m)
{
	const echo_dal *d;

	if (m == NULL || !m->son_karar_var || m->son_karar_dal_indisi >= m->dal_sayisi) {
		return NULL;
	}
	d = &m->dallar[m->son_karar_dal_indisi];
	if (m->son_karar_indisi >= d->karar_sayisi) {
		return NULL;
	}
	return &d->kararlar[m->son_karar_indisi];
}

/* ------------------------------------------- gözlem ve el sinyali işleme */

const echo_zincir_halkasi *echo_parca3_el_hareketi_isle(echo_parca3_motor *m,
							const echo_el_olayi *olay,
							const echo_zaman *zaman_opsiyonel)
{
	echo_dal *dal;
	echo_zaman simdi;
	const echo_zincir_halkasi *h;

	if (m == NULL || olay == NULL || olay->tur == ECHO_EL_BOS) {
		return NULL;
	}
	dal = echo_parca3_aktif_dal(m);
	if (dal == NULL) {
		return NULL;
	}

	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();
	h = echo_parca2_el_hareketi_ekle(&dal->bellek, olay, &simdi);
	if (h != NULL) {
		dal->son_etkinlik_zamani = simdi;
		dal_imlec_guncelle(m, dal, olay);
		if (hareket_baslangic_mi(olay)) {
			dal->bekleyen_hareket_var = 1;
			dal->bekleyen_hareket = *olay;
			hareket_metin_doldur(&dal->bekleyen_hareket);
			dal->bekleyen_hareket_zamani = simdi;
		}
	}
	return h;
}

const echo_zincir_halkasi *echo_parca3_gozlem_isle(echo_parca3_motor *m,
						   const echo_algi_paketi *paket)
{
	echo_dal *dal;
	const echo_zincir_halkasi *onceki_g;
	const echo_zincir_halkasi *h;
	int degisim_var;
	int baglam_degisti = 0;

	if (m == NULL || paket == NULL) {
		return NULL;
	}
	dal = echo_parca3_aktif_dal(m);
	if (dal == NULL) {
		return NULL;
	}

	onceki_g = dalin_son_gozlemi(&dal->bellek);
	degisim_var = gozlem_gercek_degisim_var_mi(paket);
	if (onceki_g != NULL && onceki_g->gozlem_mevcut &&
	    echo_parca2_sahne_baska_baglam_mi(&onceki_g->gozlem.genel_sahne,
					      &paket->genel_sahne)) {
		degisim_var = 1;
		baglam_degisti = 1;
	}

	h = echo_parca2_gozlem_ekle(&dal->bellek, paket);
	if (h == NULL) {
		return NULL;
	}
	dal->son_etkinlik_zamani = paket->zaman;

	/* Yeni sahne veya gerçek ekran değişimi doygunluk penceresini yeniler (silme yok) */
	if (degisim_var || baglam_degisti) {
		dal->son_degisim_karar_indisi = dal->karar_sayisi;
	}

	/* Öncesinde bekleyen bir hareket/karar varsa gerçek ekran etkisini işle */
	if (dal->bekleyen_hareket_var) {
		dal->ritim.toplam_adim_sayisi++;
		if (degisim_var) {
			dal->ritim.degisimli_adim_sayisi++;
			dal->ritim.tamamlanan_seri_sayisi++;
			dal->ritim.toplam_seri_uzunlugu += dal->ritim.ardisik_bos_adim;
			if (dal->ritim.durgunluk_baslangic_var) {
				dal->ritim.toplam_durgun_ns +=
					sure_farki_ns(&dal->ritim.durgunluk_baslangici,
						      &paket->zaman);
			}
			dal->ritim.ardisik_bos_adim = 0ULL;
			dal->ritim.ardisik_bos_ns = 0ULL;
			dal->ritim.durgunluk_baslangic_var = 0;
			dal->son_bos_hareket_var = 0;
		} else {
			dal->ritim.bos_adim_sayisi++;
			if (!dal->ritim.durgunluk_baslangic_var) {
				dal->ritim.durgunluk_baslangic_var = 1;
				dal->ritim.durgunluk_baslangici = dal->bekleyen_hareket_zamani;
			}
			dal->ritim.ardisik_bos_adim++;
			dal->ritim.ardisik_bos_ns =
				sure_farki_ns(&dal->ritim.durgunluk_baslangici,
					      &paket->zaman);
			dal->son_bos_hareket_var = 1;
			dal->son_bos_hareket = dal->bekleyen_hareket;
		}

		dal->bekleyen_hareket_var = 0;
	}

	return h;
}

/* ------------------------------------------- Mekanizma 1 + 2 + 3: Karar ver */

const echo_karar_kaydi *echo_parca3_karar_ver(echo_parca3_motor *m,
					      const echo_algi_paketi *son_paket_opsiyonel,
					      const echo_zaman *zaman_opsiyonel)
{
	echo_dal *dal;
	echo_zaman simdi;
	const echo_algi_paketi *pkt = son_paket_opsiyonel;
	double gerilim;
	double gecmis_ort_bos = 0.0;
	int kopusa_gecti = 0;
	echo_el_komut_turu kopulan_tur = ECHO_EL_BOS;
	aday_havuzu havuz;
	size_t secilen_indis;
	echo_karar_kaydi *kayit;
	size_t i;

	if (m == NULL) {
		return NULL;
	}
	dal = echo_parca3_aktif_dal(m);
	if (dal == NULL) {
		return NULL;
	}
	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	if (pkt == NULL) {
		const echo_zincir_halkasi *sg = dalin_son_gozlemi(&dal->bellek);
		if (sg != NULL && sg->gozlem_mevcut) {
			pkt = &sg->gozlem;
		}
	}

	memset(&havuz, 0, sizeof(havuz));

	/* Sabit eşiksiz, PRNG'siz göreli gerilim ve kopuş değerlendirmesi */
	gerilim = goreli_gerilim_hesapla(&dal->ritim, &gecmis_ort_bos, &kopusa_gecti);
	if (kopusa_gecti) {
		if (dal->son_bos_hareket_var) {
			kopulan_tur = dal->son_bos_hareket.tur;
		} else if (dal->son_karar_hareketi_var) {
			kopulan_tur = dal->son_karar_hareketi.tur;
		} else {
			size_t ti;
			for (ti = dal->bellek.zaman_cizgisi_sayisi; ti > 0u; ti--) {
				const echo_zincir_halkasi *th =
					zc_halka_al(&dal->bellek, ti - 1u);
				if (th != NULL && th->tur == ECHO_HALKA_HAREKET &&
				    th->hareket_mevcut && hareket_baslangic_mi(&th->hareket)) {
					kopulan_tur = th->hareket.tur;
					break;
				}
			}
		}
	}

	if (kopusa_gecti) {
		/*
		 * Kopuş havuzu:
		 *   1. Geçmiş başka zincirlerde gerçek ekran değişimi üretmiş enkaz hareketleri
		 *   2. Karşılıksız kalan hareket türünden FARKLI hareket türlerine görsel-yapısal sıçrama
		 */
		enkaz_adaylarini_topla(dal, pkt, &havuz,
				       dal->son_bos_hareket_var ? &dal->son_bos_hareket : NULL);
		for (i = 0; i < TUM_MOTOR_TUR_SAYISI; i++) {
			if (TUM_MOTOR_TURLERI[i] != kopulan_tur) {
				double onem = 0.0;
				echo_el_olayi yeni_har = tur_icin_yapisal_hareket_sec(
					m, dal, pkt, &havuz, TUM_MOTOR_TURLERI[i], &onem);
				(void)aday_havuzuna_ekle(&havuz, &yeni_har,
							 ECHO_ADAY_KOPUS_TURU,
							 0ULL, 0ULL, 0ULL,
							 0.0, 0.0, onem);
			}
		}
	} else {
		/*
		 * Normal karar havuzu:
		 *   1. Mekanizma 1: Parça 2 uyanan zincirlerinden devam yolları (Hatırlanan yol)
		 *   2. Parça 1 görsel yapısına dayalı 4 donanım hareket türünden keşif adayları
		 */
		uyanan_yol_adaylarini_topla(dal, &havuz);
		for (i = 0; i < TUM_MOTOR_TUR_SAYISI; i++) {
			double onem = 0.0;
			echo_el_olayi kesif_har = tur_icin_yapisal_hareket_sec(
				m, dal, pkt, &havuz, TUM_MOTOR_TURLERI[i], &onem);
			(void)aday_havuzuna_ekle(&havuz, &kesif_har,
						 ECHO_ADAY_KESIF,
						 0ULL, 0ULL, 0ULL,
						 0.0, 0.0, onem);
		}
	}

	/* Güvenlik: havuz asla boş kalamaz */
	if (havuz.sayi == 0u) {
		double onem = 0.0;
		echo_el_olayi yedek = tur_icin_yapisal_hareket_sec(
			m, dal, pkt, &havuz, ECHO_EL_MOVE_ABS, &onem);
		(void)aday_havuzuna_ekle(&havuz, &yedek, ECHO_ADAY_KESIF,
					 0ULL, 0ULL, 0ULL, 0.0, 0.0, onem);
	}

	/* Mekanizma 2: PRNG'siz, sayaç tablosuz gerilim-doygunluk çekiş seçimi */
	secilen_indis = gerilim_doygunluk_cekis_sec(dal, &havuz);

	kayit = dal_karar_ekle(dal);
	if (kayit == NULL) {
		aday_havuzu_yoket(&havuz);
		return NULL;
	}

	{
		const echo_karar_adayi *sec = &havuz.ogeler[secilen_indis];
		char har_metin[96];

		kayit->karar_no = m->sonraki_karar_no++;
		kayit->dal_indisi = m->aktif_dal_indisi;
		kayit->dal_no = dal->dal_no;
		kayit->akis_modu = m->akis_modu;
		kayit->zaman = simdi;
		kayit->hareket_secildi = 1;
		kayit->secilen_hareket = sec->hareket;
		kayit->kaynak_zincir_no = sec->kaynak_zincir_no;
		kayit->kaynak_halka_no = sec->kaynak_halka_no;
		kayit->sonuc_halka_no = sec->sonuc_halka_no;
		kayit->kopulan_hareket_turu = kopulan_tur;
		kayit->secilen_cekis_payi = sec->cekis_payi;
		kayit->goreli_gerilim = gerilim;
		kayit->gecmis_ortalama_bos_adim = gecmis_ort_bos;
		kayit->anlik_ardisik_bos_adim = dal->ritim.ardisik_bos_adim;

		if (sec->koken == ECHO_ADAY_HATIRLANAN_YOL) {
			kayit->durum = ECHO_KARAR_HATIRLANAN_YOL;
		} else if (sec->koken == ECHO_ADAY_ENKAZDAN) {
			kayit->durum = ECHO_KARAR_ENKAZDAN_DENEME;
		} else if (kopusa_gecti) {
			kayit->durum = ECHO_KARAR_KOPUS;
		} else {
			kayit->durum = ECHO_KARAR_KESIF;
		}

		/* Aday havuzunun sahipliğini doğrudan karar kaydına devret (silme/budama yok) */
		kayit->adaylar = havuz.ogeler;
		kayit->aday_sayisi = havuz.sayi;
		havuz.ogeler = NULL;
		havuz.sayi = 0u;
		havuz.kapasite = 0u;

		echo_el_olay_metin(&kayit->secilen_hareket, har_metin, sizeof(har_metin));
		switch (kayit->durum) {
		case ECHO_KARAR_HATIRLANAN_YOL:
			snprintf(kayit->aciklama, sizeof(kayit->aciklama),
				 "Uyanan Zincir #%llu (Halka #%llu) devamından seçildi: %s",
				 (unsigned long long)kayit->kaynak_zincir_no,
				 (unsigned long long)kayit->kaynak_halka_no,
				 har_metin);
			break;
		case ECHO_KARAR_ENKAZDAN_DENEME:
			snprintf(kayit->aciklama, sizeof(kayit->aciklama),
				 "Geçmiş Zincir #%llu (Halka #%llu) enkazından deneniyor: %s",
				 (unsigned long long)kayit->kaynak_zincir_no,
				 (unsigned long long)kayit->kaynak_halka_no,
				 har_metin);
			break;
		case ECHO_KARAR_KOPUS:
			snprintf(kayit->aciklama, sizeof(kayit->aciklama),
				 "Kopuş (%llu boş adım, gerilim %%%.0f): %s -> %s",
				 (unsigned long long)kayit->anlik_ardisik_bos_adim,
				 kayit->goreli_gerilim * 100.0,
				 echo_parca3_hareket_turu_adi(kopulan_tur),
				 echo_parca3_hareket_turu_adi(kayit->secilen_hareket.tur));
			break;
		default:
			snprintf(kayit->aciklama, sizeof(kayit->aciklama),
				 "Görsel yapı ve doygunluk dengesinden (%zu aday) seçildi: %s",
				 kayit->aday_sayisi, har_metin);
			break;
		}

		/* Bir sonraki gözlemde bu kararın gerçek ekran etkisini ölçmek için kaydet */
		dal_imlec_guncelle(m, dal, &kayit->secilen_hareket);
		dal->bekleyen_hareket_var = 1;
		dal->bekleyen_hareket = kayit->secilen_hareket;
		dal->bekleyen_hareket_zamani = simdi;
		dal->son_karar_hareketi_var = 1;
		dal->son_karar_hareketi = kayit->secilen_hareket;
		dal->son_etkinlik_zamani = simdi;

		m->son_karar_var = 1;
		m->son_karar_dal_indisi = m->aktif_dal_indisi;
		m->son_karar_indisi = dal->karar_sayisi - 1u;

		/* Parça 3 -> Sinaps -> El ham tepki çıkışı */
		tepki_yayinla(m, &kayit->secilen_hareket);

		if (m->karar_kancasi != NULL) {
			m->karar_kancasi(m->karar_baglami, dal, kayit);
		}
	}

	return kayit;
}

/* ------------------------------------------- Mekanizma 4: Sınırsız Dallanma */

static int motor_dal_yuvasi_ac(echo_parca3_motor *m, size_t *yeni_indis)
{
	if (m->dal_sayisi == m->dal_kapasitesi) {
		size_t yeni_kap = (m->dal_kapasitesi == 0u) ? 4u : m->dal_kapasitesi * 2u;
		echo_dal *yeni = (echo_dal *)realloc(m->dallar, yeni_kap * sizeof(echo_dal));
		if (yeni == NULL) {
			return -1;
		}
		m->dallar = yeni;
		m->dal_kapasitesi = yeni_kap;
	}
	*yeni_indis = m->dal_sayisi;
	memset(&m->dallar[*yeni_indis], 0, sizeof(echo_dal));
	m->dal_sayisi++;
	return 0;
}

int echo_parca3_dal_ac(echo_parca3_motor *m,
		       size_t kaynak_dal_indisi,
		       const char *dal_adi,
		       const echo_zaman *zaman_opsiyonel,
		       size_t *yeni_dal_indisi_cikti)
{
	size_t yeni_indis = 0u;
	echo_zaman simdi;
	size_t zi;
	uint64_t kaynak_no;
	echo_karar_kaydi *kayit;

	if (m == NULL || kaynak_dal_indisi >= m->dal_sayisi) {
		return -1;
	}
	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	if (motor_dal_yuvasi_ac(m, &yeni_indis) != 0) {
		return -1;
	}

	/* realloc sonrası tüm erişimler indis üzerinden yapılır */
	kaynak_no = m->dallar[kaynak_dal_indisi].dal_no;
	m->dallar[yeni_indis].dal_no = m->sonraki_dal_no++;
	m->dallar[yeni_indis].akis_modu = m->akis_modu;
	m->dallar[yeni_indis].olusturma_zamani = simdi;
	m->dallar[yeni_indis].son_etkinlik_zamani = simdi;
	m->dallar[yeni_indis].karistirma_dali = 0;
	m->dallar[yeni_indis].imlec_biliniyor = m->dallar[kaynak_dal_indisi].imlec_biliniyor;
	m->dallar[yeni_indis].son_imlec_x = m->dallar[kaynak_dal_indisi].son_imlec_x;
	m->dallar[yeni_indis].son_imlec_y = m->dallar[kaynak_dal_indisi].son_imlec_y;

	if (dal_adi != NULL && dal_adi[0] != '\0') {
		snprintf(m->dallar[yeni_indis].ad, sizeof(m->dallar[yeni_indis].ad),
			 "%s", dal_adi);
	} else {
		snprintf(m->dallar[yeni_indis].ad, sizeof(m->dallar[yeni_indis].ad),
			 "Dal #%llu üzerinden dal", (unsigned long long)kaynak_no);
	}

	m->dallar[yeni_indis].kaynak_dal_indisleri = (size_t *)malloc(sizeof(size_t));
	if (m->dallar[yeni_indis].kaynak_dal_indisleri == NULL ||
	    echo_parca2_baslat(&m->dallar[yeni_indis].bellek, m->akis_modu) != 0) {
		dal_yoket(&m->dallar[yeni_indis]);
		m->dal_sayisi--;
		m->sonraki_dal_no--;
		return -1;
	}
	m->dallar[yeni_indis].kaynak_dal_indisleri[0] = kaynak_dal_indisi;
	m->dallar[yeni_indis].kaynak_dal_sayisi = 1u;

	/* Canlı kaynak daldaki tüm Parça 2 zincirlerini doğrudan kopyala (yapay anlık görüntü yok) */
	for (zi = 0; zi < m->dallar[kaynak_dal_indisi].bellek.zincir_sayisi; zi++) {
		if (parca2_zincirini_aktar(&m->dallar[yeni_indis].bellek,
					   &m->dallar[kaynak_dal_indisi].bellek.zincirler[zi]) != 0) {
			dal_yoket(&m->dallar[yeni_indis]);
			m->dal_sayisi--;
			m->sonraki_dal_no--;
			return -1;
		}
	}

	dal_ritmini_ekle(&m->dallar[yeni_indis], &m->dallar[kaynak_dal_indisi]);

	m->aktif_dal_indisi = yeni_indis;
	if (yeni_dal_indisi_cikti != NULL) {
		*yeni_dal_indisi_cikti = yeni_indis;
	}

	/* Yeni dal karar kaydı */
	kayit = dal_karar_ekle(&m->dallar[yeni_indis]);
	if (kayit != NULL) {
		kayit->karar_no = m->sonraki_karar_no++;
		kayit->dal_indisi = yeni_indis;
		kayit->dal_no = m->dallar[yeni_indis].dal_no;
		kayit->akis_modu = m->akis_modu;
		kayit->zaman = simdi;
		kayit->durum = ECHO_KARAR_YENI_DAL;
		kayit->ilgili_dal_nolari = (uint64_t *)malloc(sizeof(uint64_t));
		if (kayit->ilgili_dal_nolari != NULL) {
			kayit->ilgili_dal_nolari[0] = kaynak_no;
			kayit->ilgili_dal_sayisi = 1u;
		}
		snprintf(kayit->aciklama, sizeof(kayit->aciklama),
			 "Dal #%llu canlı durumundan yeni dal açıldı: Dal #%llu (%s)",
			 (unsigned long long)kaynak_no,
			 (unsigned long long)m->dallar[yeni_indis].dal_no,
			 m->dallar[yeni_indis].ad);
		m->son_karar_var = 1;
		m->son_karar_dal_indisi = yeni_indis;
		m->son_karar_indisi = m->dallar[yeni_indis].karar_sayisi - 1u;
		if (m->karar_kancasi != NULL) {
			m->karar_kancasi(m->karar_baglami, &m->dallar[yeni_indis], kayit);
		}
	}

	return 0;
}

int echo_parca3_dallari_karistir(echo_parca3_motor *m,
				 const size_t *kaynak_dal_indisleri,
				 size_t kaynak_dal_sayisi,
				 const char *dal_adi,
				 const echo_zaman *zaman_opsiyonel,
				 size_t *yeni_dal_indisi_cikti)
{
	size_t yeni_indis = 0u;
	echo_zaman simdi;
	size_t i;
	size_t zi;
	zincir_imza *aktarilanlar = NULL;
	size_t aktarilan_sayisi = 0u;
	size_t aktarilan_kapasitesi = 0u;
	echo_karar_kaydi *kayit;

	/* En az 2 dal; üst sınır KESİNLİKLE YOKTUR (3, 10, N dal) */
	if (m == NULL || kaynak_dal_indisleri == NULL || kaynak_dal_sayisi < 2u) {
		return -1;
	}
	for (i = 0; i < kaynak_dal_sayisi; i++) {
		if (kaynak_dal_indisleri[i] >= m->dal_sayisi) {
			return -1;
		}
	}

	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	if (motor_dal_yuvasi_ac(m, &yeni_indis) != 0) {
		return -1;
	}

	m->dallar[yeni_indis].dal_no = m->sonraki_dal_no++;
	m->dallar[yeni_indis].akis_modu = m->akis_modu;
	m->dallar[yeni_indis].olusturma_zamani = simdi;
	m->dallar[yeni_indis].son_etkinlik_zamani = simdi;
	m->dallar[yeni_indis].karistirma_dali = 1;
	m->dallar[yeni_indis].son_imlec_x = m->ekran_genislik / 2;
	m->dallar[yeni_indis].son_imlec_y = m->ekran_yukseklik / 2;

	if (dal_adi != NULL && dal_adi[0] != '\0') {
		snprintf(m->dallar[yeni_indis].ad, sizeof(m->dallar[yeni_indis].ad),
			 "%s", dal_adi);
	} else {
		snprintf(m->dallar[yeni_indis].ad, sizeof(m->dallar[yeni_indis].ad),
			 "%zu daldan çoklu karıştırma", kaynak_dal_sayisi);
	}

	m->dallar[yeni_indis].kaynak_dal_indisleri =
		(size_t *)malloc(kaynak_dal_sayisi * sizeof(size_t));
	if (m->dallar[yeni_indis].kaynak_dal_indisleri == NULL ||
	    echo_parca2_baslat(&m->dallar[yeni_indis].bellek, m->akis_modu) != 0) {
		dal_yoket(&m->dallar[yeni_indis]);
		m->dal_sayisi--;
		m->sonraki_dal_no--;
		return -1;
	}
	memcpy(m->dallar[yeni_indis].kaynak_dal_indisleri,
	       kaynak_dal_indisleri,
	       kaynak_dal_sayisi * sizeof(size_t));
	m->dallar[yeni_indis].kaynak_dal_sayisi = kaynak_dal_sayisi;

	/* N dalın tamamındaki Parça 2 zincirlerini ve ritim geçmişini harmanla */
	for (i = 0; i < kaynak_dal_sayisi; i++) {
		size_t k_indis = kaynak_dal_indisleri[i];
		const echo_dal *kd = &m->dallar[k_indis];

		if (kd->imlec_biliniyor) {
			m->dallar[yeni_indis].imlec_biliniyor = 1;
			m->dallar[yeni_indis].son_imlec_x = kd->son_imlec_x;
			m->dallar[yeni_indis].son_imlec_y = kd->son_imlec_y;
		}

		for (zi = 0; zi < kd->bellek.zincir_sayisi; zi++) {
			const echo_deneyim_zinciri *z = &kd->bellek.zincirler[zi];
			zincir_imza im = zincir_imzasi_cikar(z);
			int zaten_var = 0;
			size_t a_i;

			for (a_i = 0; a_i < aktarilan_sayisi; a_i++) {
				if (zincir_imzasi_ayni_mi(&aktarilanlar[a_i], &im)) {
					zaten_var = 1;
					break;
				}
			}
			if (zaten_var) {
				continue;
			}

			if (aktarilan_sayisi == aktarilan_kapasitesi) {
				size_t yeni_kap = (aktarilan_kapasitesi == 0u)
					? 16u : aktarilan_kapasitesi * 2u;
				zincir_imza *yeni = (zincir_imza *)realloc(
					aktarilanlar, yeni_kap * sizeof(zincir_imza));
				if (yeni == NULL) {
					free(aktarilanlar);
					dal_yoket(&m->dallar[yeni_indis]);
					m->dal_sayisi--;
					m->sonraki_dal_no--;
					return -1;
				}
				aktarilanlar = yeni;
				aktarilan_kapasitesi = yeni_kap;
			}
			aktarilanlar[aktarilan_sayisi++] = im;

			if (parca2_zincirini_aktar(&m->dallar[yeni_indis].bellek, z) != 0) {
				free(aktarilanlar);
				dal_yoket(&m->dallar[yeni_indis]);
				m->dal_sayisi--;
				m->sonraki_dal_no--;
				return -1;
			}
		}

		dal_ritmini_ekle(&m->dallar[yeni_indis], kd);
	}

	free(aktarilanlar);

	m->aktif_dal_indisi = yeni_indis;
	if (yeni_dal_indisi_cikti != NULL) {
		*yeni_dal_indisi_cikti = yeni_indis;
	}

	/* Çoklu dal karıştırma karar kaydı (hiçbir kaynak dal silinmez) */
	kayit = dal_karar_ekle(&m->dallar[yeni_indis]);
	if (kayit != NULL) {
		kayit->karar_no = m->sonraki_karar_no++;
		kayit->dal_indisi = yeni_indis;
		kayit->dal_no = m->dallar[yeni_indis].dal_no;
		kayit->akis_modu = m->akis_modu;
		kayit->zaman = simdi;
		kayit->durum = ECHO_KARAR_COKLU_DAL_KARISTIRMA;
		kayit->ilgili_dal_nolari =
			(uint64_t *)malloc(kaynak_dal_sayisi * sizeof(uint64_t));
		if (kayit->ilgili_dal_nolari != NULL) {
			for (i = 0; i < kaynak_dal_sayisi; i++) {
				kayit->ilgili_dal_nolari[i] =
					m->dallar[kaynak_dal_indisleri[i]].dal_no;
			}
			kayit->ilgili_dal_sayisi = kaynak_dal_sayisi;
		}
		snprintf(kayit->aciklama, sizeof(kayit->aciklama),
			 "%zu farklı dal tek yeni dalda harmanlandı: Dal #%llu (%zu zincir, %zu halka; silme yok)",
			 kaynak_dal_sayisi,
			 (unsigned long long)m->dallar[yeni_indis].dal_no,
			 m->dallar[yeni_indis].bellek.zincir_sayisi,
			 m->dallar[yeni_indis].bellek.zaman_cizgisi_sayisi);
		m->son_karar_var = 1;
		m->son_karar_dal_indisi = yeni_indis;
		m->son_karar_indisi = m->dallar[yeni_indis].karar_sayisi - 1u;
		if (m->karar_kancasi != NULL) {
			m->karar_kancasi(m->karar_baglami, &m->dallar[yeni_indis], kayit);
		}
	}

	return 0;
}

int echo_parca3_dal_sec(echo_parca3_motor *m, size_t dal_indisi)
{
	if (m == NULL || dal_indisi >= m->dal_sayisi) {
		return -1;
	}
	m->aktif_dal_indisi = dal_indisi;
	return 0;
}
