/*
 * echo_parca3.c — echo Parça 3 çekirdek motoru:
 *   1. Parça 2 uyanan zincirlerinden devam yollarını (SONRASINDA NE OLMUŞTU?) okuma
 *   2. Determinizmi kıran, sıfıra kilitlenmeyen dağılım-göreli olasılıksal seçim
 *   3. Sabit eşiksiz, geçmiş ritme göreli kilitlenme/boş hareketten Kopuş ve
 *      Enkazdan deneme
 *   4. Yapay anlık görüntü kimliği olmadan, 2 dal sınırı olmadan sınırsız
 *      (N-yönlü) dallanma ve çoklu dal karıştırma (sıfır silme/budama)
 *   5. Açık uçlu Sinaps -> El tepki çıkışı ve Serbest mod uyumluluğu
 *
 * Kesin kurallar:
 *   - Sabit eşik, sabit katsayı veya sabit zaman penceresi yoktur.
 *   - Silme, budama, eleme, kapasite üst sınırı veya otomatik unutma yoktur.
 *   - Hazır ML/RL kütüphanesi, ödül-ceza puanı veya yargı etiketi yoktur.
 */
#include "echo_parca3.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Standart Linux evdev donanım etkileşim tarama kodları (<linux/input-event-codes.h>) */
static const int32_t ETKILESIM_TUS_KODLARI[] = {
	28,  /* Enter */
	57,  /* Boşluk */
	15,  /* Sekme */
	103, /* Yukarı ok */
	108, /* Aşağı ok */
	105, /* Sol ok */
	106, /* Sağ ok */
	1,   /* Çıkış */
	14,  /* Geri sil */
	104, /* Sayfa yukarı */
	109  /* Sayfa aşağı */
};

static const size_t ETKILESIM_TUS_SAYISI =
	sizeof(ETKILESIM_TUS_KODLARI) / sizeof(ETKILESIM_TUS_KODLARI[0]);

/* ------------------------------------------- dahili rastgele sayı üreteci */

static uint64_t splitmix64_adim(uint64_t *x)
{
	uint64_t z = (*x += 0x9e3779b97f4a7c15ULL);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
	return z ^ (z >> 31);
}

static uint64_t sola_dondur(uint64_t x, int k)
{
	return (x << k) | (x >> (64 - k));
}

static uint64_t rastgele_u64(echo_parca3_motor *m)
{
	uint64_t *s = m->rastgele_durum;
	uint64_t sonuc = sola_dondur(s[1] * 5ULL, 7) * 9ULL;
	uint64_t t = s[1] << 17;

	s[2] ^= s[0];
	s[3] ^= s[1];
	s[1] ^= s[2];
	s[0] ^= s[3];
	s[2] ^= t;
	s[3] = sola_dondur(s[3], 45);
	return sonuc;
}

/* [0.0, 1.0) aralığında düzgün dağılımlı rastgele sayı */
static double rastgele_birim(echo_parca3_motor *m)
{
	return (double)(rastgele_u64(m) >> 11) * (1.0 / 9007199254740992.0);
}

void echo_parca3_tohum_ayarla(echo_parca3_motor *m, uint64_t tohum)
{
	uint64_t x;
	int i;

	if (m == NULL) {
		return;
	}
	x = tohum;
	for (i = 0; i < 4; i++) {
		m->rastgele_durum[i] = splitmix64_adim(&x);
	}
	if ((m->rastgele_durum[0] | m->rastgele_durum[1] |
	     m->rastgele_durum[2] | m->rastgele_durum[3]) == 0ULL) {
		m->rastgele_durum[0] = 1ULL;
	}
}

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
	free(d->hareket_dagilimlari);
	for (i = 0; i < d->karar_sayisi; i++) {
		karar_kaydi_yoket(&d->kararlar[i]);
	}
	free(d->kararlar);
	memset(d, 0, sizeof(*d));
}

