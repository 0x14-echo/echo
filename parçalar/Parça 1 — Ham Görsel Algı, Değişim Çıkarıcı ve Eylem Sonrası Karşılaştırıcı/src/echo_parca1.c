/*
 * echo_parca1.c — echo Parça 1 çekirdek motoru:
 *   1. Ham piksel farkı (eşiksiz, durgunluk korumalı)
 *   2. Ayrı değişen bölgeleri 8-bağlı bileşenlerle ayırma
 *   3. Gerçek çözünürlüklü yapısal içerik çıkarımı (Genel sahne + Değişen parçalar)
 *   4. Eylem sonrası geriye dönük kılçıksız karşılaştırma
 *   5. Opsiyonel ortam katmanı yuvası
 *
 * Silme, budama ve unutma yasaktır: her algı paketi büyüyen tarihçeye eklenir.
 */
#include "echo_parca1.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

int echo_kare_olustur(echo_kare *k, int32_t genislik, int32_t yukseklik)
{
	size_t bayt;

	if (k == NULL || genislik <= 0 || yukseklik <= 0) {
		return -1;
	}
	memset(k, 0, sizeof(*k));
	bayt = (size_t)genislik * (size_t)yukseklik * 3u;
	k->piksel = (uint8_t *)calloc(bayt, 1u);
	if (k->piksel == NULL) {
		return -1;
	}
	k->genislik = genislik;
	k->yukseklik = yukseklik;
	return 0;
}

int echo_kare_kopyala(echo_kare *hedef, const echo_kare *kaynak)
{
	size_t bayt;

	if (hedef == NULL || kaynak == NULL || kaynak->piksel == NULL ||
	    kaynak->genislik <= 0 || kaynak->yukseklik <= 0) {
		return -1;
	}
	if (hedef->piksel == NULL ||
	    hedef->genislik != kaynak->genislik ||
	    hedef->yukseklik != kaynak->yukseklik) {
		echo_kare_yoket(hedef);
		if (echo_kare_olustur(hedef, kaynak->genislik, kaynak->yukseklik) != 0) {
			return -1;
		}
	}
	bayt = (size_t)kaynak->genislik * (size_t)kaynak->yukseklik * 3u;
	memcpy(hedef->piksel, kaynak->piksel, bayt);
	return 0;
}

void echo_kare_yoket(echo_kare *k)
{
	if (k == NULL) {
		return;
	}
	free(k->piksel);
	memset(k, 0, sizeof(*k));
}

void echo_algi_paketi_yoket(echo_algi_paketi *paket)
{
	size_t i;

	if (paket == NULL) {
		return;
	}
	echo_yapisal_yoket(&paket->genel_sahne);
	for (i = 0; i < paket->degisen_parca_sayisi; i++) {
		echo_yapisal_yoket(&paket->degisen_parcalar[i].onceki_icerik);
		echo_yapisal_yoket(&paket->degisen_parcalar[i].sonraki_icerik);
	}
	free(paket->degisen_parcalar);
	if (paket->ortam_eklentisi_var &&
	    paket->ortam_eklentisi.serbest_birak != NULL &&
	    paket->ortam_eklentisi.ham_veri != NULL) {
		paket->ortam_eklentisi.serbest_birak(paket->ortam_eklentisi.ham_veri);
	}
	memset(paket, 0, sizeof(*paket));
}

int echo_parca1_baslat(echo_parca1_motor *m, int32_t genislik, int32_t yukseklik,
		       echo_akis_modu akis_modu)
{
	size_t n;

	if (m == NULL || genislik <= 0 || yukseklik <= 0) {
		return -1;
	}
	memset(m, 0, sizeof(*m));
	m->genislik = genislik;
	m->yukseklik = yukseklik;
	m->akis_modu = akis_modu;

	if (echo_kare_olustur(&m->onceki_kare, genislik, yukseklik) != 0 ||
	    echo_kare_olustur(&m->aktif_kare, genislik, yukseklik) != 0 ||
	    echo_kare_olustur(&m->referans_kare, genislik, yukseklik) != 0) {
		echo_parca1_yoket(m);
		return -1;
	}

	n = (size_t)genislik * (size_t)yukseklik;
	m->fark_maskesi = (uint8_t *)malloc(n);
	m->ziyaret_maskesi = (uint8_t *)malloc(n);
	m->bfs_kuyruk = (int32_t *)malloc(n * sizeof(int32_t));
	if (m->fark_maskesi == NULL || m->ziyaret_maskesi == NULL || m->bfs_kuyruk == NULL) {
		echo_parca1_yoket(m);
		return -1;
	}

	return 0;
}

