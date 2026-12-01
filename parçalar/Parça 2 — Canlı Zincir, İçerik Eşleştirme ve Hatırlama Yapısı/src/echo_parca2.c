/*
 * echo_parca2.c — echo Parça 2 çekirdek motoru:
 *   1. İki ayrı ham akışı (Parça 1 gözlem paketleri + El ham hareketleri)
 *      kendi Makine zamanı değerleriyle aynı zaman çizgisinde hizalama
 *   2. Parça 1'in echo_icerik_karsilastir mekanizmasıyla sabit eşiksiz
 *      içerik eşleştirme (ham yakınlık dereceleri kesilmeden korunur)
 *   3. Çok adımlı deneyim zinciri örme (tüm sahne ve hareketler tek zincirde)
 *   4. Eylem öncesiyle karşılaştırma verisiyle ilgili geçmiş halkayı
 *      geriye dönük zenginleştirme (sadece eklemeli, silmesiz)
 *   5. Silmesiz ve unutmasız hatırlama / hatırlamama
 *
 * Kesin kurallar:
 *   - Sabit eşik, sabit katsayı veya sabit zaman penceresi yoktur.
 *   - Silme, budama, eleme, kapasite üst sınırı veya otomatik unutma yoktur.
 *   - Görüntü küçültülmez; Parça 1'in tam çözünürlüklü yapısal imzası kullanılır.
 */
#include "echo_parca2.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ----------------------------------------------------- dahili yardımcılar */

static uint64_t zaman_farki_ns(const echo_zaman *onceki, const echo_zaman *sonraki)
{
	if (onceki == NULL || sonraki == NULL) {
		return 0ULL;
	}
	if (sonraki->makine_ns >= onceki->makine_ns) {
		return sonraki->makine_ns - onceki->makine_ns;
	}
	return 0ULL;
}

static int zaman_once_mi(const echo_zaman *a, const echo_zaman *b)
{
	if (a->makine_ns != b->makine_ns) {
		return a->makine_ns < b->makine_ns;
	}
	return a->tekduze_ns < b->tekduze_ns;
}

static int hareket_ayni_baglam_mi(const echo_el_olayi *a, const echo_el_olayi *b)
{
	if (a == NULL || b == NULL || a->tur == ECHO_EL_BOS || b->tur == ECHO_EL_BOS) {
		return 0;
	}
	if (a->tur != b->tur) {
		return 0;
	}
	switch (a->tur) {
	case ECHO_EL_BTN_DOWN:
	case ECHO_EL_BTN_UP:
		return a->buton == b->buton;
	case ECHO_EL_KEY_DOWN:
	case ECHO_EL_KEY_UP:
		return a->a == b->a;
	case ECHO_EL_MOVE_ABS:
	case ECHO_EL_MOVE_REL:
		return (a->a == b->a && a->b == b->b);
	default:
		return 0;
	}
}

static int sahne_birebir_ayni_mi(const echo_yapisal_icerik *a, const echo_yapisal_icerik *b)
{
	echo_icerik_karsilastirma f;
	int d;

	if (a == NULL || b == NULL) {
		return 0;
	}
	if (a->anahtar_nokta_sayisi != b->anahtar_nokta_sayisi) {
		return 0;
	}
	for (d = 0; d < 8; d++) {
		if (a->yon_dagilimi[d] != b->yon_dagilimi[d]) {
			return 0;
		}
	}
	f = echo_icerik_karsilastir(a, b);
	return (f.yeni_beliren_yapi == 0 &&
		f.kaybolan_yapi == 0 &&
		f.parlaklik_farki == 0.0 &&
		f.kenar_enerji_farki == 0.0 &&
		f.kontrast_farki == 0.0) ? 1 : 0;
}

static int algi_paketi_derin_kopyala(echo_algi_paketi *hedef, const echo_algi_paketi *kaynak)
{
	size_t i;

	if (hedef == NULL || kaynak == NULL) {
		return -1;
	}
	memset(hedef, 0, sizeof(*hedef));

	hedef->zaman = kaynak->zaman;
	hedef->akis_modu = kaynak->akis_modu;
	hedef->durgun = kaynak->durgun;
	hedef->toplam_degisen_piksel = kaynak->toplam_degisen_piksel;
	hedef->genel_degisim_siddeti = kaynak->genel_degisim_siddeti;
	hedef->eylem_karsilastirma = kaynak->eylem_karsilastirma;

	/* Ortam eklentisi metin özeti korunur; ham_veri sahipliği Parça 1'de kalır */
	hedef->ortam_eklentisi_var = kaynak->ortam_eklentisi_var;
	if (kaynak->ortam_eklentisi_var) {
		hedef->ortam_eklentisi = kaynak->ortam_eklentisi;
		hedef->ortam_eklentisi.ham_veri = NULL;
		hedef->ortam_eklentisi.ham_boyut = 0;
		hedef->ortam_eklentisi.serbest_birak = NULL;
	}

	if (echo_yapisal_kopyala(&hedef->genel_sahne, &kaynak->genel_sahne) != 0) {
		echo_algi_paketi_yoket(hedef);
		return -1;
	}

	if (kaynak->degisen_parca_sayisi > 0 && kaynak->degisen_parcalar != NULL) {
		hedef->degisen_parcalar = (echo_degisen_parca *)calloc(
			kaynak->degisen_parca_sayisi, sizeof(echo_degisen_parca));
		if (hedef->degisen_parcalar == NULL) {
			echo_algi_paketi_yoket(hedef);
			return -1;
		}
		hedef->degisen_parca_sayisi = kaynak->degisen_parca_sayisi;

		for (i = 0; i < kaynak->degisen_parca_sayisi; i++) {
			const echo_degisen_parca *kp = &kaynak->degisen_parcalar[i];
			echo_degisen_parca *hp = &hedef->degisen_parcalar[i];

			hp->x = kp->x;
			hp->y = kp->y;
			hp->genislik = kp->genislik;
			hp->yukseklik = kp->yukseklik;
			hp->degisen_piksel_sayisi = kp->degisen_piksel_sayisi;
			hp->degisim_siddeti = kp->degisim_siddeti;
			hp->azami_kanal_farki = kp->azami_kanal_farki;
			hp->icerik_farki = kp->icerik_farki;

			if (echo_yapisal_kopyala(&hp->onceki_icerik, &kp->onceki_icerik) != 0 ||
			    echo_yapisal_kopyala(&hp->sonraki_icerik, &kp->sonraki_icerik) != 0) {
				echo_algi_paketi_yoket(hedef);
				return -1;
			}
		}
	}

	return 0;
}

static void halka_yoket(echo_zincir_halkasi *h)
{
	if (h == NULL) {
		return;
	}
	if (h->gozlem_mevcut) {
		echo_algi_paketi_yoket(&h->gozlem);
	}
	free(h->eslesmeler);
	free(h->zenginlestirmeler);
	memset(h, 0, sizeof(*h));
}

static void zincir_yoket(echo_deneyim_zinciri *z)
{
	size_t i;

	if (z == NULL) {
		return;
	}
	for (i = 0; i < z->halka_sayisi; i++) {
		halka_yoket(&z->halkalar[i]);
	}
	free(z->halkalar);
	memset(z, 0, sizeof(*z));
}

static double olceksiz_oran(double a, double b)
{
	double kucuk;
	double buyuk;

	if (a <= 0.0 && b <= 0.0) {
		return 1.0;
	}
	kucuk = (a < b) ? a : b;
	buyuk = (a > b) ? a : b;
	if (buyuk <= 0.0) {
		return 0.0;
	}
	return kucuk / buyuk;
}

/* ------------------------------------------- sabit eşiksiz içerik yakınlığı */

echo_yakinlik_olcusu echo_parca2_icerik_yakinligi(const echo_yapisal_icerik *onceki,
						  const echo_yapisal_icerik *sonraki)
{
	echo_yakinlik_olcusu olcu;
	size_t birlesim;
	int anahtar_mevcut;
	int kenar_mevcut;

	memset(&olcu, 0, sizeof(olcu));
	if (onceki == NULL || sonraki == NULL) {
		return olcu;
	}

	if (onceki->anahtar_nokta_sayisi == 0 || sonraki->anahtar_nokta_sayisi == 0) {
		/*
		 * En az bir tarafta anahtar nokta yoksa 2048 kovada ortak nokta
		 * matematiksel olarak sıfırdır; Parça 1 echo_icerik_karsilastir ile
		 * bit-birebir özdeş sonuç ek 16 KB memset yapmadan üretilir.
		 */
		int d;
		double yon_kesisim = 0.0;
		double o_top = 0.0;
		double s_top = 0.0;

		for (d = 0; d < 8; d++) {
			double a = onceki->yon_dagilimi[d];
			double b = sonraki->yon_dagilimi[d];
			o_top += a;
			s_top += b;
			yon_kesisim += (a < b) ? a : b;
		}
		olcu.ham_fark.yon_benzerligi =
			(o_top == 0.0 && s_top == 0.0) ? 1.0 : yon_kesisim;
		olcu.ham_fark.kenar_enerji_farki =
			fabs(sonraki->kenar_enerjisi - onceki->kenar_enerjisi);
		olcu.ham_fark.kontrast_farki =
			fabs(sonraki->ortalama_kontrast - onceki->ortalama_kontrast);
		olcu.ham_fark.parlaklik_farki =
			fabs(sonraki->parlaklik_ort - onceki->parlaklik_ort);
		olcu.ham_fark.sabit_kalan_yapi = 0;
		olcu.ham_fark.yeni_beliren_yapi = sonraki->anahtar_nokta_sayisi;
		olcu.ham_fark.kaybolan_yapi = onceki->anahtar_nokta_sayisi;
	} else {
		olcu.ham_fark = echo_icerik_karsilastir(onceki, sonraki);
	}

	birlesim = olcu.ham_fark.sabit_kalan_yapi +
		   olcu.ham_fark.yeni_beliren_yapi +
		   olcu.ham_fark.kaybolan_yapi;
	olcu.yapisal_ortaklik_orani = (birlesim > 0)
		? ((double)olcu.ham_fark.sabit_kalan_yapi / (double)birlesim)
		: 0.0;

	olcu.kenar_enerji_orani = olceksiz_oran(onceki->kenar_enerjisi,
						sonraki->kenar_enerjisi);
	olcu.kontrast_orani = olceksiz_oran(onceki->ortalama_kontrast,
					    sonraki->ortalama_kontrast);

	{
		double p = 1.0 - (olcu.ham_fark.parlaklik_farki / 255.0);
		olcu.parlaklik_yakinligi = (p > 0.0) ? p : 0.0;
	}

	olcu.ortak_anahtar_var = (olcu.ham_fark.sabit_kalan_yapi > 0) ? 1 : 0;

	anahtar_mevcut = (onceki->anahtar_nokta_sayisi > 0 ||
			  sonraki->anahtar_nokta_sayisi > 0);
	kenar_mevcut = (onceki->kenar_enerjisi > 0.0 ||
			sonraki->kenar_enerjisi > 0.0);

	/*
	 * Sıfır sabit eşikli yapısal örtüşme varlığı:
	 *   - En az bir tarafta köşe/şekil anahtar noktası varsa: iki içerikte
	 *     birebir örtüşen en az bir yapısal anahtar nokta (sabit_kalan_yapi > 0)
	 *     olmalıdır.
	 *   - Anahtar nokta olmayıp kenar varsa: her iki tarafta kenar olmalı ve
	 *     yön kesişimi sıfırdan büyük olmalıdır.
	 *   - İki taraf da tamamen düz yüzeyse: yalnızca parlaklık farkı sıfırsa
	 *     tam örtüşme vardır.
	 */
	if (anahtar_mevcut) {
		olcu.icerik_ortustu = (onceki->anahtar_nokta_sayisi > 0 &&
				       sonraki->anahtar_nokta_sayisi > 0 &&
				       olcu.ham_fark.sabit_kalan_yapi > 0) ? 1 : 0;
		olcu.ham_yakinlik_derecesi = (olcu.ham_fark.yon_benzerligi +
					      olcu.yapisal_ortaklik_orani +
					      olcu.kenar_enerji_orani +
					      olcu.kontrast_orani +
					      olcu.parlaklik_yakinligi) / 5.0;
	} else if (kenar_mevcut) {
		olcu.icerik_ortustu = (onceki->kenar_enerjisi > 0.0 &&
				       sonraki->kenar_enerjisi > 0.0 &&
				       olcu.ham_fark.yon_benzerligi > 0.0) ? 1 : 0;
		olcu.ham_yakinlik_derecesi = (olcu.ham_fark.yon_benzerligi +
					      olcu.kenar_enerji_orani +
					      olcu.kontrast_orani +
					      olcu.parlaklik_yakinligi) / 4.0;
	} else {
		olcu.icerik_ortustu = (olcu.ham_fark.parlaklik_farki == 0.0) ? 1 : 0;
		olcu.ham_yakinlik_derecesi = olcu.parlaklik_yakinligi;
	}

	return olcu;
}

