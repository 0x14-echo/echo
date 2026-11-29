/*
 * echo_protokol.c — Gerçek goz ([X, Y, R, G, B]) ve el (MOVE_ABS/MOVE_REL/
 * BTN_DOWN/BTN_UP/KEY_DOWN/KEY_UP) arayüz ayrıştırıcıları ile arı Türkçe
 * algı paketi yazdırıcısı.
 */
#include "echo_parca1.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static const char *bosluk_atla(const char *p)
{
	while (p != NULL && *p != '\0' && isspace((unsigned char)*p)) {
		p++;
	}
	return p;
}

static int tam_sayi_oku(const char **imlec, int32_t *cikti)
{
	const char *p = bosluk_atla(*imlec);
	char *bitis = NULL;
	long deger;

	if (p == NULL || *p == '\0') {
		return -1;
	}
	errno = 0;
	deger = strtol(p, &bitis, 10);
	if (errno == ERANGE || bitis == p || deger < INT32_MIN || deger > INT32_MAX) {
		return -1;
	}
	*cikti = (int32_t)deger;
	*imlec = bitis;
	return 0;
}

static int sonraki_sozcuk(const char **imlec, char *cikti, size_t boyut)
{
	const char *p = bosluk_atla(*imlec);
	size_t i = 0;

	if (p == NULL || *p == '\0') {
		return 0;
	}
	while (*p != '\0' && !isspace((unsigned char)*p)) {
		if (i + 1 >= boyut) {
			return -1;
		}
		cikti[i++] = *p++;
	}
	cikti[i] = '\0';
	*imlec = p;
	return 1;
}

static int tam_sayi_coz_sozcuk(const char *metin, int taban, int32_t *cikti)
{
	char *bitis = NULL;
	long deger;

	if (metin == NULL || *metin == '\0') {
		return -1;
	}
	errno = 0;
	deger = strtol(metin, &bitis, taban);
	if (errno == ERANGE || bitis == metin || *bitis != '\0' ||
	    deger < INT32_MIN || deger > INT32_MAX) {
		return -1;
	}
	*cikti = (int32_t)deger;
	return 0;
}

/*
 * goz gerçek çıktı biçimi: "[X, Y, R, G, B]"
 * Dönüş: 1 geçerli olay, 0 boş/yorum satırı, -1 geçersiz biçim.
 */
int echo_goz_satir_ayristir(const char *satir, echo_goz_olayi *cikti)
{
	const char *p;
	int32_t degerler[5];
	int i;

	if (satir == NULL || cikti == NULL) {
		return -1;
	}

	p = bosluk_atla(satir);
	if (*p == '\0' || *p == '#') {
		return 0;
	}
	if (*p != '[') {
		return -1;
	}
	p++;

	for (i = 0; i < 5; i++) {
		if (tam_sayi_oku(&p, &degerler[i]) != 0) {
			return -1;
		}
		p = bosluk_atla(p);
		if (i < 4) {
			if (*p != ',') {
				return -1;
			}
			p++;
		}
	}

	if (*p != ']') {
		return -1;
	}
	p = bosluk_atla(p + 1);
	if (*p != '\0' && *p != '#') {
		return -1;
	}

	if (degerler[2] < 0 || degerler[2] > 255 ||
	    degerler[3] < 0 || degerler[3] > 255 ||
	    degerler[4] < 0 || degerler[4] > 255) {
		return -1;
	}

	cikti->x = degerler[0];
	cikti->y = degerler[1];
	cikti->r = (uint8_t)degerler[2];
	cikti->g = (uint8_t)degerler[3];
	cikti->b = (uint8_t)degerler[4];
	return 1;
}

/*
 * el gerçek protokol satırları:
 *   MOVE_ABS <X> <Y>
 *   MOVE_REL <dX> <dY>
 *   BTN_DOWN <L|R|M>
 *   BTN_UP   <L|R|M>
 *   KEY_DOWN <tarama_kodu 1..248>
 *   KEY_UP   <tarama_kodu 1..248>
 */