void echo_parca1_yoket(echo_parca1_motor *m)
{
	size_t i;

	if (m == NULL) {
		return;
	}
	echo_kare_yoket(&m->onceki_kare);
	echo_kare_yoket(&m->aktif_kare);
	echo_kare_yoket(&m->referans_kare);
	echo_yapisal_yoket(&m->son_yayinlanan_sahne);
	echo_yapisal_yoket(&m->referans_sahne);
	free(m->fark_maskesi);
	free(m->ziyaret_maskesi);
	free(m->bfs_kuyruk);

	for (i = 0; i < m->gecmis.sayi; i++) {
		echo_algi_paketi_yoket(&m->gecmis.kayitlar[i]);
	}
	free(m->gecmis.kayitlar);
	memset(m, 0, sizeof(*m));
}

void echo_parca1_ortam_yuvasi_tak(echo_parca1_motor *m, const echo_ortam_yuvasi *yuva)
{
	if (m == NULL) {
		return;
	}
	if (yuva == NULL || yuva->topla == NULL) {
		m->ortam_yuvasi_etkin = 0;
		memset(&m->ortam_yuvasi, 0, sizeof(m->ortam_yuvasi));
		return;
	}
	m->ortam_yuvasi = *yuva;
	m->ortam_yuvasi_etkin = 1;
}

void echo_parca1_tepki_kancasi_tak(echo_parca1_motor *m, echo_tepki_yayin_fn fn, void *baglam)
{
	if (m == NULL) {
		return;
	}
	m->tepki_kancasi = fn;
	m->tepki_baglami = baglam;
}

int echo_parca1_goz_piksel_isle(echo_parca1_motor *m, const echo_goz_olayi *olay)
{
	size_t idx;

	if (m == NULL || olay == NULL || m->aktif_kare.piksel == NULL) {
		return -1;
	}
	if (olay->x < 0 || olay->x >= m->genislik ||
	    olay->y < 0 || olay->y >= m->yukseklik) {
		return -1;
	}
	idx = ((size_t)olay->y * (size_t)m->genislik + (size_t)olay->x) * 3u;
	m->aktif_kare.piksel[idx + 0u] = olay->r;
	m->aktif_kare.piksel[idx + 1u] = olay->g;
	m->aktif_kare.piksel[idx + 2u] = olay->b;
	return 0;
}

int echo_parca1_el_olayi_isle(echo_parca1_motor *m, const echo_el_olayi *olay,
			      const echo_zaman *zaman_opsiyonel)
{
	if (m == NULL || olay == NULL || olay->tur == ECHO_EL_BOS) {
		return -1;
	}
	m->son_el_olayi = *olay;
	m->son_el_zamani = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	/*
	 * Eylemden önce Parça 1'in kendi gönderdiği son sahne kilitlenir.
	 * Sabit bekleme süresi varsayımı yoktur; bu andan sonra Göz'den gelen
	 * her yeni sahne doğrudan bu ilk referans sahneyle karşılaştırılır.
	 */
	if (m->ilk_sahne_alindi) {
		if (echo_kare_kopyala(&m->referans_kare, &m->onceki_kare) != 0) {
			return -1;
		}
		echo_yapisal_yoket(&m->referans_sahne);
		if (echo_yapisal_kopyala(&m->referans_sahne, &m->son_yayinlanan_sahne) != 0) {
			return -1;
		}
		m->referans_zamani = m->son_yayinlanan_zaman;
		m->eylem_bekleniyor = 1;
	}
	return 0;
}