static echo_hareket_dagilimi *dal_hareket_dagilimi_bul(echo_dal *d,
						       const echo_el_olayi *olay,
						       int olustur)
{
	size_t i;

	if (d == NULL || olay == NULL || !hareket_baslangic_mi(olay)) {
		return NULL;
	}
	for (i = 0; i < d->hareket_dagilim_sayisi; i++) {
		if (hareket_ayni_mi(&d->hareket_dagilimlari[i].hareket, olay)) {
			return &d->hareket_dagilimlari[i];
		}
	}
	if (!olustur) {
		return NULL;
	}
	if (d->hareket_dagilim_sayisi == d->hareket_dagilim_kapasitesi) {
		size_t yeni_kap = (d->hareket_dagilim_kapasitesi == 0u)
			? 16u : d->hareket_dagilim_kapasitesi * 2u;
		echo_hareket_dagilimi *yeni = (echo_hareket_dagilimi *)realloc(
			d->hareket_dagilimlari,
			yeni_kap * sizeof(echo_hareket_dagilimi));
		if (yeni == NULL) {
			return NULL;
		}
		d->hareket_dagilimlari = yeni;
		d->hareket_dagilim_kapasitesi = yeni_kap;
	}
	{
		echo_hareket_dagilimi *hd = &d->hareket_dagilimlari[d->hareket_dagilim_sayisi++];
		memset(hd, 0, sizeof(*hd));
		hd->hareket = *olay;
		hareket_metin_doldur(&hd->hareket);
		return hd;
	}
}

static const echo_hareket_dagilimi *dal_hareket_dagilimi_oku(const echo_dal *d,
							     const echo_el_olayi *olay)
{
	size_t i;

	if (d == NULL || olay == NULL) {
		return NULL;
	}
	for (i = 0; i < d->hareket_dagilim_sayisi; i++) {
		if (hareket_ayni_mi(&d->hareket_dagilimlari[i].hareket, olay)) {
			return &d->hareket_dagilimlari[i];
		}
	}
	return NULL;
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

static int dal_egilimlerini_ekle(echo_dal *hedef, const echo_dal *kaynak)
{
	size_t i;

	if (hedef == NULL || kaynak == NULL) {
		return -1;
	}
	hedef->ritim.tamamlanan_seri_sayisi += kaynak->ritim.tamamlanan_seri_sayisi;
	hedef->ritim.toplam_seri_uzunlugu += kaynak->ritim.toplam_seri_uzunlugu;
	hedef->ritim.toplam_durgun_ns += kaynak->ritim.toplam_durgun_ns;
	hedef->ritim.toplam_adim_sayisi += kaynak->ritim.toplam_adim_sayisi;
	hedef->ritim.degisimli_adim_sayisi += kaynak->ritim.degisimli_adim_sayisi;
	hedef->ritim.bos_adim_sayisi += kaynak->ritim.bos_adim_sayisi;

	for (i = 0; i < 8u; i++) {
		hedef->tur_dagilimlari[i].toplam_deneme +=
			kaynak->tur_dagilimlari[i].toplam_deneme;
		hedef->tur_dagilimlari[i].degisim_ureten_deneme +=
			kaynak->tur_dagilimlari[i].degisim_ureten_deneme;
		hedef->tur_dagilimlari[i].bos_deneme +=
			kaynak->tur_dagilimlari[i].bos_deneme;
		hedef->tur_dagilimlari[i].toplam_degisim_orani +=
			kaynak->tur_dagilimlari[i].toplam_degisim_orani;
	}

	for (i = 0; i < kaynak->hareket_dagilim_sayisi; i++) {
		const echo_hareket_dagilimi *kh = &kaynak->hareket_dagilimlari[i];
		echo_hareket_dagilimi *hh = dal_hareket_dagilimi_bul(hedef, &kh->hareket, 1);
		if (hh == NULL) {
			return -1;
		}
		hh->toplam_deneme += kh->toplam_deneme;
		hh->degisim_ureten_deneme += kh->degisim_ureten_deneme;
		hh->bos_deneme += kh->bos_deneme;
		hh->toplam_degisim_orani += kh->toplam_degisim_orani;
	}

	return 0;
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

static int aday_havuzuna_ekle(aday_havuzu *h,
			      const echo_dal *dal,
			      const echo_el_olayi *hareket,
			      echo_aday_kokeni koken,
			      uint64_t kaynak_zincir_no,
			      uint64_t kaynak_halka_no,
			      uint64_t sonuc_halka_no,
			      double degisim_orani,
			      double ham_yakinlik)
{
	size_t i;
	const echo_hareket_dagilimi *hd;

	if (h == NULL || hareket == NULL || !hareket_baslangic_mi(hareket)) {
		return 0;
	}

	/* Aynı hareket ve aynı köken sınıfı zaten varsa tekrar/değişim toplamını büyüt */
	for (i = 0; i < h->sayi; i++) {
		if (hareket_ayni_mi(&h->ogeler[i].hareket, hareket)) {
			echo_karar_adayi *mevcut = &h->ogeler[i];
			/* Hatırlanan yol öncelikli köken bilgisini koru */
			if (koken == ECHO_ADAY_HATIRLANAN_YOL &&
			    mevcut->koken != ECHO_ADAY_HATIRLANAN_YOL) {
				mevcut->koken = koken;
				mevcut->kaynak_zincir_no = kaynak_zincir_no;
				mevcut->kaynak_halka_no = kaynak_halka_no;
				mevcut->sonuc_halka_no = sonuc_halka_no;
			} else if (koken == ECHO_ADAY_ENKAZDAN &&
				   mevcut->koken == ECHO_ADAY_KESIF) {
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

		hd = dal_hareket_dagilimi_oku(dal, hareket);
		if (hd != NULL) {
			a->ardisik_bos_sayisi = (size_t)hd->ardisik_bos;
			if (hd->degisim_ureten_deneme > 0ULL && a->gozlenen_degisim_orani <= 0.0) {
				a->gozlenen_degisim_orani =
					hd->toplam_degisim_orani / (double)hd->degisim_ureten_deneme;
			}
		}
	}
	return 0;
}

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
					havuz, dal, &hh->hareket,
					ECHO_ADAY_HATIRLANAN_YOL,
					u->zincir_no,
					hh->halka_no,
					(sonraki_g != NULL) ? sonraki_g->halka_no : 0ULL,
					degisim,
					u->ham_yakinlik_derecesi);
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
								havuz, dal, &th->hareket,
								ECHO_ADAY_HATIRLANAN_YOL,
								u->zincir_no,
								th->halka_no,
								nh->halka_no,
								deg,
								u->ham_yakinlik_derecesi);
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
 * dâhil, hiçbirini silmeden) gerçek ekran değişimi üretmiş tüm hareketleri toplar.
 */
static void enkaz_adaylarini_topla(const echo_dal *dal,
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
				(void)aday_havuzuna_ekle(
					havuz, dal, &h->hareket,
					ECHO_ADAY_ENKAZDAN,
					z->zincir_no,
					h->halka_no,
					(sonraki_g != NULL) ? sonraki_g->halka_no : 0ULL,
					degisim,
					0.0);
			}
		}
	}
}

