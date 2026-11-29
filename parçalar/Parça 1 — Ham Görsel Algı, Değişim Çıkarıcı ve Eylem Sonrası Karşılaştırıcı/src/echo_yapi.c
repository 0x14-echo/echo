/*
 * echo_yapi.c — Gerçek çözünürlüklü yapısal içerik çıkarıcı ve
 * boyut eşitlemeden doğrudan içerik karşılaştırıcı.
 *
 * Kurallar:
 *   - Görüntü hiçbir aşamada küçültülmez veya sabit boyuta ezilmez.
 *   - Sabit eşik varsayımı yoktur (det(M) > 0 + 3x3 katı yerel azami +
 *     8-bit 3x3 göreli parlaklık imzası).
 *   - Farklı boyutlardaki iki görüntü boyut eşitlenmeden doğrudan yapısal
 *     içerikleri üzerinden karşılaştırılır.
 */
#include "echo_parca1.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint8_t yon_dilimi_hesapla(int32_t gx, int32_t gy)
{
	int32_t agx = gx < 0 ? -gx : gx;
	int32_t agy = gy < 0 ? -gy : gy;

	if (gx >= 0 && gy >= 0) {
		return (agx >= agy) ? 0u : 1u;
	}
	if (gx < 0 && gy >= 0) {
		return (agy >= agx) ? 2u : 3u;
	}
	if (gx < 0 && gy < 0) {
		return (agx >= agy) ? 4u : 5u;
	}
	return (agy >= agx) ? 6u : 7u;
}

static uint8_t census_hesapla(const uint8_t *luma, int32_t w, int32_t x, int32_t y)
{
	uint8_t merkez = luma[(size_t)y * (size_t)w + (size_t)x];
	uint8_t desen = 0;

	if (luma[(size_t)(y - 1) * (size_t)w + (size_t)(x - 1)] > merkez) desen |= 1u << 0;
	if (luma[(size_t)(y - 1) * (size_t)w + (size_t)x] > merkez)       desen |= 1u << 1;
	if (luma[(size_t)(y - 1) * (size_t)w + (size_t)(x + 1)] > merkez) desen |= 1u << 2;
	if (luma[(size_t)y * (size_t)w + (size_t)(x + 1)] > merkez)       desen |= 1u << 3;
	if (luma[(size_t)(y + 1) * (size_t)w + (size_t)(x + 1)] > merkez) desen |= 1u << 4;
	if (luma[(size_t)(y + 1) * (size_t)w + (size_t)x] > merkez)       desen |= 1u << 5;
	if (luma[(size_t)(y + 1) * (size_t)w + (size_t)(x - 1)] > merkez) desen |= 1u << 6;
	if (luma[(size_t)y * (size_t)w + (size_t)(x - 1)] > merkez)       desen |= 1u << 7;
	return desen;
}