int echo_parca1_referans_kilitle(echo_parca1_motor *m, const char *aciklama,
				 const echo_zaman *zaman_opsiyonel)
{
	if (m == NULL || !m->ilk_sahne_alindi) {
		return -1;
	}
	memset(&m->son_el_olayi, 0, sizeof(m->son_el_olayi));
	m->son_el_olayi.tur = ECHO_EL_BOS;
	snprintf(m->son_el_olayi.ham_metin, sizeof(m->son_el_olayi.ham_metin), "%s",
		 (aciklama != NULL && aciklama[0] != '\0') ? aciklama : "İlk sahne referansı");
	m->son_el_zamani = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	if (echo_kare_kopyala(&m->referans_kare, &m->onceki_kare) != 0) {
		return -1;
	}
	echo_yapisal_yoket(&m->referans_sahne);
	if (echo_yapisal_kopyala(&m->referans_sahne, &m->son_yayinlanan_sahne) != 0) {
		return -1;
	}
	m->referans_zamani = m->son_yayinlanan_zaman;
	m->eylem_bekleniyor = 1;
	return 0;
}

/*
 * İki tam çözünürlüklü kare arasında ham piksel farkı çıkarır (sabit eşik yok).
 * Dönüş: değişen toplam piksel sayısı.
 */
static uint64_t ham_piksel_farki_hesapla(const echo_kare *onceki,
					 const echo_kare *yeni,
					 uint8_t *fark_maskesi,
					 double *ortalama_siddet)
{
	size_t n = (size_t)onceki->genislik * (size_t)onceki->yukseklik;
	const uint8_t *a = onceki->piksel;
	const uint8_t *b = yeni->piksel;
	uint64_t degisen = 0;
	uint64_t siddet_toplam = 0;
	size_t i;

	for (i = 0; i < n; i++) {
		size_t p = i * 3u;
		int32_t dr = (int32_t)b[p + 0u] - (int32_t)a[p + 0u];
		int32_t dg = (int32_t)b[p + 1u] - (int32_t)a[p + 1u];
		int32_t db = (int32_t)b[p + 2u] - (int32_t)a[p + 2u];

		if (dr != 0 || dg != 0 || db != 0) {
			uint32_t adr = (uint32_t)(dr < 0 ? -dr : dr);
			uint32_t adg = (uint32_t)(dg < 0 ? -dg : dg);
			uint32_t adb = (uint32_t)(db < 0 ? -db : db);
			uint32_t ort = (adr + adg + adb) / 3u;
			fark_maskesi[i] = (uint8_t)(ort > 0u ? ort : 1u);
			degisen++;
			siddet_toplam += (uint64_t)(adr + adg + adb);
		} else {
			fark_maskesi[i] = 0u;
		}
	}

	if (ortalama_siddet != NULL) {
		*ortalama_siddet = (degisen > 0)
			? ((double)siddet_toplam / (3.0 * (double)degisen))
			: 0.0;
	}
	return degisen;
}

static int parca_ekle(echo_degisen_parca **parcalar, size_t *sayi, size_t *kapasite,
		      const echo_kare *onceki, const echo_kare *yeni,
		      int32_t min_x, int32_t min_y, int32_t max_x, int32_t max_y,
		      uint64_t px_sayisi, uint64_t siddet_toplam, uint8_t azami_fark,
		      int yapi_cikar)
{
	echo_degisen_parca *dp;

	if (!yapi_cikar) {
		(*sayi)++;
		return 0;
	}

	if (*sayi == *kapasite) {
		size_t yeni_kap = (*kapasite == 0) ? 16u : (*kapasite) * 2u;
		echo_degisen_parca *yeni_dizi = (echo_degisen_parca *)realloc(
			*parcalar, yeni_kap * sizeof(echo_degisen_parca));
		if (yeni_dizi == NULL) {
			return -1;
		}
		*parcalar = yeni_dizi;
		*kapasite = yeni_kap;
	}

	dp = &(*parcalar)[(*sayi)++];
	memset(dp, 0, sizeof(*dp));
	dp->x = min_x;
	dp->y = min_y;
	dp->genislik = max_x - min_x + 1;
	dp->yukseklik = max_y - min_y + 1;
	dp->degisen_piksel_sayisi = px_sayisi;
	dp->degisim_siddeti = (px_sayisi > 0)
		? ((double)siddet_toplam / (3.0 * (double)px_sayisi))
		: 0.0;
	dp->azami_kanal_farki = azami_fark;

	/* Gerçek çözünürlükte değişmeden önceki ve değiştikten sonraki içerik */
	(void)echo_yapisal_cikar(onceki, dp->x, dp->y,
				 dp->genislik, dp->yukseklik,
				 &dp->onceki_icerik);
	(void)echo_yapisal_cikar(yeni, dp->x, dp->y,
				 dp->genislik, dp->yukseklik,
				 &dp->sonraki_icerik);
	dp->icerik_farki = echo_icerik_karsilastir(&dp->onceki_icerik,
						   &dp->sonraki_icerik);
	return 0;
}