/* Belirli bir hareket türünde ekrana uygun geçerli ham El olayı üretir */
static echo_el_olayi tur_icin_hareket_uret(echo_parca3_motor *m,
					   const echo_algi_paketi *son_pkt,
					   echo_el_komut_turu tur)
{
	echo_el_olayi olay;
	int32_t w = (m->ekran_genislik > 0) ? m->ekran_genislik : 1920;
	int32_t h = (m->ekran_yukseklik > 0) ? m->ekran_yukseklik : 1200;

	memset(&olay, 0, sizeof(olay));
	olay.tur = tur;

	switch (tur) {
	case ECHO_EL_MOVE_ABS:
		if (son_pkt != NULL && son_pkt->genel_sahne.anahtar_nokta_sayisi > 0u &&
		    (rastgele_u64(m) & 1ULL) == 0ULL) {
			/* Parça 1'in gerçek yapısal anahtar noktalarından birine odaklan */
			size_t idx = (size_t)(rastgele_u64(m) %
					      son_pkt->genel_sahne.anahtar_nokta_sayisi);
			olay.a = son_pkt->genel_sahne.anahtar_noktalar[idx].x;
			olay.b = son_pkt->genel_sahne.anahtar_noktalar[idx].y;
		} else {
			olay.a = (int32_t)(rastgele_u64(m) % (uint64_t)w);
			olay.b = (int32_t)(rastgele_u64(m) % (uint64_t)h);
		}
		if (olay.a < 0) olay.a = 0;
		if (olay.b < 0) olay.b = 0;
		if (olay.a >= w) olay.a = w - 1;
		if (olay.b >= h) olay.b = h - 1;
		break;

	case ECHO_EL_MOVE_REL: {
		int32_t menzil_x = (w > 4) ? (w / 4) : 1;
		int32_t menzil_y = (h > 4) ? (h / 4) : 1;
		int32_t dx = (int32_t)(rastgele_u64(m) % (uint64_t)(2 * menzil_x + 1)) - menzil_x;
		int32_t dy = (int32_t)(rastgele_u64(m) % (uint64_t)(2 * menzil_y + 1)) - menzil_y;
		if (dx == 0 && dy == 0) {
			dx = (rastgele_u64(m) & 1ULL) ? 1 : -1;
		}
		olay.a = dx;
		olay.b = dy;
		break;
	}

	case ECHO_EL_BTN_DOWN: {
		uint64_t r = rastgele_u64(m) % 3ULL;
		olay.buton = (r == 0ULL) ? ECHO_EL_BTN_SOL
			: ((r == 1ULL) ? ECHO_EL_BTN_SAG : ECHO_EL_BTN_ORTA);
		break;
	}

	case ECHO_EL_KEY_DOWN: {
		size_t idx = (size_t)(rastgele_u64(m) % ETKILESIM_TUS_SAYISI);
		olay.a = ETKILESIM_TUS_KODLARI[idx];
		break;
	}

	default:
		olay.tur = ECHO_EL_MOVE_ABS;
		olay.a = (int32_t)(rastgele_u64(m) % (uint64_t)w);
		olay.b = (int32_t)(rastgele_u64(m) % (uint64_t)h);
		break;
	}

	echo_el_olay_metin(&olay, olay.ham_metin, sizeof(olay.ham_metin));
	return olay;
}