/*
 * Parça 1'in echo_icerik_karsilastir çıktısı üzerinden (kaydırma/scroll'a
 * dayanıklı, sıfır sabit eşikli) iki sahnenin yapısal olarak bambaşka bağlamlar
 * olup olmadığını bildirir:
 *   - En az bir tarafta yapısal anahtar nokta varsa: değişen yapısal içerik
 *     (yeni_beliren_yapi + kaybolan_yapi), iki sahnede ortak korunan yapısal
 *     içerikten (2 * sabit_kalan_yapi) fazlaysa farklı sahnedir.
 *   - Aksi hâlde Parça 1 içerik örtüşmesi belirleyicidir.
 */
int echo_parca2_sahne_baska_baglam_mi(const echo_yapisal_icerik *a,
				      const echo_yapisal_icerik *b)
{
	echo_yakinlik_olcusu olcu;

	if (a == NULL || b == NULL) {
		return 0;
	}
	olcu = echo_parca2_icerik_yakinligi(a, b);
	if (a->anahtar_nokta_sayisi > 0 || b->anahtar_nokta_sayisi > 0) {
		size_t degisen = olcu.ham_fark.yeni_beliren_yapi +
				 olcu.ham_fark.kaybolan_yapi;
		size_t korunan = 2u * olcu.ham_fark.sabit_kalan_yapi;
		return (degisen > korunan) ? 1 : 0;
	}
	return olcu.icerik_ortustu ? 0 : 1;
}

static int sahne_konumsal_benzer_mi(const echo_yapisal_icerik *a,
				    const echo_yapisal_icerik *b)
{
	echo_yakinlik_olcusu olcu;

	if (a == NULL || b == NULL) {
		return 0;
	}
	olcu = echo_parca2_icerik_yakinligi(a, b);
	if (!olcu.icerik_ortustu) {
		return 0;
	}
	if (a->anahtar_nokta_sayisi > 0 || b->anahtar_nokta_sayisi > 0) {
		size_t degisen = olcu.ham_fark.yeni_beliren_yapi +
				 olcu.ham_fark.kaybolan_yapi;
		size_t korunan = 2u * olcu.ham_fark.sabit_kalan_yapi;
		return (korunan > degisen) ? 1 : 0;
	}
	return 1;
}

/* ------------------------------------------- dinamik büyüyen dizi yardımcıları */

static int halka_eslesme_ekle(echo_zincir_halkasi *h, const echo_halka_eslesme *es)
{
	if (h->eslesme_sayisi == h->eslesme_kapasitesi) {
		size_t yeni_kap = (h->eslesme_kapasitesi == 0)
			? 16u : h->eslesme_kapasitesi * 2u;
		echo_halka_eslesme *yeni = (echo_halka_eslesme *)realloc(
			h->eslesmeler, yeni_kap * sizeof(echo_halka_eslesme));
		if (yeni == NULL) {
			return -1;
		}
		h->eslesmeler = yeni;
		h->eslesme_kapasitesi = yeni_kap;
	}
	h->eslesmeler[h->eslesme_sayisi++] = *es;
	return 0;
}

static int halka_zenginlestirme_ekle(echo_zincir_halkasi *h,
				     const echo_zenginlestirme_kaydi *zk)
{
	if (h->zenginlestirme_sayisi == h->zenginlestirme_kapasitesi) {
		size_t yeni_kap = (h->zenginlestirme_kapasitesi == 0)
			? 8u : h->zenginlestirme_kapasitesi * 2u;
		echo_zenginlestirme_kaydi *yeni = (echo_zenginlestirme_kaydi *)realloc(
			h->zenginlestirmeler,
			yeni_kap * sizeof(echo_zenginlestirme_kaydi));
		if (yeni == NULL) {
			return -1;
		}
		h->zenginlestirmeler = yeni;
		h->zenginlestirme_kapasitesi = yeni_kap;
	}
	h->zenginlestirmeler[h->zenginlestirme_sayisi++] = *zk;
	return 0;
}

static int uyanan_ekle(echo_hatirlama_sonucu *sonuc, const echo_uyanan_zincir *u)
{
	if (sonuc->uyanan_sayisi == sonuc->uyanan_kapasitesi) {
		size_t yeni_kap = (sonuc->uyanan_kapasitesi == 0)
			? 8u : sonuc->uyanan_kapasitesi * 2u;
		echo_uyanan_zincir *yeni = (echo_uyanan_zincir *)realloc(
			sonuc->uyananlar, yeni_kap * sizeof(echo_uyanan_zincir));
		if (yeni == NULL) {
			return -1;
		}
		sonuc->uyananlar = yeni;
		sonuc->uyanan_kapasitesi = yeni_kap;
	}
	sonuc->uyananlar[sonuc->uyanan_sayisi++] = *u;
	return 0;
}

/*
 * Sıra dışı kanal varışında aynı zincir içinde sağa kayan halkaların
 * dış referans indislerini (eslesmeler ve zenginlestirmeler) günceller.
 */
static void zincir_kayma_indislerini_guncelle(echo_parca2_motor *m,
					      size_t zincir_indisi,
					      size_t ekleme_indisi)
{
	size_t zi;
	size_t hi;
	size_t k;

	for (zi = 0; zi < m->zincir_sayisi; zi++) {
		echo_deneyim_zinciri *z = &m->zincirler[zi];
		for (hi = 0; hi < z->halka_sayisi; hi++) {
			echo_zincir_halkasi *h = &z->halkalar[hi];
			for (k = 0; k < h->eslesme_sayisi; k++) {
				if (h->eslesmeler[k].gecmis_zincir_indisi == zincir_indisi &&
				    h->eslesmeler[k].gecmis_halka_indisi >= ekleme_indisi) {
					h->eslesmeler[k].gecmis_halka_indisi++;
				}
			}
			for (k = 0; k < h->zenginlestirme_sayisi; k++) {
				if (h->zenginlestirmeler[k].kaynak_zincir_indisi == zincir_indisi &&
				    h->zenginlestirmeler[k].kaynak_halka_indisi >= ekleme_indisi) {
					h->zenginlestirmeler[k].kaynak_halka_indisi++;
				}
			}
		}
	}
}

static void zincir_kayma_indislerini_geri_al(echo_parca2_motor *m,
					     size_t zincir_indisi,
					     size_t silinen_indis)
{
	size_t zi;
	size_t hi;
	size_t k;

	for (zi = 0; zi < m->zincir_sayisi; zi++) {
		echo_deneyim_zinciri *z = &m->zincirler[zi];
		for (hi = 0; hi < z->halka_sayisi; hi++) {
			echo_zincir_halkasi *h = &z->halkalar[hi];
			for (k = 0; k < h->eslesme_sayisi; k++) {
				if (h->eslesmeler[k].gecmis_zincir_indisi == zincir_indisi &&
				    h->eslesmeler[k].gecmis_halka_indisi > silinen_indis) {
					h->eslesmeler[k].gecmis_halka_indisi--;
				}
			}
			for (k = 0; k < h->zenginlestirme_sayisi; k++) {
				if (h->zenginlestirmeler[k].kaynak_zincir_indisi == zincir_indisi &&
				    h->zenginlestirmeler[k].kaynak_halka_indisi > silinen_indis) {
					h->zenginlestirmeler[k].kaynak_halka_indisi--;
				}
			}
		}
	}
}

/*
 * Küresel zaman çizgisine yeni halkayı Makine zamanı sırasıyla ekler ve
 * zincir içinde kayan halkaların halka_indisi değerlerini günceller.
 * Bellek ayırması tüm indis mutasyonlarından ÖNCE yapılır.
 */
static int zaman_cizgisine_yerlestir(echo_parca2_motor *m,
				     size_t zincir_indisi,
				     size_t ekleme_indisi,
				     const echo_zincir_halkasi *h)
{
	size_t i;
	size_t konum;

	if (m->zaman_cizgisi_sayisi == m->zaman_cizgisi_kapasitesi) {
		size_t yeni_kap = (m->zaman_cizgisi_kapasitesi == 0)
			? 32u : m->zaman_cizgisi_kapasitesi * 2u;
		echo_zaman_cizgisi_girdisi *yeni = (echo_zaman_cizgisi_girdisi *)realloc(
			m->zaman_cizgisi,
			yeni_kap * sizeof(echo_zaman_cizgisi_girdisi));
		if (yeni == NULL) {
			return -1;
		}
		m->zaman_cizgisi = yeni;
		m->zaman_cizgisi_kapasitesi = yeni_kap;
	}

	/* Aynı zincirde ekleme_indisi ve sonrasına kayan eski girdilerin indisini düzelt */
	for (i = 0; i < m->zaman_cizgisi_sayisi; i++) {
		if (m->zaman_cizgisi[i].zincir_indisi == zincir_indisi &&
		    m->zaman_cizgisi[i].halka_indisi >= ekleme_indisi) {
			m->zaman_cizgisi[i].halka_indisi++;
		}
	}
	zincir_kayma_indislerini_guncelle(m, zincir_indisi, ekleme_indisi);

	konum = m->zaman_cizgisi_sayisi;
	while (konum > 0 && zaman_once_mi(&h->zaman, &m->zaman_cizgisi[konum - 1].zaman)) {
		m->zaman_cizgisi[konum] = m->zaman_cizgisi[konum - 1];
		konum--;
	}

	m->zaman_cizgisi[konum].halka_no = h->halka_no;
	m->zaman_cizgisi[konum].zincir_indisi = zincir_indisi;
	m->zaman_cizgisi[konum].halka_indisi = ekleme_indisi;
	m->zaman_cizgisi[konum].tur = h->tur;
	m->zaman_cizgisi[konum].kaynak_kanal = h->kaynak_kanal;
	m->zaman_cizgisi[konum].zaman = h->zaman;
	m->zaman_cizgisi_sayisi++;

	return 0;
}