/*
 * 8-bağlı bileşen ayırıcı + bileşen içi odak ayrıştırması:
 *   1. Birbirine bitişik değişen pikselleri ayrı ayrı bölgeler olarak ayırır.
 *   2. Bir bölgenin içinde düz arka plan kayması (ör. satır vurgusu) birden
 *      fazla yüksek şiddetli odak değişimini (ör. imleçler/tıklamalar) tek
 *      kutuda yutuyorsa, sabit eşik koymadan bölgenin kendi dağılımından
 *      (ort + 2 * standart sapma) bu odak adacıklarını ayrı ayrı çıkarır.
 */
static size_t bagli_bolgeleri_ayir(echo_parca1_motor *m,
				   const echo_kare *onceki,
				   const echo_kare *yeni,
				   int yapi_cikar,
				   echo_degisen_parca **parcalar_cikti)
{
	int32_t w = m->genislik;
	int32_t h = m->yukseklik;
	size_t n = (size_t)w * (size_t)h;
	echo_degisen_parca *parcalar = NULL;
	size_t parca_sayisi = 0;
	size_t parca_kapasite = 0;
	int32_t y;
	int32_t x;
	static const int32_t komsu_dx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
	static const int32_t komsu_dy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};

	memset(m->ziyaret_maskesi, 0, n);

	for (y = 0; y < h; y++) {
		size_t satir = (size_t)y * (size_t)w;
		for (x = 0; x < w; x++) {
			size_t bas_idx = satir + (size_t)x;
			size_t q_bas = 0;
			size_t q_son = 0;
			int32_t min_x = x;
			int32_t max_x = x;
			int32_t min_y = y;
			int32_t max_y = y;
			uint64_t px_sayisi = 0;
			uint64_t siddet_toplam = 0;
			double mag_kare_toplam = 0.0;
			uint8_t azami_fark = 0;
			int alt_ayristi = 0;

			if (m->fark_maskesi[bas_idx] == 0u || m->ziyaret_maskesi[bas_idx] != 0u) {
				continue;
			}

			m->ziyaret_maskesi[bas_idx] = 1u;
			m->bfs_kuyruk[q_son++] = (int32_t)bas_idx;

			while (q_bas < q_son) {
				int32_t cur = m->bfs_kuyruk[q_bas++];
				int32_t cy = cur / w;
				int32_t cx = cur - cy * w;
				size_t p = (size_t)cur * 3u;
				int32_t dr = (int32_t)yeni->piksel[p + 0u] - (int32_t)onceki->piksel[p + 0u];
				int32_t dg = (int32_t)yeni->piksel[p + 1u] - (int32_t)onceki->piksel[p + 1u];
				int32_t db = (int32_t)yeni->piksel[p + 2u] - (int32_t)onceki->piksel[p + 2u];
				uint32_t adr = (uint32_t)(dr < 0 ? -dr : dr);
				uint32_t adg = (uint32_t)(dg < 0 ? -dg : dg);
				uint32_t adb = (uint32_t)(db < 0 ? -db : db);
				uint32_t mag = adr + adg + adb;
				uint8_t mx = (uint8_t)((adr > adg) ? (adr > adb ? adr : adb)
								   : (adg > adb ? adg : adb));
				int k;

				if (cx < min_x) min_x = cx;
				if (cx > max_x) max_x = cx;
				if (cy < min_y) min_y = cy;
				if (cy > max_y) max_y = cy;
				px_sayisi++;
				siddet_toplam += (uint64_t)mag;
				mag_kare_toplam += (double)mag * (double)mag;
				if (mx > azami_fark) {
					azami_fark = mx;
				}

				for (k = 0; k < 8; k++) {
					int32_t nx = cx + komsu_dx[k];
					int32_t ny = cy + komsu_dy[k];
					size_t nidx;
					if (nx < 0 || nx >= w || ny < 0 || ny >= h) {
						continue;
					}
					nidx = (size_t)ny * (size_t)w + (size_t)nx;
					if (m->fark_maskesi[nidx] != 0u && m->ziyaret_maskesi[nidx] == 0u) {
						m->ziyaret_maskesi[nidx] = 1u;
						m->bfs_kuyruk[q_son++] = (int32_t)nidx;
					}
				}
			}

			/*
			 * Bileşen içi istatistiksel odak ayrıştırması (sıfır sabit eşik):
			 * Düz bir arka plan kayması (ör. satır vurgusu) içinde belirgin
			 * biçimde ayrılan odak pikselleri (mag > ort + 2*sapma) varsa,
			 * her odak adacığı kendi gerçek sınırlarıyla ayrı parça olarak çıkarılır.
			 */
			if (px_sayisi > 1) {
				double ort_mag = (double)siddet_toplam / (double)px_sayisi;
				double var_mag = (mag_kare_toplam / (double)px_sayisi) - (ort_mag * ort_mag);
				if (var_mag > 0.0) {
					/*
					 * İLERDE BAKILACAK: Buradaki 2.0 çarpanı şimdilik mevcut
					 * gözlem koşulları için yeterlidir; ileride farklı sahne/dağılım
					 * şartları ortaya çıktığında yeniden değerlendirilip gerekirse
					 * dağılımdan tamamen uyarlamalı bir ayrıma geçirilecektir.
					 */
					double sinir = ort_mag + 2.0 * sqrt(var_mag);
					size_t odak_sayisi = 0;
					size_t qi;

					/* Odak piksellerini işaretle (ziyaret_maskesi: 2 = odak, 3 = odak ziyaretli) */
					for (qi = 0; qi < q_son; qi++) {
						int32_t cur = m->bfs_kuyruk[qi];
						size_t p = (size_t)cur * 3u;
						int32_t dr = (int32_t)yeni->piksel[p + 0u] - (int32_t)onceki->piksel[p + 0u];
						int32_t dg = (int32_t)yeni->piksel[p + 1u] - (int32_t)onceki->piksel[p + 1u];
						int32_t db = (int32_t)yeni->piksel[p + 2u] - (int32_t)onceki->piksel[p + 2u];
						double mag = (double)((dr < 0 ? -dr : dr) +
								      (dg < 0 ? -dg : dg) +
								      (db < 0 ? -db : db));
						if (mag > sinir) {
							m->ziyaret_maskesi[cur] = 2u;
							odak_sayisi++;
						}
					}

					if (odak_sayisi > 0 && odak_sayisi < px_sayisi) {
						int32_t *alt_kuyruk = (int32_t *)malloc(odak_sayisi * sizeof(int32_t));
						if (alt_kuyruk != NULL) {
							for (qi = 0; qi < q_son; qi++) {
								int32_t bas = m->bfs_kuyruk[qi];
								size_t ab = 0;
								size_t as = 0;
								int32_t ay0 = bas / w;
								int32_t ax0 = bas - ay0 * w;
								int32_t amin_x = ax0, amax_x = ax0;
								int32_t amin_y = ay0, amax_y = ay0;
								uint64_t apx = 0;
								uint64_t asid = 0;
								uint8_t amax_f = 0;

								if (m->ziyaret_maskesi[bas] != 2u) {
									continue;
								}
								m->ziyaret_maskesi[bas] = 3u;
								alt_kuyruk[as++] = bas;

								while (ab < as) {
									int32_t c = alt_kuyruk[ab++];
									int32_t cy = c / w;
									int32_t cx = c - cy * w;
									size_t p = (size_t)c * 3u;
									int32_t dr = (int32_t)yeni->piksel[p + 0u] - (int32_t)onceki->piksel[p + 0u];
									int32_t dg = (int32_t)yeni->piksel[p + 1u] - (int32_t)onceki->piksel[p + 1u];
									int32_t db = (int32_t)yeni->piksel[p + 2u] - (int32_t)onceki->piksel[p + 2u];
									uint32_t adr = (uint32_t)(dr < 0 ? -dr : dr);
									uint32_t adg = (uint32_t)(dg < 0 ? -dg : dg);
									uint32_t adb = (uint32_t)(db < 0 ? -db : db);
									uint8_t mx = (uint8_t)((adr > adg) ? (adr > adb ? adr : adb)
													   : (adg > adb ? adg : adb));
									int k;

									if (cx < amin_x) amin_x = cx;
									if (cx > amax_x) amax_x = cx;
									if (cy < amin_y) amin_y = cy;
									if (cy > amax_y) amax_y = cy;
									apx++;
									asid += (uint64_t)(adr + adg + adb);
									if (mx > amax_f) amax_f = mx;

									for (k = 0; k < 8; k++) {
										int32_t nx = cx + komsu_dx[k];
										int32_t ny = cy + komsu_dy[k];
										size_t nidx;
										if (nx < 0 || nx >= w || ny < 0 || ny >= h) {
											continue;
										}
										nidx = (size_t)ny * (size_t)w + (size_t)nx;
										if (m->ziyaret_maskesi[nidx] == 2u) {
											m->ziyaret_maskesi[nidx] = 3u;
											alt_kuyruk[as++] = (int32_t)nidx;
										}
									}
								}

								if (parca_ekle(&parcalar, &parca_sayisi, &parca_kapasite,
									       onceki, yeni,
									       amin_x, amin_y, amax_x, amax_y,
									       apx, asid, amax_f, yapi_cikar) == 0) {
									alt_ayristi = 1;
								}
							}
							free(alt_kuyruk);
						}
					}
				}
			}

			if (!alt_ayristi) {
				if (parca_ekle(&parcalar, &parca_sayisi, &parca_kapasite,
					       onceki, yeni,
					       min_x, min_y, max_x, max_y,
					       px_sayisi, siddet_toplam, azami_fark,
					       yapi_cikar) != 0) {
					size_t j;
					for (j = 0; j < parca_sayisi; j++) {
						echo_yapisal_yoket(&parcalar[j].onceki_icerik);
						echo_yapisal_yoket(&parcalar[j].sonraki_icerik);
					}
					free(parcalar);
					if (parcalar_cikti != NULL) {
						*parcalar_cikti = NULL;
					}
					return 0;
				}
			}
		}
	}

	if (parcalar_cikti != NULL) {
		*parcalar_cikti = parcalar;
	} else {
		free(parcalar);
	}
	return parca_sayisi;
}