/*
 * Sabit eşiksiz, katsayısız ve süre varsayımsız göreli kopuş olasılığı:
 *   - Sistemin kendi geçmişinde değişim öncesinde yaşadığı ortalama boş adım
 *     sayısı: mu_bos = (toplam_seri_uzunlugu + 1) / (tamamlanan_seri_sayisi + 1)
 *   - Güncel boş adım serisi b ile doğrudan göreli oran: b / (b + mu_bos)
 *   - Gerçek geçmiş durgunluk süresi de mevcutsa süre oranı ile eşit ortalama
 *     alınır. Hiçbir sabit eşik veya katsayı kullanılmaz.
 */
static double goreli_kopma_olasiligi_hesapla(const echo_ritim_dagilimi *r,
					     double *gecmis_ortalama_cikti)
{
	double mu_bos;
	double g_adim;

	if (r == NULL) {
		if (gecmis_ortalama_cikti != NULL) *gecmis_ortalama_cikti = 0.0;
		return 0.0;
	}

	mu_bos = ((double)r->toplam_seri_uzunlugu + 1.0) /
		 ((double)r->tamamlanan_seri_sayisi + 1.0);
	if (gecmis_ortalama_cikti != NULL) {
		*gecmis_ortalama_cikti = (r->tamamlanan_seri_sayisi > 0ULL)
			? ((double)r->toplam_seri_uzunlugu / (double)r->tamamlanan_seri_sayisi)
			: 0.0;
	}

	if (r->ardisik_bos_adim == 0ULL) {
		return 0.0;
	}

	g_adim = (double)r->ardisik_bos_adim /
		 ((double)r->ardisik_bos_adim + mu_bos);

	if (r->tamamlanan_seri_sayisi > 0ULL &&
	    r->toplam_durgun_ns > 0ULL &&
	    r->ardisik_bos_ns > 0ULL) {
		double mu_sure = (double)r->toplam_durgun_ns /
				 (double)r->tamamlanan_seri_sayisi;
		double g_sure = (double)r->ardisik_bos_ns /
				((double)r->ardisik_bos_ns + mu_sure);
		return (g_adim + g_sure) / 2.0;
	}

	return g_adim;
}