/*
 * Bir zincirdeki tüm kronolojik halka bağlantılarını ve hareket -> gözlem
 * ham süre farklarını sabit süre penceresi olmadan günceller.
 */
static void zincir_baglantilarini_hizala(echo_deneyim_zinciri *z, size_t zincir_indisi)
{
	size_t i;
	int son_hareket_var = 0;
	size_t son_hareket_indisi = 0;
	uint64_t son_hareket_no = 0;
	echo_zaman son_hareket_zamani;

	memset(&son_hareket_zamani, 0, sizeof(son_hareket_zamani));

	if (z == NULL || z->halka_sayisi == 0) {
		return;
	}

	for (i = 0; i < z->halka_sayisi; i++) {
		echo_zincir_halkasi *h = &z->halkalar[i];
		h->zincir_indisi = zincir_indisi;
		h->zincir_ici_indis = i;

		if (i > 0) {
			h->onceki_halka_var = 1;
			h->onceki_halka_indisi = i - 1;
			h->onceki_halkadan_gecen_ns =
				zaman_farki_ns(&z->halkalar[i - 1].zaman, &h->zaman);
		} else {
			h->onceki_halka_var = 0;
			h->onceki_halka_indisi = 0;
			h->onceki_halkadan_gecen_ns = 0ULL;
		}

		if (i + 1 < z->halka_sayisi) {
			h->sonraki_halka_var = 1;
			h->sonraki_halka_indisi = i + 1;
		} else {
			h->sonraki_halka_var = 0;
			h->sonraki_halka_indisi = 0;
		}

		if (h->tur == ECHO_HALKA_HAREKET) {
			son_hareket_var = 1;
			son_hareket_indisi = i;
			son_hareket_no = h->halka_no;
			son_hareket_zamani = h->zaman;
			h->ilgili_hareket_var = 0;
			h->ilgili_hareket_halka_no = 0;
			h->ilgili_hareket_zincir_indisi = 0;
			h->ilgili_hareket_halka_indisi = 0;
			h->son_hareketten_gecen_ns = 0ULL;
		} else if (h->tur == ECHO_HALKA_GOZLEM) {
			if (son_hareket_var) {
				h->ilgili_hareket_var = 1;
				h->ilgili_hareket_halka_no = son_hareket_no;
				h->ilgili_hareket_zincir_indisi = zincir_indisi;
				h->ilgili_hareket_halka_indisi = son_hareket_indisi;
				h->son_hareketten_gecen_ns =
					zaman_farki_ns(&son_hareket_zamani, &h->zaman);
			} else if (h->gozlem_mevcut && h->gozlem.eylem_karsilastirma.mevcut) {
				/* Eylem bilgisi Parça 1 paketinden geldiyse gerçek farkı yine koru */
				h->ilgili_hareket_var = 1;
				h->ilgili_hareket_halka_no = 0;
				h->ilgili_hareket_zincir_indisi = zincir_indisi;
				h->ilgili_hareket_halka_indisi = 0;
				h->son_hareketten_gecen_ns = zaman_farki_ns(
					&h->gozlem.eylem_karsilastirma.eylem_zamani,
					&h->zaman);
			} else {
				h->ilgili_hareket_var = 0;
				h->ilgili_hareket_halka_no = 0;
				h->ilgili_hareket_zincir_indisi = 0;
				h->ilgili_hareket_halka_indisi = 0;
				h->son_hareketten_gecen_ns = 0ULL;
			}
		}
	}

	z->baslangic_zamani = z->halkalar[0].zaman;
	z->son_guncelleme_zamani = z->halkalar[z->halka_sayisi - 1].zaman;
}

/*
 * Bir zincire kronolojik Makine zamanı sırasıyla yeni bir halka yuvası açar.
 * Dönen işaretçi sıfırlanmış yeni halkadır; ekleme_indisi_cikti konumunu verir.
 */
static echo_zincir_halkasi *zincire_halka_yuvasini_ac(echo_deneyim_zinciri *z,
						      const echo_zaman *zaman,
						      size_t *ekleme_indisi_cikti)
{
	size_t konum;

	if (z->halka_sayisi == z->halka_kapasitesi) {
		size_t yeni_kap = (z->halka_kapasitesi == 0)
			? 16u : z->halka_kapasitesi * 2u;
		echo_zincir_halkasi *yeni = (echo_zincir_halkasi *)realloc(
			z->halkalar, yeni_kap * sizeof(echo_zincir_halkasi));
		if (yeni == NULL) {
			return NULL;
		}
		z->halkalar = yeni;
		z->halka_kapasitesi = yeni_kap;
	}

	/* Makine zamanına göre kronolojik konum bul (sıra dışı kanal varışında kaydır) */
	konum = z->halka_sayisi;
	while (konum > 0 && zaman_once_mi(zaman, &z->halkalar[konum - 1].zaman)) {
		konum--;
	}

	if (konum < z->halka_sayisi) {
		memmove(&z->halkalar[konum + 1],
			&z->halkalar[konum],
			(z->halka_sayisi - konum) * sizeof(echo_zincir_halkasi));
	}

	z->halka_sayisi++;
	memset(&z->halkalar[konum], 0, sizeof(echo_zincir_halkasi));
	if (ekleme_indisi_cikti != NULL) {
		*ekleme_indisi_cikti = konum;
	}
	return &z->halkalar[konum];
}

/*
 * İki gözlem paketi arasında sabit eşiksiz, filtresiz ve ağırlıksız tam içerik
 * karşılaştırması yapar:
 *   - Genel sahne içeriği (echo_icerik_karsilastir)
 *   - Değişen parçalar: hiçbir parça elenmez veya ağırlıklandırılmaz; şimdiki
 *     her değişen parça geçmiş halkadaki tüm değişen parçalarla doğrudan
 *     echo_icerik_karsilastir üzerinden kıyaslanır ve eşit ortalama alınır.
 */
static echo_halka_eslesme iki_gozlem_karsilastir(const echo_algi_paketi *gecmis_pkt,
						 const echo_algi_paketi *yeni_pkt,
						 size_t gecmis_zi,
						 size_t gecmis_hi,
						 uint64_t gecmis_no)
{
	echo_halka_eslesme es;
	size_t i;
	size_t j;

	memset(&es, 0, sizeof(es));
	es.gecmis_zincir_indisi = gecmis_zi;
	es.gecmis_halka_indisi = gecmis_hi;
	es.gecmis_halka_no = gecmis_no;

	es.genel_sahne_olcusu = echo_parca2_icerik_yakinligi(
		&gecmis_pkt->genel_sahne, &yeni_pkt->genel_sahne);

	/* Tüm değişen parçaları (1x1 dâhil) elemeden, ağırlıksız doğrudan kıyasla */
	if (yeni_pkt->degisen_parca_sayisi > 0 && gecmis_pkt->degisen_parca_sayisi > 0) {
		int ilk_secildi = 0;
		double parca_toplam = 0.0;
		size_t onbellek_sayisi = 0;
		size_t onbellek_yp[256];
		size_t onbellek_gp[256];
		echo_yakinlik_olcusu onbellek_po[256];

		for (i = 0; i < yeni_pkt->degisen_parca_sayisi; i++) {
			const echo_degisen_parca *yp = &yeni_pkt->degisen_parcalar[i];
			int en_iyi_j_var = 0;
			size_t en_iyi_j = 0;
			echo_yakinlik_olcusu en_iyi_po;
			size_t oi;
			int onbellekten = 0;

			memset(&en_iyi_po, 0, sizeof(en_iyi_po));

			/* Birebir aynı yapısal içerikli tekrar parçalarda özdeş sonucu yeniden kullan */
			for (oi = 0; oi < onbellek_sayisi; oi++) {
				const echo_degisen_parca *onceki_yp =
					&yeni_pkt->degisen_parcalar[onbellek_yp[oi]];
				if (sahne_birebir_ayni_mi(&onceki_yp->sonraki_icerik,
							  &yp->sonraki_icerik)) {
					en_iyi_j_var = 1;
					en_iyi_j = onbellek_gp[oi];
					en_iyi_po = onbellek_po[oi];
					onbellekten = 1;
					break;
				}
			}

			if (!onbellekten) {
				for (j = 0; j < gecmis_pkt->degisen_parca_sayisi; j++) {
					const echo_degisen_parca *gp = &gecmis_pkt->degisen_parcalar[j];
					echo_yakinlik_olcusu po = echo_parca2_icerik_yakinligi(
						&gp->sonraki_icerik, &yp->sonraki_icerik);

					if (!en_iyi_j_var ||
					    (po.icerik_ortustu > en_iyi_po.icerik_ortustu) ||
					    (po.icerik_ortustu == en_iyi_po.icerik_ortustu &&
					     po.ham_yakinlik_derecesi > en_iyi_po.ham_yakinlik_derecesi)) {
						en_iyi_j_var = 1;
						en_iyi_j = j;
						en_iyi_po = po;
						if (en_iyi_po.icerik_ortustu &&
						    en_iyi_po.ham_yakinlik_derecesi >= 1.0) {
							break;
						}
					}
				}
				if (onbellek_sayisi < 256u) {
					onbellek_yp[onbellek_sayisi] = i;
					onbellek_gp[onbellek_sayisi] = en_iyi_j;
					onbellek_po[onbellek_sayisi] = en_iyi_po;
					onbellek_sayisi++;
				}
			}

			parca_toplam += en_iyi_po.ham_yakinlik_derecesi;

			if (!ilk_secildi ||
			    (en_iyi_po.icerik_ortustu > es.en_yakin_parca_olcusu.icerik_ortustu) ||
			    (en_iyi_po.icerik_ortustu == es.en_yakin_parca_olcusu.icerik_ortustu &&
			     en_iyi_po.ham_yakinlik_derecesi > es.en_yakin_parca_olcusu.ham_yakinlik_derecesi)) {
				es.parca_karsilastirildi = 1;
				es.simdiki_parca_indisi = i;
				es.gecmis_parca_indisi = en_iyi_j;
				es.en_yakin_parca_olcusu = en_iyi_po;
				ilk_secildi = 1;
			}
		}

		if (es.parca_karsilastirildi) {
			es.tum_parcalar_ortalama_yakinlik =
				parca_toplam / (double)yeni_pkt->degisen_parca_sayisi;
		}
	}

	if (es.parca_karsilastirildi) {
		es.birlesik_ham_yakinlik =
			(es.genel_sahne_olcusu.ham_yakinlik_derecesi +
			 es.tum_parcalar_ortalama_yakinlik) / 2.0;
		es.baglam_ortustu = es.en_yakin_parca_olcusu.icerik_ortustu;
	} else {
		es.birlesik_ham_yakinlik = es.genel_sahne_olcusu.ham_yakinlik_derecesi;
		es.baglam_ortustu = es.genel_sahne_olcusu.icerik_ortustu;
	}

	return es;
}

/*
 * Parça 1'den Eylem öncesiyle karşılaştırma verisi ulaştığında ilgili geçmiş
 * hareket halkasına (ve varsa eylem öncesi ilk referans sahne halkasına)
 * geriye dönük zenginleştirme işler.
 */