int echo_yapisal_cikar(const echo_kare *kare, int32_t x0, int32_t y0,
		       int32_t genislik, int32_t yukseklik,
		       echo_yapisal_icerik *cikti)
{
	size_t n;
	uint8_t *luma = NULL;
	int16_t *gx_buf = NULL;
	int16_t *gy_buf = NULL;
	float *kose_buf = NULL;
	echo_anahtar_nokta *noktalar = NULL;
	size_t nokta_sayisi = 0;
	size_t nokta_kapasite = 0;
	int32_t x;
	int32_t y;
	double parlaklik_toplam = 0.0;
	double parlaklik_kare_toplam = 0.0;
	double kenar_toplam = 0.0;
	uint64_t sifirdan_buyuk_kenar = 0;
	double yon_enerji[8] = {0};
	uint64_t kontrast_gecis = 0;
	double kontrast_toplam = 0.0;
	uint64_t kontrast_ornek = 0;
	double azami_kontrast = 0.0;
	double toplam_yon_enerji = 0.0;
	int i;

	if (kare == NULL || kare->piksel == NULL || cikti == NULL) {
		return -1;
	}
	if (x0 < 0 || y0 < 0 || genislik <= 0 || yukseklik <= 0 ||
	    x0 + genislik > kare->genislik || y0 + yukseklik > kare->yukseklik) {
		return -1;
	}

	memset(cikti, 0, sizeof(*cikti));
	cikti->genislik = genislik;
	cikti->yukseklik = yukseklik;
	n = (size_t)genislik * (size_t)yukseklik;
	cikti->piksel_sayisi = (uint64_t)n;

	luma = (uint8_t *)malloc(n);
	if (luma == NULL) {
		return -1;
	}

	/* 1. Tam çözünürlükte parlaklık çıkarımı */
	for (y = 0; y < yukseklik; y++) {
		const uint8_t *satir = kare->piksel +
			((size_t)(y0 + y) * (size_t)kare->genislik + (size_t)x0) * 3u;
		uint8_t *hedef = luma + (size_t)y * (size_t)genislik;
		for (x = 0; x < genislik; x++) {
			uint32_t r = satir[(size_t)x * 3u + 0u];
			uint32_t g = satir[(size_t)x * 3u + 1u];
			uint32_t b = satir[(size_t)x * 3u + 2u];
			uint8_t lum = (uint8_t)((77u * r + 150u * g + 29u * b) >> 8);
			hedef[x] = lum;
			parlaklik_toplam += (double)lum;
			parlaklik_kare_toplam += (double)lum * (double)lum;
		}
	}

	cikti->parlaklik_ort = parlaklik_toplam / (double)n;
	{
		double varyans = (parlaklik_kare_toplam / (double)n) -
				 (cikti->parlaklik_ort * cikti->parlaklik_ort);
		cikti->parlaklik_sapma = (varyans > 0.0) ? sqrt(varyans) : 0.0;
	}

	/* Yatay ve dikey ham kontrast geçişleri (1xN veya Nx1 dahil) */
	for (y = 0; y < yukseklik; y++) {
		const uint8_t *satir = luma + (size_t)y * (size_t)genislik;
		for (x = 1; x < genislik; x++) {
			int32_t d = (int32_t)satir[x] - (int32_t)satir[x - 1];
			if (d != 0) {
				kontrast_gecis++;
			}
		}
	}
	for (y = 1; y < yukseklik; y++) {
		const uint8_t *satir = luma + (size_t)y * (size_t)genislik;
		const uint8_t *ust = luma + (size_t)(y - 1) * (size_t)genislik;
		for (x = 0; x < genislik; x++) {
			int32_t d = (int32_t)satir[x] - (int32_t)ust[x];
			if (d != 0) {
				kontrast_gecis++;
			}
		}
	}
	cikti->kontrast_gecis_sayisi = kontrast_gecis;

	/* 3x3 pencere kurulamayacak kadar küçük parçalar için kenar/köşe adımı temiz sonlanır */
	if (genislik < 3 || yukseklik < 3) {
		free(luma);
		return 0;
	}

	gx_buf = (int16_t *)calloc(n, sizeof(int16_t));
	gy_buf = (int16_t *)calloc(n, sizeof(int16_t));
	kose_buf = (float *)calloc(n, sizeof(float));
	if (gx_buf == NULL || gy_buf == NULL || kose_buf == NULL) {
		free(luma);
		free(gx_buf);
		free(gy_buf);
		free(kose_buf);
		return -1;
	}

	/* 2. Kenarlar, yön dağılımı ve 3x3 yerel kontrast (tam çözünürlük, eşiksiz) */
	for (y = 1; y < yukseklik - 1; y++) {
		size_t row = (size_t)y * (size_t)genislik;
		size_t up = (size_t)(y - 1) * (size_t)genislik;
		size_t dn = (size_t)(y + 1) * (size_t)genislik;

		for (x = 1; x < genislik - 1; x++) {
			int32_t p00 = luma[up + (size_t)(x - 1)];
			int32_t p01 = luma[up + (size_t)x];
			int32_t p02 = luma[up + (size_t)(x + 1)];
			int32_t p10 = luma[row + (size_t)(x - 1)];
			int32_t p11 = luma[row + (size_t)x];
			int32_t p12 = luma[row + (size_t)(x + 1)];
			int32_t p20 = luma[dn + (size_t)(x - 1)];
			int32_t p21 = luma[dn + (size_t)x];
			int32_t p22 = luma[dn + (size_t)(x + 1)];

			int32_t gx = -p00 + p02 - 2 * p10 + 2 * p12 - p20 + p22;
			int32_t gy = -p00 - 2 * p01 - p02 + p20 + 2 * p21 + p22;
			int32_t mag = (gx < 0 ? -gx : gx) + (gy < 0 ? -gy : gy);

			int32_t minv = p00;
			int32_t maxv = p00;
			int32_t komsular[8];
			int k;

			gx_buf[row + (size_t)x] = (int16_t)gx;
			gy_buf[row + (size_t)x] = (int16_t)gy;

			if (mag > 0) {
				uint8_t yon = yon_dilimi_hesapla(gx, gy);
				sifirdan_buyuk_kenar++;
				kenar_toplam += (double)mag;
				yon_enerji[yon] += (double)mag;
				toplam_yon_enerji += (double)mag;
			}

			komsular[0] = p01;
			komsular[1] = p02;
			komsular[2] = p10;
			komsular[3] = p11;
			komsular[4] = p12;
			komsular[5] = p20;
			komsular[6] = p21;
			komsular[7] = p22;
			for (k = 0; k < 8; k++) {
				if (komsular[k] < minv) minv = komsular[k];
				if (komsular[k] > maxv) maxv = komsular[k];
			}
			{
				double kontrast = (double)(maxv - minv);
				kontrast_toplam += kontrast;
				kontrast_ornek++;
				if (kontrast > azami_kontrast) {
					azami_kontrast = kontrast;
				}
			}
		}
	}

	if (kontrast_ornek > 0) {
		cikti->kenar_enerjisi = kenar_toplam / (double)kontrast_ornek;
		cikti->kenar_yogunlugu = (double)sifirdan_buyuk_kenar / (double)kontrast_ornek;
		cikti->ortalama_kontrast = kontrast_toplam / (double)kontrast_ornek;
		cikti->azami_kontrast = azami_kontrast;
	}
	if (toplam_yon_enerji > 0.0) {
		for (i = 0; i < 8; i++) {
			cikti->yon_dagilimi[i] = yon_enerji[i] / toplam_yon_enerji;
		}
	}

	/* 3. Yapı tensörü köşe tepkisi (det(M) = Ixx*Iyy - Ixy*Ixy) */
	if (genislik >= 5 && yukseklik >= 5) {
		for (y = 2; y < yukseklik - 2; y++) {
			for (x = 2; x < genislik - 2; x++) {
				double ixx = 0.0;
				double iyy = 0.0;
				double ixy = 0.0;
				int32_t dy;
				int32_t dx;

				for (dy = -1; dy <= 1; dy++) {
					size_t r = (size_t)(y + dy) * (size_t)genislik;
					for (dx = -1; dx <= 1; dx++) {
						double gx = (double)gx_buf[r + (size_t)(x + dx)];
						double gy = (double)gy_buf[r + (size_t)(x + dx)];
						ixx += gx * gx;
						iyy += gy * gy;
						ixy += gx * gy;
					}
				}
				{
					double det = ixx * iyy - ixy * ixy;
					if (det > 0.0) {
						kose_buf[(size_t)y * (size_t)genislik + (size_t)x] = (float)det;
					}
				}
			}
		}

		/* 4. Sabit eşiksiz 3x3 katı yerel azami anahtar noktaları (budamasız) */
		for (y = 3; y < yukseklik - 3; y++) {
			size_t row = (size_t)y * (size_t)genislik;
			size_t up = (size_t)(y - 1) * (size_t)genislik;
			size_t dn = (size_t)(y + 1) * (size_t)genislik;

			for (x = 3; x < genislik - 3; x++) {
				float c = kose_buf[row + (size_t)x];
				if (c <= 0.0f) {
					continue;
				}
				if (c > kose_buf[up + (size_t)(x - 1)] &&
				    c > kose_buf[up + (size_t)x] &&
				    c > kose_buf[up + (size_t)(x + 1)] &&
				    c > kose_buf[row + (size_t)(x - 1)] &&
				    c >= kose_buf[row + (size_t)(x + 1)] &&
				    c >= kose_buf[dn + (size_t)(x - 1)] &&
				    c >= kose_buf[dn + (size_t)x] &&
				    c >= kose_buf[dn + (size_t)(x + 1)]) {
					echo_anahtar_nokta *yeni_dizi;
					echo_anahtar_nokta *pt;
					int32_t minv = 255;
					int32_t maxv = 0;
					int32_t dy;
					int32_t dx;

					if (nokta_sayisi == nokta_kapasite) {
						size_t yeni_kap = (nokta_kapasite == 0)
							? 64u
							: nokta_kapasite * 2u;
						yeni_dizi = (echo_anahtar_nokta *)realloc(
							noktalar,
							yeni_kap * sizeof(echo_anahtar_nokta));
						if (yeni_dizi == NULL) {
							free(noktalar);
							free(luma);
							free(gx_buf);
							free(gy_buf);
							free(kose_buf);
							return -1;
						}
						noktalar = yeni_dizi;
						nokta_kapasite = yeni_kap;
					}

					for (dy = -1; dy <= 1; dy++) {
						size_t r = (size_t)(y + dy) * (size_t)genislik;
						for (dx = -1; dx <= 1; dx++) {
							int32_t v = luma[r + (size_t)(x + dx)];
							if (v < minv) minv = v;
							if (v > maxv) maxv = v;
						}
					}

					pt = &noktalar[nokta_sayisi++];
					pt->x = x;
					pt->y = y;
					pt->bagil_x = (float)x / (float)genislik;
					pt->bagil_y = (float)y / (float)yukseklik;
					pt->yon_kutusu = yon_dilimi_hesapla(
						gx_buf[row + (size_t)x],
						gy_buf[row + (size_t)x]);
					pt->census_deseni = census_hesapla(luma, genislik, x, y);
					pt->kose_tepkisi = c;
					pt->yerel_kontrast = (float)(maxv - minv);
				}
			}
		}
	}

	cikti->anahtar_noktalar = noktalar;
	cikti->anahtar_nokta_sayisi = nokta_sayisi;

	free(luma);
	free(gx_buf);
	free(gy_buf);
	free(kose_buf);
	return 0;
}