/*
 * Aday havuzu üstünde sıfır sabit eşikli, sıfıra kilitlenmeyen göreli olasılık
 * dağılımı hesaplar ve olasılıksal örnekleme ile bir aday seçer.
 *
 * İki temel deneysel eksen (katsayısız, ölçek-bağımsız, ortalama-yumuşatmalı):
 *   1. Hafıza / tekrar desteği: m_i = tekrar_sayisi * (yakinlik varsa ham_yakinlik, yoksa 1)
 *      r_yol(i) = (m_i + ort_m) / toplam_j(m_j + ort_m)
 *   2. Gözlenen gerçek ekran değişimi: d_i = gozlenen_degisim_orani
 *      r_etki(i) = (d_i + ort_d) / toplam_j(d_j + ort_d)
 *   3. Karşılıksız tekrar bastırması (sabit sönümleme katsayısı olmadan):
 *      b_i = 1 / (ardisik_bos_sayisi + 1)
 *   Birleşik ağırlık: w_i = r_yol(i) * r_etki(i) * b_i  (her zaman kesin > 0).
 */
static size_t aday_havuzundan_olasiliksal_sec(echo_parca3_motor *m,
					      const echo_dal *dal,
					      aday_havuzu *havuz)
{
	size_t i;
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
	double r_secim;
	double birikimli = 0.0;
	size_t secilen = 0u;

	if (havuz == NULL || havuz->sayi == 0u) {
		return 0u;
	}
	k = havuz->sayi;
	m_deger = (double *)calloc(k, sizeof(double));
	d_deger = (double *)calloc(k, sizeof(double));
	if (m_deger == NULL || d_deger == NULL) {
		free(m_deger);
		free(d_deger);
		for (i = 0; i < k; i++) {
			havuz->ogeler[i].goreli_agirlik = 1.0;
			havuz->ogeler[i].secim_olasiligi = 1.0 / (double)k;
		}
		return (size_t)(rastgele_u64(m) % (uint64_t)k);
	}

	for (i = 0; i < k; i++) {
		const echo_karar_adayi *a = &havuz->ogeler[i];
		const echo_hareket_dagilimi *hd = dal_hareket_dagilimi_oku(dal, &a->hareket);
		double tekrar = (double)a->tekrar_sayisi;
		double deg = a->gozlenen_degisim_orani;

		if (a->koken == ECHO_ADAY_HATIRLANAN_YOL) {
			double yak = (a->ham_yakinlik > 0.0) ? a->ham_yakinlik : 1.0;
			m_deger[i] = tekrar * yak;
		} else if (a->koken == ECHO_ADAY_ENKAZDAN) {
			m_deger[i] = tekrar;
		} else if (hd != NULL && hd->degisim_ureten_deneme > 0ULL) {
			m_deger[i] = (double)hd->degisim_ureten_deneme;
		} else {
			m_deger[i] = 0.0;
		}

		if (deg <= 0.0 && hd != NULL && hd->degisim_ureten_deneme > 0ULL) {
			deg = hd->toplam_degisim_orani / (double)hd->degisim_ureten_deneme;
		}
		d_deger[i] = deg;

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
		size_t tur_bos = (a->hareket.tur < 8)
			? (size_t)dal->tur_dagilimlari[a->hareket.tur].ardisik_bos
			: 0u;
		double bos_bastirma = 1.0 / ((double)(a->ardisik_bos_sayisi + tur_bos) + 1.0);
		double w = r_yol * r_etki * bos_bastirma;

		if (w <= 0.0) {
			w = 1.0 / (double)k;
		}
		a->goreli_agirlik = w;
		toplam_w += w;
	}

	for (i = 0; i < k; i++) {
		havuz->ogeler[i].secim_olasiligi = havuz->ogeler[i].goreli_agirlik / toplam_w;
	}

	r_secim = rastgele_birim(m);
	secilen = k - 1u;
	for (i = 0; i < k; i++) {
		birikimli += havuz->ogeler[i].secim_olasiligi;
		if (r_secim < birikimli) {
			secilen = i;
			break;
		}
	}

	free(m_deger);
	free(d_deger);
	return secilen;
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
	uint64_t tohum;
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
	tohum = bas.makine_ns ^ bas.tekduze_ns ^ (uint64_t)(uintptr_t)m ^
		((uint64_t)getpid() << 32);
	echo_parca3_tohum_ayarla(m, tohum);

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
	double degisim_orani;

	if (m == NULL || paket == NULL) {
		return NULL;
	}
	dal = echo_parca3_aktif_dal(m);
	if (dal == NULL) {
		return NULL;
	}

	onceki_g = dalin_son_gozlemi(&dal->bellek);
	degisim_var = gozlem_gercek_degisim_var_mi(paket);
	degisim_orani = gozlem_degisim_orani(paket);
	if (!degisim_var && onceki_g != NULL && onceki_g->gozlem_mevcut &&
	    echo_parca2_sahne_baska_baglam_mi(&onceki_g->gozlem.genel_sahne,
					      &paket->genel_sahne)) {
		degisim_var = 1;
		degisim_orani = iki_sahne_degisim_orani(&onceki_g->gozlem.genel_sahne,
							&paket->genel_sahne);
	}

	h = echo_parca2_gozlem_ekle(&dal->bellek, paket);
	if (h == NULL) {
		return NULL;
	}
	dal->son_etkinlik_zamani = paket->zaman;

	/* Öncesinde bekleyen bir hareket/karar varsa gerçek ekran etkisini işle */
	if (dal->bekleyen_hareket_var) {
		echo_hareket_dagilimi *hd =
			dal_hareket_dagilimi_bul(dal, &dal->bekleyen_hareket, 1);
		echo_el_komut_turu tur = dal->bekleyen_hareket.tur;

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

			if (tur < 8) {
				dal->tur_dagilimlari[tur].toplam_deneme++;
				dal->tur_dagilimlari[tur].degisim_ureten_deneme++;
				dal->tur_dagilimlari[tur].ardisik_bos = 0ULL;
				dal->tur_dagilimlari[tur].toplam_degisim_orani += degisim_orani;
			}
			if (hd != NULL) {
				hd->toplam_deneme++;
				hd->degisim_ureten_deneme++;
				hd->ardisik_bos = 0ULL;
				hd->toplam_degisim_orani += degisim_orani;
			}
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

			if (tur < 8) {
				dal->tur_dagilimlari[tur].toplam_deneme++;
				dal->tur_dagilimlari[tur].bos_deneme++;
				dal->tur_dagilimlari[tur].ardisik_bos++;
			}
			if (hd != NULL) {
				hd->toplam_deneme++;
				hd->bos_deneme++;
				hd->ardisik_bos++;
			}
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
	static const echo_el_komut_turu TUM_TURLER[4] = {
		ECHO_EL_MOVE_ABS,
		ECHO_EL_MOVE_REL,
		ECHO_EL_BTN_DOWN,
		ECHO_EL_KEY_DOWN
	};
	echo_dal *dal;
	echo_zaman simdi;
	const echo_algi_paketi *pkt = son_paket_opsiyonel;
	double kopma_olasiligi;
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

	/* Göreli kopuş olasılığı (sabit eşiksiz, sistemin kendi ritmine göreli) */
	kopma_olasiligi = goreli_kopma_olasiligi_hesapla(&dal->ritim, &gecmis_ort_bos);
	if (dal->ritim.ardisik_bos_adim > 0ULL && rastgele_birim(m) < kopma_olasiligi) {
		kopusa_gecti = 1;
		if (dal->son_bos_hareket_var) {
			kopulan_tur = dal->son_bos_hareket.tur;
		} else if (dal->son_karar_hareketi_var) {
			kopulan_tur = dal->son_karar_hareketi.tur;
		} else {
			/* Son hareketi zaman çizgisinden bul */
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
		 *   1. Karşılıksız kalan hareket türünden FARKLI hareket türlerine sıçrama
		 *   2. Geçmiş başka zincirlerden gerçek değişim yaratmış enkaz hareketleri
		 */
		for (i = 0; i < 4u; i++) {
			if (TUM_TURLER[i] != kopulan_tur) {
				echo_el_olayi yeni_har = tur_icin_hareket_uret(m, pkt, TUM_TURLER[i]);
				(void)aday_havuzuna_ekle(&havuz, dal, &yeni_har,
							 ECHO_ADAY_KOPUS_TURU,
							 0ULL, 0ULL, 0ULL, 0.0, 0.0);
			}
		}
		/* Geçmiş zincirlerden kanıtlı enkaz hareketlerini de ekle */
		enkaz_adaylarini_topla(dal, &havuz,
				       dal->son_bos_hareket_var ? &dal->son_bos_hareket : NULL);
	} else {
		/*
		 * Normal olasılıksal karar havuzu:
		 *   1. Mekanizma 1: Parça 2 uyanan zincirlerinden devam yolları (Hatırlanan yol)
		 *   2. Tüm 4 hareket türünden keşif adayları (hiçbir hareket sıfıra kilitlenmez)
		 */
		uyanan_yol_adaylarini_topla(dal, &havuz);
		for (i = 0; i < 4u; i++) {
			echo_el_olayi kesif_har = tur_icin_hareket_uret(m, pkt, TUM_TURLER[i]);
			(void)aday_havuzuna_ekle(&havuz, dal, &kesif_har,
						 ECHO_ADAY_KESIF,
						 0ULL, 0ULL, 0ULL, 0.0, 0.0);
		}
	}

	/* Güvenlik: havuz asla boş kalamaz */
	if (havuz.sayi == 0u) {
		echo_el_olayi yedek = tur_icin_hareket_uret(m, pkt, ECHO_EL_MOVE_ABS);
		(void)aday_havuzuna_ekle(&havuz, dal, &yedek, ECHO_ADAY_KESIF,
					 0ULL, 0ULL, 0ULL, 0.0, 0.0);
	}

	/* Mekanizma 2: Determinizmi kıran, sıfıra kilitlenmeyen göreli olasılıksal seçim */
	secilen_indis = aday_havuzundan_olasiliksal_sec(m, dal, &havuz);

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
		kayit->secilen_olasilik = sec->secim_olasiligi;
		kayit->goreli_kopma_olasiligi = kopma_olasiligi;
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
				 "Kopuş (%llu boş adım): %s -> %s",
				 (unsigned long long)kayit->anlik_ardisik_bos_adim,
				 echo_parca3_hareket_turu_adi(kopulan_tur),
				 echo_parca3_hareket_turu_adi(kayit->secilen_hareket.tur));
			break;
		default:
			snprintf(kayit->aciklama, sizeof(kayit->aciklama),
				 "Olasılıksal keşif havuzundan (%zu aday) seçildi: %s",
				 kayit->aday_sayisi, har_metin);
			break;
		}

		/* Bir sonraki gözlemde bu kararın gerçek ekran etkisini ölçmek için kaydet */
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

	if (dal_egilimlerini_ekle(&m->dallar[yeni_indis], &m->dallar[kaynak_dal_indisi]) != 0) {
		dal_yoket(&m->dallar[yeni_indis]);
		m->dal_sayisi--;
		m->sonraki_dal_no--;
		return -1;
	}
	m->dallar[yeni_indis].ritim.ardisik_bos_adim =
		m->dallar[kaynak_dal_indisi].ritim.ardisik_bos_adim;
	m->dallar[yeni_indis].ritim.ardisik_bos_ns =
		m->dallar[kaynak_dal_indisi].ritim.ardisik_bos_ns;
	m->dallar[yeni_indis].ritim.durgunluk_baslangic_var =
		m->dallar[kaynak_dal_indisi].ritim.durgunluk_baslangic_var;
	m->dallar[yeni_indis].ritim.durgunluk_baslangici =
		m->dallar[kaynak_dal_indisi].ritim.durgunluk_baslangici;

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

	/* N dalın tamamındaki Parça 2 zincirlerini ve karar eğilimlerini harmanla */
	for (i = 0; i < kaynak_dal_sayisi; i++) {
		size_t k_indis = kaynak_dal_indisleri[i];
		const echo_dal *kd = &m->dallar[k_indis];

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

		if (dal_egilimlerini_ekle(&m->dallar[yeni_indis], kd) != 0) {
			free(aktarilanlar);
			dal_yoket(&m->dallar[yeni_indis]);
			m->dal_sayisi--;
			m->sonraki_dal_no--;
			return -1;
		}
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