static void geriye_donuk_zenginlestir(echo_parca2_motor *m,
				      size_t kaynak_zi,
				      size_t kaynak_hi)
{
	echo_deneyim_zinciri *kaynak_z;
	echo_zincir_halkasi *kaynak_h;
	const echo_eylem_karsilastirma *ek;
	echo_zenginlestirme_kaydi zk;
	int hareket_bulundu = 0;
	size_t hareket_zi = 0;
	size_t hareket_hi = 0;
	int ref_bulundu = 0;
	size_t ref_zi = 0;
	size_t ref_hi = 0;
	size_t zi_ters;
	size_t hi_ters;

	if (m == NULL || kaynak_zi >= m->zincir_sayisi) {
		return;
	}
	kaynak_z = &m->zincirler[kaynak_zi];
	if (kaynak_hi >= kaynak_z->halka_sayisi) {
		return;
	}
	kaynak_h = &kaynak_z->halkalar[kaynak_hi];
	if (!kaynak_h->gozlem_mevcut || !kaynak_h->gozlem.eylem_karsilastirma.mevcut) {
		return;
	}
	ek = &kaynak_h->gozlem.eylem_karsilastirma;

	memset(&zk, 0, sizeof(zk));
	zk.kaynak_gozlem_halka_no = kaynak_h->halka_no;
	zk.kaynak_zincir_indisi = kaynak_zi;
	zk.kaynak_halka_indisi = kaynak_hi;
	zk.gozlem_zamani = kaynak_h->zaman;
	zk.eylemden_gecen_ns = zaman_farki_ns(&ek->eylem_zamani, &kaynak_h->zaman);
	zk.referanstan_gecen_ns = zaman_farki_ns(&ek->referans_zamani, &kaynak_h->zaman);
	zk.eylem = ek->eylem;
	zk.referansa_gore_degisen_px = ek->referansa_gore_degisen_px;
	zk.referansa_gore_siddet = ek->referansa_gore_siddet;
	zk.yeni_beliren_bolge_sayisi = ek->yeni_beliren_bolge_sayisi;
	zk.ilk_sahneye_gore_fark = ek->sahne_farki;

	/* 1. Önce tam Makine zamanı eşleşmesiyle ilgili hareket ve referans halkasını ara */
	for (zi_ters = m->zincir_sayisi; zi_ters > 0; zi_ters--) {
		size_t zi = zi_ters - 1;
		echo_deneyim_zinciri *z = &m->zincirler[zi];
		for (hi_ters = z->halka_sayisi; hi_ters > 0; hi_ters--) {
			size_t hi = hi_ters - 1;
			echo_zincir_halkasi *h = &z->halkalar[hi];
			if (zi == kaynak_zi && hi >= kaynak_hi) {
				continue;
			}
			if (!hareket_bulundu && h->tur == ECHO_HALKA_HAREKET &&
			    h->zaman.makine_ns == ek->eylem_zamani.makine_ns &&
			    ek->eylem_zamani.makine_ns != 0ULL) {
				hareket_bulundu = 1;
				hareket_zi = zi;
				hareket_hi = hi;
			}
			if (!ref_bulundu && h->tur == ECHO_HALKA_GOZLEM &&
			    h->zaman.makine_ns == ek->referans_zamani.makine_ns &&
			    ek->referans_zamani.makine_ns != 0ULL) {
				ref_bulundu = 1;
				ref_zi = zi;
				ref_hi = hi;
			}
		}
	}

	/* 2. Birebir zaman eşleşmesi yoksa aktif zincirde bu gözlemden önceki en yakın halkaları bul */
	if (!hareket_bulundu) {
		for (hi_ters = kaynak_hi; hi_ters > 0; hi_ters--) {
			size_t hi = hi_ters - 1;
			echo_zincir_halkasi *h = &kaynak_z->halkalar[hi];
			if (h->tur == ECHO_HALKA_HAREKET &&
			    (ek->eylem.tur == ECHO_EL_BOS ||
			     hareket_ayni_baglam_mi(&h->hareket, &ek->eylem))) {
				hareket_bulundu = 1;
				hareket_zi = kaynak_zi;
				hareket_hi = hi;
				break;
			}
		}
	}
	if (!ref_bulundu) {
		size_t sinir = (hareket_bulundu && hareket_zi == kaynak_zi)
			? hareket_hi : kaynak_hi;
		for (hi_ters = sinir; hi_ters > 0; hi_ters--) {
			size_t hi = hi_ters - 1;
			if (kaynak_z->halkalar[hi].tur == ECHO_HALKA_GOZLEM) {
				ref_bulundu = 1;
				ref_zi = kaynak_zi;
				ref_hi = hi;
				break;
			}
		}
	}

	if (hareket_bulundu) {
		echo_deneyim_zinciri *hz = &m->zincirler[hareket_zi];
		if (halka_zenginlestirme_ekle(&hz->halkalar[hareket_hi], &zk) == 0) {
			hz->toplam_zenginlestirme++;
		}
	}
	if (ref_bulundu && (!hareket_bulundu || ref_zi != hareket_zi || ref_hi != hareket_hi)) {
		echo_deneyim_zinciri *rz = &m->zincirler[ref_zi];
		if (halka_zenginlestirme_ekle(&rz->halkalar[ref_hi], &zk) == 0) {
			rz->toplam_zenginlestirme++;
		}
	}
}

static const echo_zincir_halkasi *zincirin_son_gozlemini_bul(const echo_deneyim_zinciri *z)
{
	size_t i;

	if (z == NULL || z->halka_sayisi == 0) {
		return NULL;
	}
	for (i = z->halka_sayisi; i > 0; i--) {
		const echo_zincir_halkasi *h = &z->halkalar[i - 1];
		if (h->tur == ECHO_HALKA_GOZLEM && h->gozlem_mevcut) {
			return h;
		}
	}
	return NULL;
}

static int uyanan_sirala_karsilastir(const void *pa, const void *pb)
{
	const echo_uyanan_zincir *a = (const echo_uyanan_zincir *)pa;
	const echo_uyanan_zincir *b = (const echo_uyanan_zincir *)pb;

	if (a->ham_yakinlik_derecesi > b->ham_yakinlik_derecesi) return -1;
	if (a->ham_yakinlik_derecesi < b->ham_yakinlik_derecesi) return 1;

	if (a->hareket_ortusmesi_var > b->hareket_ortusmesi_var) return -1;
	if (a->hareket_ortusmesi_var < b->hareket_ortusmesi_var) return 1;

	if (a->genel_sahne_olcusu.ham_fark.sabit_kalan_yapi >
	    b->genel_sahne_olcusu.ham_fark.sabit_kalan_yapi) return -1;
	if (a->genel_sahne_olcusu.ham_fark.sabit_kalan_yapi <
	    b->genel_sahne_olcusu.ham_fark.sabit_kalan_yapi) return 1;

	if (a->zincir_no < b->zincir_no) return -1;
	if (a->zincir_no > b->zincir_no) return 1;
	return 0;
}

/* ----------------------------------------------------- yaşam döngüsü ve API */

int echo_parca2_baslat(echo_parca2_motor *m, echo_akis_modu akis_modu)
{
	if (m == NULL) {
		return -1;
	}
	memset(m, 0, sizeof(*m));
	m->akis_modu = akis_modu;
	m->sonraki_halka_no = 1ULL;
	m->sonraki_zincir_no = 1ULL;
	return 0;
}

void echo_hatirlama_sonucu_yoket(echo_hatirlama_sonucu *sonuc)
{
	if (sonuc == NULL) {
		return;
	}
	free(sonuc->uyananlar);
	memset(sonuc, 0, sizeof(*sonuc));
}

void echo_parca2_yoket(echo_parca2_motor *m)
{
	size_t i;

	if (m == NULL) {
		return;
	}
	for (i = 0; i < m->zincir_sayisi; i++) {
		zincir_yoket(&m->zincirler[i]);
	}
	free(m->zincirler);
	free(m->zaman_cizgisi);
	echo_hatirlama_sonucu_yoket(&m->son_hatirlama);
	memset(m, 0, sizeof(*m));
}

void echo_parca2_olay_kancasi_tak(echo_parca2_motor *m,
				  echo_parca2_olay_kancasi_fn fn,
				  void *baglam)
{
	if (m == NULL) {
		return;
	}
	m->olay_kancasi = fn;
	m->olay_kancasi_baglami = baglam;
}

int echo_parca2_yeni_zincir_baslat(echo_parca2_motor *m,
				   const char *baslangic_notu,
				   const echo_zaman *zaman_opsiyonel)
{
	echo_deneyim_zinciri *z;
	echo_zaman simdi;

	if (m == NULL) {
		return -1;
	}
	if (m->zincir_sayisi == m->zincir_kapasitesi) {
		size_t yeni_kap = (m->zincir_kapasitesi == 0)
			? 8u : m->zincir_kapasitesi * 2u;
		echo_deneyim_zinciri *yeni = (echo_deneyim_zinciri *)realloc(
			m->zincirler, yeni_kap * sizeof(echo_deneyim_zinciri));
		if (yeni == NULL) {
			return -1;
		}
		m->zincirler = yeni;
		m->zincir_kapasitesi = yeni_kap;
	}

	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	z = &m->zincirler[m->zincir_sayisi];
	memset(z, 0, sizeof(*z));
	z->zincir_no = m->sonraki_zincir_no++;
	z->akis_modu = m->akis_modu;
	z->baslangic_zamani = simdi;
	z->son_guncelleme_zamani = simdi;
	snprintf(z->baslangic_notu, sizeof(z->baslangic_notu), "%s",
		 (baslangic_notu != NULL && baslangic_notu[0] != '\0')
			 ? baslangic_notu
			 : "Canlı deneyim zinciri");

	m->aktif_zincir_indisi = m->zincir_sayisi;
	m->aktif_zincir_var = 1;
	m->zincir_sayisi++;
	return 0;
}

static int dikdortgen_kesisir_mi(int32_t ax, int32_t ay, int32_t aw, int32_t ah,
				int32_t bx, int32_t by, int32_t bw, int32_t bh)
{
	return (ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah);
}

static int icerik_birebir_geri_dondu_mu(const echo_yapisal_icerik *ilk_onceki,
					const echo_yapisal_icerik *ara_sonraki,
					const echo_yapisal_icerik *son_sonraki)
{
	echo_icerik_karsilastirma geri_fark;

	if (sahne_birebir_ayni_mi(ilk_onceki, ara_sonraki)) {
		return 0;
	}
	if (sahne_birebir_ayni_mi(ilk_onceki, son_sonraki)) {
		return 1;
	}

	geri_fark = echo_icerik_karsilastir(ilk_onceki, son_sonraki);
	if (ilk_onceki->anahtar_nokta_sayisi > 0) {
		/* Önceki yapının tüm anahtar noktaları eksiksiz geri geldi, yeni/kaybolan yok */
		if (geri_fark.sabit_kalan_yapi > 0 &&
		    geri_fark.yeni_beliren_yapi == 0 &&
		    geri_fark.kaybolan_yapi == 0) {
			return 1;
		}
	} else if (ara_sonraki->anahtar_nokta_sayisi > 0 &&
		   son_sonraki->anahtar_nokta_sayisi == 0 &&
		   geri_fark.parlaklik_farki == 0.0) {
		/* Düz arka planda beliren yapı tamamen kaybolup aynı düz parlaklığa döndü */
		return 1;
	}
	return 0;
}

