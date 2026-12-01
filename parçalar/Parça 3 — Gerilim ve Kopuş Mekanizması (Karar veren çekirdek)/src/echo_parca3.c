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

#include <stdlib.h>
#include <string.h>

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

static int dal_egilimlerini_ekle(echo_dal *hedef, const echo_dal *kaynak)
{
	if (hedef == NULL || kaynak == NULL) {
		return -1;
	}
	hedef->ritim.tamamlanan_seri_sayisi += kaynak->ritim.tamamlanan_seri_sayisi;
	hedef->ritim.toplam_seri_uzunlugu += kaynak->ritim.toplam_seri_uzunlugu;
	hedef->ritim.toplam_durgun_ns += kaynak->ritim.toplam_durgun_ns;
	hedef->ritim.toplam_adim_sayisi += kaynak->ritim.toplam_adim_sayisi;
	hedef->ritim.degisimli_adim_sayisi += kaynak->ritim.degisimli_adim_sayisi;
	hedef->ritim.bos_adim_sayisi += kaynak->ritim.bos_adim_sayisi;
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

	(void)dal;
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

	if (m == NULL || paket == NULL) {
		return NULL;
	}
	dal = echo_parca3_aktif_dal(m);
	if (dal == NULL) {
		return NULL;
	}

	onceki_g = dalin_son_gozlemi(&dal->bellek);
	degisim_var = gozlem_gercek_degisim_var_mi(paket);
	if (!degisim_var && onceki_g != NULL && onceki_g->gozlem_mevcut &&
	    echo_parca2_sahne_baska_baglam_mi(&onceki_g->gozlem.genel_sahne,
					      &paket->genel_sahne)) {
		degisim_var = 1;
	}

	h = echo_parca2_gozlem_ekle(&dal->bellek, paket);
	if (h == NULL) {
		return NULL;
	}
	dal->son_etkinlik_zamani = paket->zaman;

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

/* ------------------------------------------- karar adımı (PRNG/kura söküldü) */

const echo_karar_kaydi *echo_parca3_karar_ver(echo_parca3_motor *m,
					      const echo_algi_paketi *son_paket_opsiyonel,
					      const echo_zaman *zaman_opsiyonel)
{
	echo_dal *dal;
	echo_zaman simdi;
	aday_havuzu havuz;
	echo_karar_kaydi *kayit;

	(void)son_paket_opsiyonel;
	if (m == NULL) {
		return NULL;
	}
	dal = echo_parca3_aktif_dal(m);
	if (dal == NULL) {
		return NULL;
	}
	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	memset(&havuz, 0, sizeof(havuz));
	uyanan_yol_adaylarini_topla(dal, &havuz);
	enkaz_adaylarini_topla(dal, &havuz,
			       dal->son_bos_hareket_var ? &dal->son_bos_hareket : NULL);

	kayit = dal_karar_ekle(dal);
	if (kayit == NULL) {
		aday_havuzu_yoket(&havuz);
		return NULL;
	}

	kayit->karar_no = m->sonraki_karar_no++;
	kayit->dal_indisi = m->aktif_dal_indisi;
	kayit->dal_no = dal->dal_no;
	kayit->akis_modu = m->akis_modu;
	kayit->zaman = simdi;
	kayit->durum = ECHO_KARAR_KESIF;
	kayit->hareket_secildi = 0;
	kayit->anlik_ardisik_bos_adim = dal->ritim.ardisik_bos_adim;
	kayit->gecmis_ortalama_bos_adim = (dal->ritim.tamamlanan_seri_sayisi > 0ULL)
		? ((double)dal->ritim.toplam_seri_uzunlugu /
		   (double)dal->ritim.tamamlanan_seri_sayisi)
		: 0.0;
	kayit->adaylar = havuz.ogeler;
	kayit->aday_sayisi = havuz.sayi;
	snprintf(kayit->aciklama, sizeof(kayit->aciklama),
		 "Parça 2 adayları toplandı (%zu aday); PRNG ve sayaç kura seçimi söküldü",
		 kayit->aday_sayisi);

	dal->son_etkinlik_zamani = simdi;
	m->son_karar_var = 1;
	m->son_karar_dal_indisi = m->aktif_dal_indisi;
	m->son_karar_indisi = dal->karar_sayisi - 1u;

	if (m->karar_kancasi != NULL) {
		m->karar_kancasi(m->karar_baglami, dal, kayit);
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