void echo_yapisal_yoket(echo_yapisal_icerik *icerik)
{
	if (icerik == NULL) {
		return;
	}
	free(icerik->anahtar_noktalar);
	memset(icerik, 0, sizeof(*icerik));
}

int echo_yapisal_kopyala(echo_yapisal_icerik *hedef, const echo_yapisal_icerik *kaynak)
{
	if (hedef == NULL || kaynak == NULL) {
		return -1;
	}
	*hedef = *kaynak;
	hedef->anahtar_noktalar = NULL;
	if (kaynak->anahtar_nokta_sayisi > 0 && kaynak->anahtar_noktalar != NULL) {
		size_t bayt = kaynak->anahtar_nokta_sayisi * sizeof(echo_anahtar_nokta);
		hedef->anahtar_noktalar = (echo_anahtar_nokta *)malloc(bayt);
		if (hedef->anahtar_noktalar == NULL) {
			hedef->anahtar_nokta_sayisi = 0;
			return -1;
		}
		memcpy(hedef->anahtar_noktalar, kaynak->anahtar_noktalar, bayt);
	}
	return 0;
}

/*
 * İki farklı boyutlu görüntüyü boyut eşitlenmeden doğrudan yapısal içerikleri
 * üzerinden karşılaştırır.
 *
 * Anahtar noktalar (yon_kutusu: 0..7, census_deseni: 0..255) ikili yapısal
 * imzasıyla 2048 kovada eşleştirilir — sabit uzaklık eşiği olmadan O(N + M)
 * tam yapısal korunum, yeni beliren ve kaybolan sayımı üretir.
 */