/*
 * Aktif zincirde en az bir (hareket -> farklı görsel sonuç -> ilk başlangıç
 * sahnesine tam geri dönüş) döngüsü tamamlandıysa 1 döner. Bu durumda yeni
 * gelen hareket eski zincire karıştırılmadan aynı sahnede ayrı bir dal
 * (yeni zincir) olarak başlatılır.
 *
 * Sıfır sabit eşikli, varsayımsız üç kesin koşul:
 *   1. İlk sahne ile son sahne birebir aynıysa ve arada farklı bir sonuç yaşandıysa,
 *   2. Parça 1'in Eylem öncesiyle karşılaştırma çıktısı ilk referans sahneye
 *      sıfır piksel farkıyla geri dönüldüğünü (referansa_gore_degisen_px == 0)
 *      bildiriyorsa ve arada değişim (> 0) yaşandıysa,
 *   3. Hareket sonrası değişen bir bölgedeki içerik, daha sonraki bir gözlemde
 *      aynı bölgede ilk önceki içeriğine sıfır yeni / sıfır kaybolan yapıyla
 *      tam geri döndüyse ve ardından o bölgede yeni bir sapma olmadıysa.
 */
static int zincir_ilk_sahneye_dondu_mu(const echo_deneyim_zinciri *z,
				       const echo_zaman *yeni_hareket_zamani)
{
	const echo_zincir_halkasi *ilk_g = NULL;
	const echo_zincir_halkasi *son_h = NULL;
	size_t ilk_hareket_indisi = 0;
	int ilk_hareket_var = 0;
	int arada_farkli_sonuc = 0;
	int arada_ref_farki = 0;
	size_t i;

	if (z == NULL || z->halka_sayisi < 2 || z->hareket_sayisi == 0 || z->gozlem_sayisi < 1) {
		return 0;
	}
	son_h = &z->halkalar[z->halka_sayisi - 1];
	if (son_h->tur != ECHO_HALKA_GOZLEM || !son_h->gozlem_mevcut) {
		return 0;
	}
	/* Sıra dışı geçmiş zamana düşen hareket mevcut zincire aittir */
	if (zaman_once_mi(yeni_hareket_zamani, &son_h->zaman)) {
		return 0;
	}

	for (i = 0; i < z->halka_sayisi; i++) {
		if (ilk_g == NULL &&
		    z->halkalar[i].tur == ECHO_HALKA_GOZLEM && z->halkalar[i].gozlem_mevcut) {
			ilk_g = &z->halkalar[i];
		}
		if (!ilk_hareket_var && z->halkalar[i].tur == ECHO_HALKA_HAREKET) {
			ilk_hareket_var = 1;
			ilk_hareket_indisi = i;
		}
	}

	for (i = 0; i + 1 < z->halka_sayisi; i++) {
		const echo_zincir_halkasi *h = &z->halkalar[i];
		if (h->tur == ECHO_HALKA_GOZLEM && h->gozlem_mevcut) {
			if (ilk_g != NULL && h != ilk_g &&
			    !sahne_birebir_ayni_mi(&ilk_g->gozlem.genel_sahne,
						   &h->gozlem.genel_sahne)) {
				arada_farkli_sonuc = 1;
			}
			if (h->gozlem.eylem_karsilastirma.mevcut &&
			    h->gozlem.eylem_karsilastirma.referansa_gore_degisen_px > 0ULL) {
				arada_ref_farki = 1;
			}
		}
	}

	if (ilk_g != NULL && ilk_g != son_h &&
	    sahne_birebir_ayni_mi(&ilk_g->gozlem.genel_sahne, &son_h->gozlem.genel_sahne) &&
	    arada_farkli_sonuc) {
		return 1;
	}

	if (arada_ref_farki && son_h->gozlem.eylem_karsilastirma.mevcut &&
	    son_h->gozlem.eylem_karsilastirma.referansa_gore_degisen_px == 0ULL) {
		return 1;
	}

	/* Koşul 3: Hareket sonrası değişen yerel bölgenin ilk hâline tam geri dönüşü */
	if (ilk_hareket_var) {
		size_t hi_ara;
		for (hi_ara = ilk_hareket_indisi + 1; hi_ara + 1 < z->halka_sayisi; hi_ara++) {
			const echo_zincir_halkasi *h_ara = &z->halkalar[hi_ara];
			size_t pa;

			if (h_ara->tur != ECHO_HALKA_GOZLEM || !h_ara->gozlem_mevcut) {
				continue;
			}
			for (pa = 0; pa < h_ara->gozlem.degisen_parca_sayisi; pa++) {
				const echo_degisen_parca *dp_ara = &h_ara->gozlem.degisen_parcalar[pa];
				size_t hi_son;
				int bolge_dondu = 0;

				for (hi_son = hi_ara + 1; hi_son < z->halka_sayisi; hi_son++) {
					const echo_zincir_halkasi *h_son = &z->halkalar[hi_son];
					size_t ps;

					if (h_son->tur != ECHO_HALKA_GOZLEM || !h_son->gozlem_mevcut) {
						continue;
					}
					for (ps = 0; ps < h_son->gozlem.degisen_parca_sayisi; ps++) {
						const echo_degisen_parca *dp_son =
							&h_son->gozlem.degisen_parcalar[ps];
						if (!dikdortgen_kesisir_mi(dp_ara->x, dp_ara->y,
									   dp_ara->genislik, dp_ara->yukseklik,
									   dp_son->x, dp_son->y,
									   dp_son->genislik, dp_son->yukseklik)) {
							continue;
						}
						if (icerik_birebir_geri_dondu_mu(&dp_ara->onceki_icerik,
										 &dp_ara->sonraki_icerik,
										 &dp_son->sonraki_icerik)) {
							bolge_dondu = 1;
						} else {
							/* Aynı bölge geri döndükten sonra tekrar değiştiyse sıfırla */
							bolge_dondu = 0;
						}
					}
				}
				if (bolge_dondu) {
					return 1;
				}
			}
		}
	}

	return 0;
}

static void zincir_halka_geri_al(echo_parca2_motor *m,
				 echo_deneyim_zinciri *z,
				 size_t zincir_indisi,
				 size_t ekleme_indisi,
				 int zaman_cizgisinden_sil)
{
	uint64_t hedef_no;
	size_t i;

	if (z == NULL || ekleme_indisi >= z->halka_sayisi) {
		return;
	}
	hedef_no = z->halkalar[ekleme_indisi].halka_no;

	if (z->halkalar[ekleme_indisi].tur == ECHO_HALKA_HAREKET && z->hareket_sayisi > 0) {
		z->hareket_sayisi--;
	} else if (z->halkalar[ekleme_indisi].tur == ECHO_HALKA_GOZLEM && z->gozlem_sayisi > 0) {
		z->gozlem_sayisi--;
	}

	halka_yoket(&z->halkalar[ekleme_indisi]);
	if (ekleme_indisi + 1 < z->halka_sayisi) {
		memmove(&z->halkalar[ekleme_indisi],
			&z->halkalar[ekleme_indisi + 1],
			(z->halka_sayisi - ekleme_indisi - 1) * sizeof(echo_zincir_halkasi));
	}
	z->halka_sayisi--;
	zincir_baglantilarini_hizala(z, zincir_indisi);

	if (zaman_cizgisinden_sil && m != NULL) {
		for (i = 0; i < m->zaman_cizgisi_sayisi; i++) {
			if (m->zaman_cizgisi[i].halka_no == hedef_no) {
				if (i + 1 < m->zaman_cizgisi_sayisi) {
					memmove(&m->zaman_cizgisi[i],
						&m->zaman_cizgisi[i + 1],
						(m->zaman_cizgisi_sayisi - i - 1) *
							sizeof(echo_zaman_cizgisi_girdisi));
				}
				m->zaman_cizgisi_sayisi--;
				break;
			}
		}
		for (i = 0; i < m->zaman_cizgisi_sayisi; i++) {
			if (m->zaman_cizgisi[i].zincir_indisi == zincir_indisi &&
			    m->zaman_cizgisi[i].halka_indisi > ekleme_indisi) {
				m->zaman_cizgisi[i].halka_indisi--;
			}
		}
		zincir_kayma_indislerini_geri_al(m, zincir_indisi, ekleme_indisi);
	}
}

static void yeni_bos_zinciri_geri_al(echo_parca2_motor *m,
				     int yeni_zincir_acildi,
				     int onceki_aktif_var,
				     size_t onceki_aktif_indisi)
{
	if (!yeni_zincir_acildi || m == NULL || m->zincir_sayisi == 0) {
		return;
	}
	if (m->zincirler[m->zincir_sayisi - 1].halka_sayisi == 0) {
		zincir_yoket(&m->zincirler[m->zincir_sayisi - 1]);
		m->zincir_sayisi--;
		if (m->sonraki_zincir_no > 1ULL) {
			m->sonraki_zincir_no--;
		}
		m->aktif_zincir_var = onceki_aktif_var;
		m->aktif_zincir_indisi = onceki_aktif_indisi;
	}
}

static int hatirla_ic(const echo_parca2_motor *m,
		      const echo_algi_paketi *paket,
		      const echo_el_olayi *hareketler,
		      size_t hareket_sayisi,
		      uint64_t sorgu_halka_no,
		      size_t aktif_zincir_indisi,
		      int haric_zincir_kullan,
		      int hareket_zorunlu,
		      echo_hatirlama_sonucu *cikti);

static void zincir_hareket_baglamini_hatirla(echo_parca2_motor *m,
					     size_t zincir_indisi,
					     const echo_algi_paketi *paket,
					     uint64_t sorgu_halka_no,
					     int hareket_odakli)
{
	const echo_deneyim_zinciri *z = &m->zincirler[zincir_indisi];
	echo_el_olayi *har_dizi = NULL;
	size_t har_sayisi = 0;
	size_t i;

	if (z->hareket_sayisi > 0) {
		har_dizi = (echo_el_olayi *)malloc(z->hareket_sayisi * sizeof(echo_el_olayi));
		if (har_dizi != NULL) {
			for (i = 0; i < z->halka_sayisi; i++) {
				if (z->halkalar[i].tur == ECHO_HALKA_HAREKET &&
				    z->halkalar[i].hareket_mevcut) {
					har_dizi[har_sayisi++] = z->halkalar[i].hareket;
				}
			}
		}
	} else if (paket->eylem_karsilastirma.mevcut &&
		   paket->eylem_karsilastirma.eylem.tur != ECHO_EL_BOS) {
		har_dizi = (echo_el_olayi *)malloc(sizeof(echo_el_olayi));
		if (har_dizi != NULL) {
			har_dizi[0] = paket->eylem_karsilastirma.eylem;
			har_sayisi = 1;
		}
	}

	echo_hatirlama_sonucu_yoket(&m->son_hatirlama);
	(void)hatirla_ic(m, paket, har_dizi, har_sayisi,
			 sorgu_halka_no, zincir_indisi,
			 hareket_odakli ? 1 : 0,
			 hareket_odakli ? 1 : 0,
			 &m->son_hatirlama);
	free(har_dizi);
}