int echo_el_satir_ayristir(const char *satir, echo_el_olayi *cikti)
{
	const char *imlec;
	char komut[32];
	char arg1[32];
	char arg2[32];
	char fazla[16];
	int r;

	if (satir == NULL || cikti == NULL) {
		return -1;
	}

	memset(cikti, 0, sizeof(*cikti));
	imlec = bosluk_atla(satir);
	if (*imlec == '\0' || *imlec == '#') {
		cikti->tur = ECHO_EL_BOS;
		return 0;
	}

	r = sonraki_sozcuk(&imlec, komut, sizeof(komut));
	if (r < 0) {
		return -1;
	}
	if (r == 0) {
		cikti->tur = ECHO_EL_BOS;
		return 0;
	}

	if (strcmp(komut, "MOVE_ABS") == 0 || strcmp(komut, "MOVE_REL") == 0) {
		int mutlak = (strcmp(komut, "MOVE_ABS") == 0);
		if (sonraki_sozcuk(&imlec, arg1, sizeof(arg1)) <= 0 ||
		    sonraki_sozcuk(&imlec, arg2, sizeof(arg2)) <= 0 ||
		    sonraki_sozcuk(&imlec, fazla, sizeof(fazla)) != 0) {
			return -1;
		}
		if (tam_sayi_coz_sozcuk(arg1, 10, &cikti->a) != 0 ||
		    tam_sayi_coz_sozcuk(arg2, 10, &cikti->b) != 0) {
			return -1;
		}
		cikti->tur = mutlak ? ECHO_EL_MOVE_ABS : ECHO_EL_MOVE_REL;
		echo_el_olay_metin(cikti, cikti->ham_metin, sizeof(cikti->ham_metin));
		return 1;
	}

	if (strcmp(komut, "BTN_DOWN") == 0 || strcmp(komut, "BTN_UP") == 0) {
		int bas = (strcmp(komut, "BTN_DOWN") == 0);
		if (sonraki_sozcuk(&imlec, arg1, sizeof(arg1)) <= 0 ||
		    sonraki_sozcuk(&imlec, fazla, sizeof(fazla)) != 0 ||
		    arg1[1] != '\0') {
			return -1;
		}
		if (arg1[0] == 'L') {
			cikti->buton = ECHO_EL_BTN_SOL;
		} else if (arg1[0] == 'R') {
			cikti->buton = ECHO_EL_BTN_SAG;
		} else if (arg1[0] == 'M') {
			cikti->buton = ECHO_EL_BTN_ORTA;
		} else {
			return -1;
		}
		cikti->tur = bas ? ECHO_EL_BTN_DOWN : ECHO_EL_BTN_UP;
		echo_el_olay_metin(cikti, cikti->ham_metin, sizeof(cikti->ham_metin));
		return 1;
	}

	if (strcmp(komut, "KEY_DOWN") == 0 || strcmp(komut, "KEY_UP") == 0) {
		int bas = (strcmp(komut, "KEY_DOWN") == 0);
		if (sonraki_sozcuk(&imlec, arg1, sizeof(arg1)) <= 0 ||
		    sonraki_sozcuk(&imlec, fazla, sizeof(fazla)) != 0) {
			return -1;
		}
		if (tam_sayi_coz_sozcuk(arg1, 0, &cikti->a) != 0 ||
		    cikti->a < 1 || cikti->a > 248) {
			return -1;
		}
		cikti->tur = bas ? ECHO_EL_KEY_DOWN : ECHO_EL_KEY_UP;
		echo_el_olay_metin(cikti, cikti->ham_metin, sizeof(cikti->ham_metin));
		return 1;
	}

	return -1;
}

static const char *buton_adi_turkce(echo_el_buton b)
{
	switch (b) {
	case ECHO_EL_BTN_SOL:
		return "Sol düğme";
	case ECHO_EL_BTN_SAG:
		return "Sağ düğme";
	case ECHO_EL_BTN_ORTA:
		return "Orta düğme";
	default:
		return "Bilinmeyen düğme";
	}
}

void echo_el_olay_metin(const echo_el_olayi *olay, char *tampon, size_t boyut)
{
	if (olay == NULL || tampon == NULL || boyut == 0) {
		return;
	}

	switch (olay->tur) {
	case ECHO_EL_MOVE_ABS:
		snprintf(tampon, boyut, "Mutlak hareket (%d, %d)", olay->a, olay->b);
		break;
	case ECHO_EL_MOVE_REL:
		snprintf(tampon, boyut, "Bağıl hareket (%+d, %+d)", olay->a, olay->b);
		break;
	case ECHO_EL_BTN_DOWN:
		snprintf(tampon, boyut, "Fare basma (%s)", buton_adi_turkce(olay->buton));
		break;
	case ECHO_EL_BTN_UP:
		snprintf(tampon, boyut, "Fare bırakma (%s)", buton_adi_turkce(olay->buton));
		break;
	case ECHO_EL_KEY_DOWN:
		snprintf(tampon, boyut, "Tuş basma (kod %d)", olay->a);
		break;
	case ECHO_EL_KEY_UP:
		snprintf(tampon, boyut, "Tuş bırakma (kod %d)", olay->a);
		break;
	default:
		snprintf(tampon, boyut, "Hareket yok");
		break;
	}
}

static void yapisal_icerik_yazdir(const echo_yapisal_icerik *ic, const char *girinti, FILE *cikti)
{
	fprintf(cikti,
		"%sÇözünürlük: %dx%d | Kenar enerjisi: %.2f | Kenar yoğunluğu: %.4f\n"
		"%sKontrast geçişleri: %llu | Ortalama kontrast: %.2f | En yüksek kontrast: %.1f\n"
		"%sOrtalama parlaklık: %.2f (sapma: %.2f) | Yerel şekil anahtar noktaları: %zu\n",
		girinti, ic->genislik, ic->yukseklik, ic->kenar_enerjisi, ic->kenar_yogunlugu,
		girinti, (unsigned long long)ic->kontrast_gecis_sayisi,
		ic->ortalama_kontrast, ic->azami_kontrast,
		girinti, ic->parlaklik_ort, ic->parlaklik_sapma, ic->anahtar_nokta_sayisi);
}