echo_icerik_karsilastirma echo_icerik_karsilastir(const echo_yapisal_icerik *onceki,
						  const echo_yapisal_icerik *sonraki)
{
	echo_icerik_karsilastirma sonuc;
	uint32_t onceki_kova[2048];
	uint32_t sonraki_kova[2048];
	size_t i;
	int d;
	double yon_kesisim = 0.0;
	double onceki_yon_toplam = 0.0;
	double sonraki_yon_toplam = 0.0;

	memset(&sonuc, 0, sizeof(sonuc));
	if (onceki == NULL || sonraki == NULL) {
		return sonuc;
	}

	for (d = 0; d < 8; d++) {
		double a = onceki->yon_dagilimi[d];
		double b = sonraki->yon_dagilimi[d];
		onceki_yon_toplam += a;
		sonraki_yon_toplam += b;
		yon_kesisim += (a < b) ? a : b;
	}
	if (onceki_yon_toplam == 0.0 && sonraki_yon_toplam == 0.0) {
		sonuc.yon_benzerligi = 1.0;
	} else {
		sonuc.yon_benzerligi = yon_kesisim;
	}

	sonuc.kenar_enerji_farki = fabs(sonraki->kenar_enerjisi - onceki->kenar_enerjisi);
	sonuc.kontrast_farki = fabs(sonraki->ortalama_kontrast - onceki->ortalama_kontrast);
	sonuc.parlaklik_farki = fabs(sonraki->parlaklik_ort - onceki->parlaklik_ort);

	memset(onceki_kova, 0, sizeof(onceki_kova));
	memset(sonraki_kova, 0, sizeof(sonraki_kova));

	for (i = 0; i < onceki->anahtar_nokta_sayisi; i++) {
		size_t idx = ((size_t)(onceki->anahtar_noktalar[i].yon_kutusu & 7u) << 8) |
			     (size_t)onceki->anahtar_noktalar[i].census_deseni;
		onceki_kova[idx]++;
	}
	for (i = 0; i < sonraki->anahtar_nokta_sayisi; i++) {
		size_t idx = ((size_t)(sonraki->anahtar_noktalar[i].yon_kutusu & 7u) << 8) |
			     (size_t)sonraki->anahtar_noktalar[i].census_deseni;
		sonraki_kova[idx]++;
	}

	for (i = 0; i < 2048u; i++) {
		uint32_t a = onceki_kova[i];
		uint32_t b = sonraki_kova[i];
		uint32_t ortak = (a < b) ? a : b;
		sonuc.sabit_kalan_yapi += (size_t)ortak;
		if (b > a) {
			sonuc.yeni_beliren_yapi += (size_t)(b - a);
		}
		if (a > b) {
			sonuc.kaybolan_yapi += (size_t)(a - b);
		}
	}

	return sonuc;
}