const echo_zincir_halkasi *echo_parca2_el_hareketi_ekle(echo_parca2_motor *m,
							const echo_el_olayi *olay,
							const echo_zaman *zaman_opsiyonel)
{
	echo_deneyim_zinciri *z;
	echo_zincir_halkasi *h;
	echo_zaman simdi;
	size_t ekleme_indisi = 0;
	int yeni_zincir_acildi = 0;
	int onceki_aktif_var;
	size_t onceki_aktif_indisi;

	if (m == NULL || olay == NULL || olay->tur == ECHO_EL_BOS) {
		return NULL;
	}

	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();
	onceki_aktif_var = m->aktif_zincir_var;
	onceki_aktif_indisi = m->aktif_zincir_indisi;

	if (!m->aktif_zincir_var) {
		if (echo_parca2_yeni_zincir_baslat(m, "İlk hareket akışı", &simdi) != 0) {
			return NULL;
		}
		yeni_zincir_acildi = 1;
	} else if (zincir_ilk_sahneye_dondu_mu(&m->zincirler[m->aktif_zincir_indisi], &simdi)) {
		/*
		 * Aynı başlangıç sahnesine tam geri dönülüp yeni bir hareket dalı
		 * başlatıldı: eski zincir bozulmadan ve sahte/kopya halka üretmeden
		 * yeni zincir açılır; önceki gerçek başlangıç halkasına salt-okunur
		 * bağ bırakılır.
		 */
		size_t eski_zi = m->aktif_zincir_indisi;
		size_t eski_hi = m->zincirler[eski_zi].halka_sayisi - 1;

		if (echo_parca2_yeni_zincir_baslat(m, "Aynı sahnede yeni hareket dalı", &simdi) != 0) {
			return NULL;
		}
		yeni_zincir_acildi = 1;
		m->zincirler[m->aktif_zincir_indisi].baslangic_baglam_halka_var = 1;
		m->zincirler[m->aktif_zincir_indisi].baslangic_baglam_zincir_indisi = eski_zi;
		m->zincirler[m->aktif_zincir_indisi].baslangic_baglam_halka_indisi = eski_hi;
	}

	z = &m->zincirler[m->aktif_zincir_indisi];
	h = zincire_halka_yuvasini_ac(z, &simdi, &ekleme_indisi);
	if (h == NULL) {
		yeni_bos_zinciri_geri_al(m, yeni_zincir_acildi, onceki_aktif_var, onceki_aktif_indisi);
		return NULL;
	}

	h->halka_no = m->sonraki_halka_no++;
	h->zincir_indisi = m->aktif_zincir_indisi;
	h->zincir_ici_indis = ekleme_indisi;
	h->tur = ECHO_HALKA_HAREKET;
	h->kaynak_kanal = ECHO_KANAL_EL;
	h->akis_modu = m->akis_modu;
	h->zaman = simdi;
	h->hareket_mevcut = 1;
	h->hareket = *olay;
	if (h->hareket.ham_metin[0] == '\0') {
		echo_el_olay_metin(&h->hareket, h->hareket.ham_metin,
				   sizeof(h->hareket.ham_metin));
	}

	z->hareket_sayisi++;
	zincir_baglantilarini_hizala(z, m->aktif_zincir_indisi);

	if (zaman_cizgisine_yerlestir(m, m->aktif_zincir_indisi, ekleme_indisi,
				      &z->halkalar[ekleme_indisi]) != 0) {
		zincir_halka_geri_al(m, z, m->aktif_zincir_indisi, ekleme_indisi, 0);
		if (m->sonraki_halka_no > 1ULL) m->sonraki_halka_no--;
		yeni_bos_zinciri_geri_al(m, yeni_zincir_acildi, onceki_aktif_var, onceki_aktif_indisi);
		return NULL;
	}

	/*
	 * Sıra dışı kanal varışı: El hareketi, kendinden sonraki bir gözlem paketinden
	 * sonra ulaştıysa o gözlemdeki Eylem öncesiyle karşılaştırma verisini bu
	 * hareket halkasına geriye dönük işle.
	 */
	if (ekleme_indisi + 1 < z->halka_sayisi) {
		size_t hi;
		echo_zincir_halkasi *har_h = &z->halkalar[ekleme_indisi];
		for (hi = ekleme_indisi + 1; hi < z->halka_sayisi; hi++) {
			const echo_zincir_halkasi *gh = &z->halkalar[hi];
			const echo_eylem_karsilastirma *ek;
			echo_zenginlestirme_kaydi zk;

			if (gh->tur != ECHO_HALKA_GOZLEM || !gh->gozlem_mevcut ||
			    !gh->gozlem.eylem_karsilastirma.mevcut) {
				continue;
			}
			ek = &gh->gozlem.eylem_karsilastirma;
			if (ek->eylem_zamani.makine_ns != har_h->zaman.makine_ns &&
			    !hareket_ayni_baglam_mi(&har_h->hareket, &ek->eylem)) {
				continue;
			}
			memset(&zk, 0, sizeof(zk));
			zk.kaynak_gozlem_halka_no = gh->halka_no;
			zk.kaynak_zincir_indisi = m->aktif_zincir_indisi;
			zk.kaynak_halka_indisi = hi;
			zk.gozlem_zamani = gh->zaman;
			zk.eylemden_gecen_ns = zaman_farki_ns(&har_h->zaman, &gh->zaman);
			zk.referanstan_gecen_ns = zaman_farki_ns(&ek->referans_zamani, &gh->zaman);
			zk.eylem = ek->eylem;
			zk.referansa_gore_degisen_px = ek->referansa_gore_degisen_px;
			zk.referansa_gore_siddet = ek->referansa_gore_siddet;
			zk.yeni_beliren_bolge_sayisi = ek->yeni_beliren_bolge_sayisi;
			zk.ilk_sahneye_gore_fark = ek->sahne_farki;
			if (halka_zenginlestirme_ekle(har_h, &zk) == 0) {
				z->toplam_zenginlestirme++;
			}
		}
	}

	m->son_halka_var = 1;
	m->son_zincir_indisi = m->aktif_zincir_indisi;
	m->son_halka_indisi = ekleme_indisi;

	/* Aktif zincirde son gözlem (veya dallanılan başlangıç bağlamı) varsa hatırlamayı tazele */
	{
		const echo_zincir_halkasi *son_g = zincirin_son_gozlemini_bul(z);
		if (son_g == NULL && z->baslangic_baglam_halka_var &&
		    z->baslangic_baglam_zincir_indisi < m->zincir_sayisi) {
			const echo_deneyim_zinciri *bz = &m->zincirler[z->baslangic_baglam_zincir_indisi];
			if (z->baslangic_baglam_halka_indisi < bz->halka_sayisi &&
			    bz->halkalar[z->baslangic_baglam_halka_indisi].gozlem_mevcut) {
				son_g = &bz->halkalar[z->baslangic_baglam_halka_indisi];
			}
		}
		if (son_g != NULL) {
			int eylem_odakli = (olay->tur == ECHO_EL_BTN_DOWN ||
					    olay->tur == ECHO_EL_KEY_DOWN ||
					    olay->tur == ECHO_EL_MOVE_ABS) ? 1 : 0;
			zincir_hareket_baglamini_hatirla(m, m->aktif_zincir_indisi,
							 &son_g->gozlem,
							 son_g->halka_no,
							 eylem_odakli);
		}
	}

	if (m->olay_kancasi != NULL) {
		m->olay_kancasi(m->olay_kancasi_baglami,
				&z->halkalar[ekleme_indisi],
				&m->son_hatirlama);
	}

	return &z->halkalar[ekleme_indisi];
}

const echo_zincir_halkasi *echo_parca2_gozlem_ekle(echo_parca2_motor *m,
						   const echo_algi_paketi *paket)
{
	echo_deneyim_zinciri *z;
	echo_zincir_halkasi *h;
	size_t ekleme_indisi = 0;
	size_t zi;
	size_t hi;
	int yeni_zincir_gerekli = 0;
	int yeni_zincir_acildi = 0;
	int onceki_aktif_var;
	size_t onceki_aktif_indisi;

	if (m == NULL || paket == NULL) {
		return NULL;
	}
	onceki_aktif_var = m->aktif_zincir_var;
	onceki_aktif_indisi = m->aktif_zincir_indisi;

	if (!m->aktif_zincir_var) {
		yeni_zincir_gerekli = 1;
	} else {
		const echo_deneyim_zinciri *aktif = &m->zincirler[m->aktif_zincir_indisi];
		const echo_zincir_halkasi *son_g = zincirin_son_gozlemini_bul(aktif);
		int son_olay_hareket = (aktif->halka_sayisi > 0 &&
					aktif->halkalar[aktif->halka_sayisi - 1].tur ==
					ECHO_HALKA_HAREKET);

		/*
		 * Çok adımlı deneyim zinciri devamlılığı (sıfır sabit eşik):
		 *   - Eylem sonrası karşılaştırma taşıyorsa veya az önce hareket
		 *     geldiyse kesinlikle aktif zincirin devamıdır.
		 *   - Önceki gözlemle en ufak yapısal örtüşme varsa (icerik_ortustu == 1)
		 *     aynı zincirde art arda örülür.
		 *   - Tamamen sıfır yapısal örtüşmeli bambaşka bir sahne bağlamına
		 *     geçildiyse, hiçbir eski kayıt silinmeden yeni zincir açılır.
		 */
		if (son_g != NULL && !son_olay_hareket && !paket->eylem_karsilastirma.mevcut) {
			echo_yakinlik_olcusu devamlilik = echo_parca2_icerik_yakinligi(
				&son_g->gozlem.genel_sahne, &paket->genel_sahne);
			if (!devamlilik.icerik_ortustu) {
				yeni_zincir_gerekli = 1;
			}
		}
	}

	if (yeni_zincir_gerekli) {
		const char *not_metni = (m->zincir_sayisi == 0)
			? "İlk sahne akışı"
			: "Yeni sahne bağlamı";
		if (echo_parca2_yeni_zincir_baslat(m, not_metni, &paket->zaman) != 0) {
			return NULL;
		}
		yeni_zincir_acildi = 1;
	}

	z = &m->zincirler[m->aktif_zincir_indisi];
	h = zincire_halka_yuvasini_ac(z, &paket->zaman, &ekleme_indisi);
	if (h == NULL) {
		yeni_bos_zinciri_geri_al(m, yeni_zincir_acildi, onceki_aktif_var, onceki_aktif_indisi);
		return NULL;
	}

	h->halka_no = m->sonraki_halka_no++;
	h->zincir_indisi = m->aktif_zincir_indisi;
	h->zincir_ici_indis = ekleme_indisi;
	h->tur = ECHO_HALKA_GOZLEM;
	h->kaynak_kanal = ECHO_KANAL_GOZ;
	h->akis_modu = paket->akis_modu;
	h->zaman = paket->zaman;

	if (algi_paketi_derin_kopyala(&h->gozlem, paket) != 0) {
		/* Başarısız ayırmada açılan yuvayı, sayaçları ve varsa yeni boş zinciri geri al */
		if (ekleme_indisi + 1 < z->halka_sayisi) {
			memmove(&z->halkalar[ekleme_indisi],
				&z->halkalar[ekleme_indisi + 1],
				(z->halka_sayisi - ekleme_indisi - 1) * sizeof(echo_zincir_halkasi));
		}
		z->halka_sayisi--;
		if (m->sonraki_halka_no > 1ULL) m->sonraki_halka_no--;
		yeni_bos_zinciri_geri_al(m, yeni_zincir_acildi, onceki_aktif_var, onceki_aktif_indisi);
		return NULL;
	}
	h->gozlem_mevcut = 1;
	z->gozlem_sayisi++;

	/* 1. Zaman çizgisi ve hareket->gözlem ham sürelerini hizala */
	zincir_baglantilarini_hizala(z, m->aktif_zincir_indisi);
	if (zaman_cizgisine_yerlestir(m, m->aktif_zincir_indisi, ekleme_indisi,
				      &z->halkalar[ekleme_indisi]) != 0) {
		zincir_halka_geri_al(m, z, m->aktif_zincir_indisi, ekleme_indisi, 0);
		if (m->sonraki_halka_no > 1ULL) m->sonraki_halka_no--;
		yeni_bos_zinciri_geri_al(m, yeni_zincir_acildi, onceki_aktif_var, onceki_aktif_indisi);
		return NULL;
	}

	/* 2. Sabit eşiksiz içerik eşleştirme: tüm geçmiş gözlem halkalarıyla ham kıyaslama */
	h = &z->halkalar[ekleme_indisi];
	for (zi = 0; zi < m->zincir_sayisi; zi++) {
		const echo_deneyim_zinciri *gz = &m->zincirler[zi];
		for (hi = 0; hi < gz->halka_sayisi; hi++) {
			const echo_zincir_halkasi *gh = &gz->halkalar[hi];
			echo_halka_eslesme es;

			if (zi == m->aktif_zincir_indisi && hi == ekleme_indisi) {
				continue;
			}
			if (gh->tur != ECHO_HALKA_GOZLEM || !gh->gozlem_mevcut) {
				continue;
			}

			es = iki_gozlem_karsilastir(&gh->gozlem, &h->gozlem,
						    zi, hi, gh->halka_no);
			if (halka_eslesme_ekle(h, &es) != 0) {
				zincir_halka_geri_al(m, z, m->aktif_zincir_indisi, ekleme_indisi, 1);
				if (m->sonraki_halka_no > 1ULL) m->sonraki_halka_no--;
				yeni_bos_zinciri_geri_al(m, yeni_zincir_acildi, onceki_aktif_var, onceki_aktif_indisi);
				return NULL;
			}
		}
	}

	/* 4. Eylem öncesiyle karşılaştırma verisi varsa ilgili geçmiş halkayı zenginleştir */
	if (h->gozlem.eylem_karsilastirma.mevcut) {
		geriye_donuk_zenginlestir(m, m->aktif_zincir_indisi, ekleme_indisi);
	}

	m->son_halka_var = 1;
	m->son_zincir_indisi = m->aktif_zincir_indisi;
	m->son_halka_indisi = ekleme_indisi;

	/* 5. Silmesiz ve unutmasız hatırlama / hatırlamama */
	zincir_hareket_baglamini_hatirla(m, m->aktif_zincir_indisi,
					 &h->gozlem, h->halka_no, 0);

	if (m->olay_kancasi != NULL) {
		m->olay_kancasi(m->olay_kancasi_baglami,
				&z->halkalar[ekleme_indisi],
				&m->son_hatirlama);
	}

	return &z->halkalar[ekleme_indisi];
}