static echo_algi_paketi *gecmise_yer_ac(echo_algi_gecmisi *g)
{
	if (g->sayi == g->kapasite) {
		size_t yeni_kap = (g->kapasite == 0) ? 16u : g->kapasite * 2u;
		echo_algi_paketi *yeni = (echo_algi_paketi *)realloc(
			g->kayitlar, yeni_kap * sizeof(echo_algi_paketi));
		if (yeni == NULL) {
			return NULL;
		}
		g->kayitlar = yeni;
		g->kapasite = yeni_kap;
	}
	memset(&g->kayitlar[g->sayi], 0, sizeof(echo_algi_paketi));
	return &g->kayitlar[g->sayi++];
}

const echo_algi_paketi *echo_parca1_kare_degerlendir(echo_parca1_motor *m,
						     const echo_kare *yeni_kare,
						     const echo_zaman *zaman_opsiyonel)
{
	echo_algi_paketi *paket;
	echo_zaman simdi;

	if (m == NULL || yeni_kare == NULL || yeni_kare->piksel == NULL ||
	    yeni_kare->genislik != m->genislik || yeni_kare->yukseklik != m->yukseklik) {
		return NULL;
	}

	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();
	paket = gecmise_yer_ac(&m->gecmis);
	if (paket == NULL) {
		return NULL;
	}

	paket->zaman = simdi;
	paket->akis_modu = m->akis_modu;

	/* 1. Ham piksel farkı ve 2. Ayrı değişen bölgeler */
	if (!m->ilk_sahne_alindi) {
		paket->durgun = 1;
		paket->toplam_degisen_piksel = 0;
		paket->genel_degisim_siddeti = 0.0;
		paket->degisen_parca_sayisi = 0;
		paket->degisen_parcalar = NULL;
	} else {
		double siddet = 0.0;
		uint64_t degisen = ham_piksel_farki_hesapla(&m->onceki_kare, yeni_kare,
							    m->fark_maskesi, &siddet);
		paket->toplam_degisen_piksel = degisen;
		paket->genel_degisim_siddeti = siddet;
		if (degisen == 0) {
			paket->durgun = 1;
			paket->degisen_parca_sayisi = 0;
			paket->degisen_parcalar = NULL;
		} else {
			paket->durgun = 0;
			paket->degisen_parca_sayisi = bagli_bolgeleri_ayir(
				m, &m->onceki_kare, yeni_kare, 1, &paket->degisen_parcalar);
		}
	}

	/* 3. Genel sahne içeriği (tam çözünürlükte, arka plan bütünlüğü korunarak) */
	if (m->ilk_sahne_alindi && paket->durgun) {
		(void)echo_yapisal_kopyala(&paket->genel_sahne, &m->son_yayinlanan_sahne);
	} else {
		(void)echo_yapisal_cikar(yeni_kare, 0, 0, m->genislik, m->yukseklik,
					 &paket->genel_sahne);
	}

	/* 4. Eylem sonrası geriye dönük kılçıksız karşılaştırma */
	if (m->eylem_bekleniyor) {
		double ref_siddet = 0.0;
		uint64_t ref_degisen = ham_piksel_farki_hesapla(&m->referans_kare, yeni_kare,
								m->fark_maskesi, &ref_siddet);
		paket->eylem_karsilastirma.mevcut = 1;
		paket->eylem_karsilastirma.eylem = m->son_el_olayi;
		paket->eylem_karsilastirma.eylem_zamani = m->son_el_zamani;
		paket->eylem_karsilastirma.referans_zamani = m->referans_zamani;
		paket->eylem_karsilastirma.referansa_gore_degisen_px = ref_degisen;
		paket->eylem_karsilastirma.referansa_gore_siddet = ref_siddet;
		paket->eylem_karsilastirma.yeni_beliren_bolge_sayisi = (ref_degisen > 0)
			? bagli_bolgeleri_ayir(m, &m->referans_kare, yeni_kare, 0, NULL)
			: 0;
		paket->eylem_karsilastirma.sahne_farki = echo_icerik_karsilastir(
			&m->referans_sahne, &paket->genel_sahne);
	}

	/* 5. Opsiyonel ortam katmanı yuvası */
	if (m->ortam_yuvasi_etkin && m->ortam_yuvasi.topla != NULL) {
		echo_ortam_eklenti ek;
		memset(&ek, 0, sizeof(ek));
		if (m->ortam_yuvasi.topla(m->ortam_yuvasi.baglam, &simdi, &ek) == 0) {
			if (ek.katman_adi[0] == '\0' && m->ortam_yuvasi.katman_adi != NULL) {
				snprintf(ek.katman_adi, sizeof(ek.katman_adi), "%s",
					 m->ortam_yuvasi.katman_adi);
			}
			paket->ortam_eklentisi = ek;
			paket->ortam_eklentisi_var = 1;
		}
	}

	/* Bir sonraki karşılaştırma için bu kareyi ve yayınlanan sahneyi güncelle */
	if (!m->ilk_sahne_alindi || !paket->durgun) {
		(void)echo_kare_kopyala(&m->onceki_kare, yeni_kare);
		echo_yapisal_yoket(&m->son_yayinlanan_sahne);
		(void)echo_yapisal_kopyala(&m->son_yayinlanan_sahne, &paket->genel_sahne);
	}
	m->son_yayinlanan_zaman = simdi;
	m->ilk_sahne_alindi = 1;

	return paket;
}

const echo_algi_paketi *echo_parca1_aktif_kareyi_degerlendir(echo_parca1_motor *m,
							     const echo_zaman *zaman_opsiyonel)
{
	if (m == NULL) {
		return NULL;
	}
	return echo_parca1_kare_degerlendir(m, &m->aktif_kare, zaman_opsiyonel);
}