void echo_algi_paketi_yazdir(const echo_algi_paketi *paket, FILE *cikti)
{
	size_t i;

	if (paket == NULL || cikti == NULL) {
		return;
	}

	fprintf(cikti, "============================================================\n");
	fprintf(cikti, "Makine zamanı: %llu ns (tekdüze: %llu ns)\n",
		(unsigned long long)paket->zaman.makine_ns,
		(unsigned long long)paket->zaman.tekduze_ns);
	fprintf(cikti, "İnsan zamanı: %s\n", paket->zaman.insan_zamani);
	fprintf(cikti, "Akış düzeni: %s\n",
		paket->akis_modu == ECHO_AKIS_SERBEST
			? "Serbest mod (açık uçlu)"
			: "Standart akış (Göz -> Sinaps -> ML, El -> Sinaps -> ML)");
	fprintf(cikti, "Durum: %s (değişen piksel: %llu, genel şiddet: %.2f)\n",
		paket->durgun ? "Durgunluk korundu" : "Değişim algılandı",
		(unsigned long long)paket->toplam_degisen_piksel,
		paket->genel_degisim_siddeti);

	fprintf(cikti, "Genel sahne içeriği:\n");
	yapisal_icerik_yazdir(&paket->genel_sahne, "  ", cikti);

	fprintf(cikti, "Değişen parçalar (%zu adet):\n", paket->degisen_parca_sayisi);
	if (paket->degisen_parca_sayisi == 0) {
		fprintf(cikti, "  Değişen parça yok.\n");
	}
	for (i = 0; i < paket->degisen_parca_sayisi; i++) {
		const echo_degisen_parca *p = &paket->degisen_parcalar[i];
		fprintf(cikti, "  Parça %zu:\n", i + 1);
		fprintf(cikti, "    Ekrandaki yeri ve boyutu: x=%d, y=%d, genişlik=%d, yükseklik=%d\n",
			p->x, p->y, p->genislik, p->yukseklik);
		fprintf(cikti, "    Değişim şiddeti: %.2f (değişen piksel: %llu, en büyük kanal farkı: %u)\n",
			p->degisim_siddeti,
			(unsigned long long)p->degisen_piksel_sayisi,
			(unsigned)p->azami_kanal_farki);
		fprintf(cikti, "    Değişmeden önceki içerik:\n");
		yapisal_icerik_yazdir(&p->onceki_icerik, "      ", cikti);
		fprintf(cikti, "    Değiştikten sonraki içerik:\n");
		yapisal_icerik_yazdir(&p->sonraki_icerik, "      ", cikti);
		fprintf(cikti,
			"    İçerik farkı: yön benzerliği=%.4f, yeni beliren yapı=%zu, "
			"kaybolan yapı=%zu, sabit kalan yapı=%zu\n",
			p->icerik_farki.yon_benzerligi,
			p->icerik_farki.yeni_beliren_yapi,
			p->icerik_farki.kaybolan_yapi,
			p->icerik_farki.sabit_kalan_yapi);
	}

	fprintf(cikti, "Eylem öncesiyle karşılaştırma:\n");
	if (!paket->eylem_karsilastirma.mevcut) {
		fprintf(cikti, "  Henüz eylem sinyali gelmedi.\n");
	} else {
		const echo_eylem_karsilastirma *ek = &paket->eylem_karsilastirma;
		char eylem_yazisi[96];
		echo_el_olay_metin(&ek->eylem, eylem_yazisi, sizeof(eylem_yazisi));
		fprintf(cikti, "  Eylem: %s\n", eylem_yazisi);
		fprintf(cikti, "  Eylem zamanı — Makine zamanı: %llu ns | İnsan zamanı: %s\n",
			(unsigned long long)ek->eylem_zamani.makine_ns,
			ek->eylem_zamani.insan_zamani);
		fprintf(cikti, "  İlk referans sahne — Makine zamanı: %llu ns | İnsan zamanı: %s\n",
			(unsigned long long)ek->referans_zamani.makine_ns,
			ek->referans_zamani.insan_zamani);
		fprintf(cikti,
			"  İlk sahneye göre fark: değişen piksel=%llu, şiddet=%.2f, "
			"ayrışan bölge=%zu\n",
			(unsigned long long)ek->referansa_gore_degisen_px,
			ek->referansa_gore_siddet,
			ek->yeni_beliren_bolge_sayisi);
		fprintf(cikti,
			"  Yapısal durum: yeni beliren=%zu, kaybolan=%zu, sabit kalan=%zu, "
			"yön benzerliği=%.4f\n",
			ek->sahne_farki.yeni_beliren_yapi,
			ek->sahne_farki.kaybolan_yapi,
			ek->sahne_farki.sabit_kalan_yapi,
			ek->sahne_farki.yon_benzerligi);
	}

	if (paket->ortam_eklentisi_var) {
		fprintf(cikti, "Ortam katmanı (%s): %s\n",
			paket->ortam_eklentisi.katman_adi,
			paket->ortam_eklentisi.ozet);
	}
}