static size_t zaman_cizgisi_konumu_bul(const echo_parca2_motor *m, uint64_t halka_no)
{
	size_t i;

	if (m == NULL || halka_no == 0ULL) {
		return (m != NULL) ? m->zaman_cizgisi_sayisi : 0u;
	}
	for (i = m->zaman_cizgisi_sayisi; i > 0; i--) {
		if (m->zaman_cizgisi[i - 1].halka_no == halka_no) {
			return i - 1;
		}
	}
	return m->zaman_cizgisi_sayisi;
}

static const echo_zincir_halkasi *zaman_cizgisi_halkasi(const echo_parca2_motor *m, size_t ti)
{
	const echo_zaman_cizgisi_girdisi *g;

	if (m == NULL || ti >= m->zaman_cizgisi_sayisi) {
		return NULL;
	}
	g = &m->zaman_cizgisi[ti];
	if (g->zincir_indisi >= m->zincir_sayisi ||
	    g->halka_indisi >= m->zincirler[g->zincir_indisi].halka_sayisi) {
		return NULL;
	}
	return &m->zincirler[g->zincir_indisi].halkalar[g->halka_indisi];
}

static int zincirde_devam_farkli_gozlem_var_mi(const echo_deneyim_zinciri *z,
					       size_t halka_indisi,
					       int baglamdan_geldi,
					       const echo_zincir_halkasi *gh)
{
	size_t hi;
	size_t bas = baglamdan_geldi ? 0u : (halka_indisi + 1u);

	if (z == NULL || gh == NULL || !gh->gozlem_mevcut) {
		return 0;
	}
	for (hi = bas; hi < z->halka_sayisi; hi++) {
		const echo_zincir_halkasi *nh = &z->halkalar[hi];
		if (nh->tur == ECHO_HALKA_GOZLEM && nh->gozlem_mevcut &&
		    !sahne_birebir_ayni_mi(&gh->gozlem.genel_sahne,
					   &nh->gozlem.genel_sahne)) {
			return 1;
		}
	}
	return 0;
}

static int hatirla_ic(const echo_parca2_motor *m,
		      const echo_algi_paketi *paket,
		      const echo_el_olayi *hareketler,
		      size_t hareket_sayisi,
		      uint64_t sorgu_halka_no,
		      size_t aktif_zincir_indisi,
		      int haric_zincir_kullan,
		      int hareket_zorunlu,
		      echo_hatirlama_sonucu *cikti)
{
	size_t zi;
	size_t hi;
	size_t si;
	size_t ti;
	size_t sorgu_zc_son;
	size_t son_farkli_ti = (size_t)-1;
	size_t son_eylem_ti = (size_t)-1;

	if (m == NULL || paket == NULL || cikti == NULL) {
		return -1;
	}

	memset(cikti, 0, sizeof(*cikti));
	cikti->sorgu_zamani = paket->zaman;

	sorgu_zc_son = (sorgu_halka_no != 0ULL)
		? zaman_cizgisi_konumu_bul(m, sorgu_halka_no)
		: m->zaman_cizgisi_sayisi;

	const echo_zincir_halkasi *sorgu_h =
		(sorgu_halka_no != 0ULL && sorgu_zc_son < m->zaman_cizgisi_sayisi)
			? zaman_cizgisi_halkasi(m, sorgu_zc_son) : NULL;
	if (sorgu_h != NULL && sorgu_h->halka_no != sorgu_halka_no) {
		sorgu_h = NULL;
	}

	/*
	 * Sıfır sabit eşikli, sıfır sabit süreli ön tarama (O(N)):
	 *   - Şimdiki sahneden konumsal olarak ayrılmış (bambaşka bağlam) en son
	 *     gözlem konumunu (son_farkli_ti) ve en son tıklama/tuş eylemini
	 *     (son_eylem_ti) belirle.
	 *   - Böylece araya farklı bir sahne/olay girmeden hemen önceki anlık
	 *     kendi karesini çağırmak önlenir.
	 */
	for (ti = sorgu_zc_son; ti > 0; ti--) {
		const echo_zincir_halkasi *th = zaman_cizgisi_halkasi(m, ti - 1);
		if (th == NULL) {
			continue;
		}
		if (son_farkli_ti == (size_t)-1 &&
		    th->tur == ECHO_HALKA_GOZLEM && th->gozlem_mevcut &&
		    echo_parca2_sahne_baska_baglam_mi(&th->gozlem.genel_sahne,
						      &paket->genel_sahne)) {
			son_farkli_ti = ti - 1;
		}
		if (son_eylem_ti == (size_t)-1 &&
		    th->tur == ECHO_HALKA_HAREKET && th->hareket_mevcut &&
		    (th->hareket.tur == ECHO_EL_BTN_DOWN ||
		     th->hareket.tur == ECHO_EL_KEY_DOWN)) {
			son_eylem_ti = ti - 1;
		}
		if (son_farkli_ti != (size_t)-1 && son_eylem_ti != (size_t)-1) {
			break;
		}
	}

	for (zi = 0; zi < m->zincir_sayisi; zi++) {
		const echo_deneyim_zinciri *z = &m->zincirler[zi];
		int aday_secildi = 0;
		int aday_zincir_devami_var = 0;
		size_t aday_zc_konum = 0;
		echo_uyanan_zincir aday;
		size_t ortusen_har = 0;
		echo_el_olayi bulunan_har;
		int zincirde_degisen_parca_var = 0;
		int zincirde_hareket_var = 0;
		double hareket_uyum_orani = 0.0;

		if (haric_zincir_kullan && zi == aktif_zincir_indisi) {
			continue;
		}
		if (z->halka_sayisi == 0) {
			continue;
		}

		cikti->incelenen_gecmis_zincir++;
		memset(&aday, 0, sizeof(aday));
		memset(&bulunan_har, 0, sizeof(bulunan_har));

		/* Geçmiş zincirdeki hareket varlığını ve değişen parça varlığını tara */
		int zincirde_konum_var = 0;
		int sorguda_konum_var = 0;
		int zincirde_tik_var = 0;
		int sorguda_tik_var = 0;
		int sorguda_tus_var = 0;
		int konum_ortustu = 0;
		size_t ortusen_tus = 0;
		int hareket_baglami_uyumlu = 1;

		for (hi = 0; hi < z->halka_sayisi; hi++) {
			const echo_zincir_halkasi *gh = &z->halkalar[hi];
			if (gh->tur == ECHO_HALKA_HAREKET && gh->hareket_mevcut) {
				zincirde_hareket_var = 1;
				if (gh->hareket.tur == ECHO_EL_MOVE_ABS) {
					zincirde_konum_var = 1;
				} else if (gh->hareket.tur == ECHO_EL_BTN_DOWN) {
					zincirde_tik_var = 1;
				}
			} else if (gh->tur == ECHO_HALKA_GOZLEM && gh->gozlem_mevcut) {
				if (gh->gozlem.degisen_parca_sayisi > 0) {
					zincirde_degisen_parca_var = 1;
				}
			}
		}

		/* Sorgu hareket bağlamının geçmiş zincirle doğal örtüşme oranı */
		if (hareketler != NULL && hareket_sayisi > 0 && zincirde_hareket_var) {
			for (si = 0; si < hareket_sayisi; si++) {
				if (hareketler[si].tur == ECHO_EL_MOVE_ABS) {
					sorguda_konum_var = 1;
				} else if (hareketler[si].tur == ECHO_EL_BTN_DOWN) {
					sorguda_tik_var = 1;
				} else if (hareketler[si].tur == ECHO_EL_KEY_DOWN) {
					sorguda_tus_var = 1;
				}
				for (hi = 0; hi < z->halka_sayisi; hi++) {
					const echo_zincir_halkasi *gh = &z->halkalar[hi];
					if (gh->tur == ECHO_HALKA_HAREKET && gh->hareket_mevcut &&
					    hareket_ayni_baglam_mi(&gh->hareket, &hareketler[si])) {
						ortusen_har++;
						bulunan_har = gh->hareket;
						if (gh->hareket.tur == ECHO_EL_MOVE_ABS) {
							konum_ortustu = 1;
						} else if (gh->hareket.tur == ECHO_EL_KEY_DOWN ||
							   gh->hareket.tur == ECHO_EL_KEY_UP) {
							ortusen_tus++;
						}
						break;
					}
				}
			}
			hareket_uyum_orani = (double)ortusen_har / (double)hareket_sayisi;
			if (sorguda_tik_var && zincirde_tik_var &&
			    sorguda_konum_var && zincirde_konum_var &&
			    !konum_ortustu && ortusen_tus == 0) {
				/* Farklı konumlardaki fare tıklamaları yalnızca aynı düğme diye birleştirilmez */
				hareket_baglami_uyumlu = 0;
			} else if (hareket_zorunlu && (sorguda_tik_var || sorguda_tus_var) &&
				   ortusen_har == 0) {
				hareket_baglami_uyumlu = 0;
			}
		}

		/* Geçmiş zincirdeki tüm gözlem halkalarını (ve varsa dallanılan başlangıç bağlamını) kıyasla */
		for (hi = 0; hi <= z->halka_sayisi; hi++) {
			const echo_zincir_halkasi *gh = NULL;
			size_t gosterilen_hi = hi;
			int baglamdan_geldi = 0;
			size_t ti_g;
			echo_halka_eslesme es;
			int arada_farkli_olay = 0;
			int gercek_ortusme = 0;
			int zincir_devami_var = 0;
			double aday_yakinlik;

			if (hi < z->halka_sayisi) {
				gh = &z->halkalar[hi];
			} else if (z->baslangic_baglam_halka_var &&
				   z->baslangic_baglam_zincir_indisi < m->zincir_sayisi) {
				const echo_deneyim_zinciri *bz =
					&m->zincirler[z->baslangic_baglam_zincir_indisi];
				if (z->baslangic_baglam_halka_indisi < bz->halka_sayisi) {
					gh = &bz->halkalar[z->baslangic_baglam_halka_indisi];
					gosterilen_hi = 0;
					baglamdan_geldi = 1;
				}
			}

			if (gh == NULL || gh->tur != ECHO_HALKA_GOZLEM || !gh->gozlem_mevcut) {
				continue;
			}
			if (sorgu_halka_no != 0ULL && gh->halka_no == sorgu_halka_no) {
				continue;
			}
			ti_g = zaman_cizgisi_konumu_bul(m, gh->halka_no);
			if (ti_g >= sorgu_zc_son) {
				continue;
			}

			cikti->incelenen_gecmis_halka++;

			{
				int hazir_es = 0;
				if (sorgu_h != NULL && sorgu_h->eslesme_sayisi > 0) {
					size_t ei;
					for (ei = 0; ei < sorgu_h->eslesme_sayisi; ei++) {
						if (sorgu_h->eslesmeler[ei].gecmis_halka_no == gh->halka_no) {
							es = sorgu_h->eslesmeler[ei];
							es.gecmis_zincir_indisi = zi;
							es.gecmis_halka_indisi = gosterilen_hi;
							hazir_es = 1;
							break;
						}
					}
				}
				if (!hazir_es) {
					es = iki_gozlem_karsilastir(&gh->gozlem, paket,
								    zi, gosterilen_hi, gh->halka_no);
				}
			}

			/*
			 * Düzeltme 1 (sıfır sabit eşik, sıfır sabit süre):
			 *   Anlık kendi karesini değil, araya gerçekten farklı bir sahne
			 *   veya eylem+görsel sapma girdikten sonra tekrar karşılaşılan
			 *   gerçek geçmiş anıyı çağır.
			 */
			if (son_farkli_ti != (size_t)-1 && ti_g < son_farkli_ti) {
				const echo_zincir_halkasi *gm_son =
					zaman_cizgisi_halkasi(m, son_farkli_ti);
				if (gm_son != NULL && gm_son->gozlem_mevcut &&
				    echo_parca2_sahne_baska_baglam_mi(&gm_son->gozlem.genel_sahne,
								      &gh->gozlem.genel_sahne)) {
					arada_farkli_olay = 1;
				} else {
					for (ti = son_farkli_ti; ti > ti_g; ti--) {
						const echo_zincir_halkasi *gm =
							zaman_cizgisi_halkasi(m, ti - 1);
						if (gm == NULL || gm->tur != ECHO_HALKA_GOZLEM ||
						    !gm->gozlem_mevcut) {
							continue;
						}
						if (echo_parca2_sahne_baska_baglam_mi(
							&gm->gozlem.genel_sahne, &paket->genel_sahne) &&
						    echo_parca2_sahne_baska_baglam_mi(
							&gm->gozlem.genel_sahne, &gh->gozlem.genel_sahne)) {
							arada_farkli_olay = 1;
							break;
						}
					}
				}
			}

			if (!arada_farkli_olay && zi != aktif_zincir_indisi &&
			    son_eylem_ti != (size_t)-1 && ti_g < son_eylem_ti) {
				double y_hedef = es.genel_sahne_olcusu.ham_yakinlik_derecesi;
				for (ti = ti_g + 1; ti < sorgu_zc_son; ti++) {
					const echo_zincir_halkasi *gm =
						zaman_cizgisi_halkasi(m, ti);
					echo_yakinlik_olcusu y_ms;
					echo_yakinlik_olcusu y_mg;

					if (gm == NULL || gm->tur != ECHO_HALKA_GOZLEM ||
					    !gm->gozlem_mevcut) {
						continue;
					}
					y_ms = echo_parca2_icerik_yakinligi(
						&gm->gozlem.genel_sahne, &paket->genel_sahne);
					y_mg = echo_parca2_icerik_yakinligi(
						&gm->gozlem.genel_sahne, &gh->gozlem.genel_sahne);
					if (y_ms.ham_yakinlik_derecesi < y_hedef &&
					    y_mg.ham_yakinlik_derecesi < y_hedef) {
						arada_farkli_olay = 1;
						break;
					}
				}
			}

			if (!arada_farkli_olay) {
				continue;
			}

			/*
			 * Sıfır sabit eşikli bağlam örtüşmesi (hatırlama / hatırlamama):
			 *   - Bambaşka bir sahne bağlamı (konumsal ayrım) zorla eşleştirilmez.
			 *   - Genel sahne konumsal olarak korunuyorsa (ör. A -> B -> C -> A)
			 *     eski A ilk kare olsa bile (degisen_parca_sayisi == 0) doğrudan uyanır.
			 *   - Değişen parçalar varsa parçalar arası içerik örtüşmesi de değerlendirilir.
			 */
			if (hareket_baglami_uyumlu &&
			    !echo_parca2_sahne_baska_baglam_mi(&gh->gozlem.genel_sahne,
							       &paket->genel_sahne)) {
				if (es.genel_sahne_olcusu.icerik_ortustu &&
				    sahne_konumsal_benzer_mi(&gh->gozlem.genel_sahne,
							     &paket->genel_sahne)) {
					gercek_ortusme = 1;
				} else if (paket->degisen_parca_sayisi > 0) {
					if (es.parca_karsilastirildi &&
					    es.en_yakin_parca_olcusu.icerik_ortustu) {
						gercek_ortusme = 1;
					} else if (!zincirde_degisen_parca_var &&
						   es.genel_sahne_olcusu.icerik_ortustu) {
						gercek_ortusme = 1;
					}
				} else if (es.genel_sahne_olcusu.icerik_ortustu) {
					gercek_ortusme = 1;
				}
			}

			if (!gercek_ortusme) {
				continue;
			}

			/* Ham yakınlık derecesi: uydurma katsayı olmadan eşit bileşen birleşimi */
			if (hareket_sayisi > 0 && zincirde_hareket_var && ortusen_har > 0) {
				aday_yakinlik = (es.birlesik_ham_yakinlik + hareket_uyum_orani) / 2.0;
			} else {
				aday_yakinlik = es.birlesik_ham_yakinlik;
			}

			zincir_devami_var = zincirde_devam_farkli_gozlem_var_mi(
				z, gosterilen_hi, baglamdan_geldi, gh);

			if (!aday_secildi ||
			    aday_yakinlik > aday.ham_yakinlik_derecesi ||
			    (aday_yakinlik == aday.ham_yakinlik_derecesi &&
			     (zincir_devami_var > aday_zincir_devami_var ||
			      (zincir_devami_var == aday_zincir_devami_var &&
			       ti_g > aday_zc_konum)))) {
				aday.zincir_indisi = zi;
				aday.zincir_no = z->zincir_no;
				aday.en_yakin_halka_indisi = gosterilen_hi;
				aday.en_yakin_halka_no = gh->halka_no;
				aday.en_yakin_halka_zamani = gh->zaman;
				aday.genel_sahne_olcusu = es.genel_sahne_olcusu;
				aday.parca_ortusmesi_var =
					(es.parca_karsilastirildi &&
					 es.en_yakin_parca_olcusu.icerik_ortustu) ? 1 : 0;
				aday.en_yakin_parca_olcusu = es.en_yakin_parca_olcusu;
				aday.hareket_ortusmesi_var = (ortusen_har > 0) ? 1 : 0;
				aday.ortusen_hareket_sayisi = ortusen_har;
				aday.ortusen_hareket = bulunan_har;
				aday.ham_yakinlik_derecesi = aday_yakinlik;
				aday.zincir_toplam_halka = (uint64_t)z->halka_sayisi;
				aday.zincir_zenginlestirme_sayisi = z->toplam_zenginlestirme;
				aday_zincir_devami_var = zincir_devami_var;
				aday_zc_konum = ti_g;
				aday_secildi = 1;
			}
		}

		if (aday_secildi) {
			if (uyanan_ekle(cikti, &aday) != 0) {
				echo_hatirlama_sonucu_yoket(cikti);
				return -1;
			}
		}
	}

	if (cikti->uyanan_sayisi > 1) {
		qsort(cikti->uyananlar, cikti->uyanan_sayisi,
		      sizeof(echo_uyanan_zincir), uyanan_sirala_karsilastir);
	}

	return 0;
}

int echo_parca2_hatirla(const echo_parca2_motor *m,
			const echo_algi_paketi *paket,
			const echo_el_olayi *son_hareket_opsiyonel,
			size_t haric_zincir_indisi,
			int haric_zincir_kullan,
			echo_hatirlama_sonucu *cikti)
{
	return hatirla_ic(m, paket,
			  son_hareket_opsiyonel,
			  (son_hareket_opsiyonel != NULL) ? 1u : 0u,
			  0ULL, haric_zincir_indisi, haric_zincir_kullan,
			  (son_hareket_opsiyonel != NULL) ? 1 : 0,
			  cikti);
}

const echo_zincir_halkasi *echo_parca2_son_halka(const echo_parca2_motor *m)
{
	if (m == NULL || !m->son_halka_var) {
		return NULL;
	}
	if (m->son_zincir_indisi >= m->zincir_sayisi) {
		return NULL;
	}
	if (m->son_halka_indisi >= m->zincirler[m->son_zincir_indisi].halka_sayisi) {
		return NULL;
	}
	return &m->zincirler[m->son_zincir_indisi].halkalar[m->son_halka_indisi];
}
