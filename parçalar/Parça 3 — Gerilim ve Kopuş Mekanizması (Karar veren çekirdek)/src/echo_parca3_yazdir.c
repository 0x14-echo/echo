/*
 * echo_parca3_yazdir.c — Parça 3 arı Türkçe telemetri, dal ağacı ve karar
 * yazdırıcısı ile Parça 3 -> Sinaps -> El ham protokol biçimleyicisi.
 *
 * Kesin kurallar:
 *   - Z'li ISO zaman biçimi yasaktır; Makine zamanı + yerel Türkçe İnsan
 *     zamanı birlikte yazdırılır.
 *   - Kullanıcıya görünen tüm etiketler arı Türkçedir; İngilizce veya
 *     alt çizgili alan adı kullanılmaz.
 */
#include "echo_parca3.h"

#include <stdio.h>

const char *echo_parca3_karar_durumu_adi(echo_karar_durumu durum)
{
	switch (durum) {
	case ECHO_KARAR_HATIRLANAN_YOL:
		return "Hatırlanan yol";
	case ECHO_KARAR_KESIF:
		return "Keşif";
	case ECHO_KARAR_KOPUS:
		return "Kopuş";
	case ECHO_KARAR_ENKAZDAN_DENEME:
		return "Enkazdan deneme";
	case ECHO_KARAR_YENI_DAL:
		return "Yeni dal";
	case ECHO_KARAR_COKLU_DAL_KARISTIRMA:
		return "Çoklu dal karıştırma";
	default:
		return "Bilinmeyen karar durumu";
	}
}

const char *echo_parca3_hareket_turu_adi(echo_el_komut_turu tur)
{
	switch (tur) {
	case ECHO_EL_MOVE_ABS:
		return "Mutlak fare hareketi";
	case ECHO_EL_MOVE_REL:
		return "Bağıl fare hareketi";
	case ECHO_EL_BTN_DOWN:
		return "Fare tıklaması";
	case ECHO_EL_BTN_UP:
		return "Fare bırakması";
	case ECHO_EL_KEY_DOWN:
		return "Klavye tuşu";
	case ECHO_EL_KEY_UP:
		return "Klavye bırakması";
	default:
		return "Hareket yok";
	}
}

static const char *aday_kokeni_adi(echo_aday_kokeni koken)
{
	switch (koken) {
	case ECHO_ADAY_HATIRLANAN_YOL:
		return "Hatırlanan yol";
	case ECHO_ADAY_ENKAZDAN:
		return "Enkazdan deneme";
	case ECHO_ADAY_KOPUS_TURU:
		return "Kopuş sıçraması";
	case ECHO_ADAY_KESIF:
		return "Keşif";
	default:
		return "Aday";
	}
}

static const char *akis_adi(echo_akis_modu mod)
{
	return (mod == ECHO_AKIS_SERBEST)
		? "Serbest mod (her parça kendi başına akış olabilir)"
		: "Standart akış (Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> Sinaps -> El)";
}

static char buton_harfi(echo_el_buton b)
{
	switch (b) {
	case ECHO_EL_BTN_SAG:
		return 'R';
	case ECHO_EL_BTN_ORTA:
		return 'M';
	default:
		return 'L';
	}
}

/* Parça 3 -> Sinaps -> El ham donanım protokolü satırı */
int echo_parca3_el_komut_bicimle(const echo_el_olayi *olay,
				 char *tampon,
				 size_t boyut)
{
	if (olay == NULL || tampon == NULL || boyut == 0u) {
		return -1;
	}
	switch (olay->tur) {
	case ECHO_EL_MOVE_ABS:
		snprintf(tampon, boyut, "MOVE_ABS %d %d", olay->a, olay->b);
		return 0;
	case ECHO_EL_MOVE_REL:
		snprintf(tampon, boyut, "MOVE_REL %d %d", olay->a, olay->b);
		return 0;
	case ECHO_EL_BTN_DOWN:
		snprintf(tampon, boyut, "BTN_DOWN %c", buton_harfi(olay->buton));
		return 0;
	case ECHO_EL_BTN_UP:
		snprintf(tampon, boyut, "BTN_UP %c", buton_harfi(olay->buton));
		return 0;
	case ECHO_EL_KEY_DOWN:
		snprintf(tampon, boyut, "KEY_DOWN %d", olay->a);
		return 0;
	case ECHO_EL_KEY_UP:
		snprintf(tampon, boyut, "KEY_UP %d", olay->a);
		return 0;
	default:
		return -1;
	}
}

/* Basma komutu sonrası takılı tuş/düğme bırakmamak için eşleşen bırakma satırı */
int echo_parca3_el_birakma_komutu_bicimle(const echo_el_olayi *olay,
					  char *tampon,
					  size_t boyut)
{
	if (olay == NULL || tampon == NULL || boyut == 0u) {
		return -1;
	}
	if (olay->tur == ECHO_EL_BTN_DOWN) {
		snprintf(tampon, boyut, "BTN_UP %c", buton_harfi(olay->buton));
		return 0;
	}
	if (olay->tur == ECHO_EL_KEY_DOWN) {
		snprintf(tampon, boyut, "KEY_UP %d", olay->a);
		return 0;
	}
	return -1;
}

void echo_parca3_karar_yazdir(const echo_parca3_motor *m,
			      const echo_karar_kaydi *karar,
			      FILE *cikti)
{
	char har_metin[96];
	size_t i;

	if (karar == NULL || cikti == NULL) {
		return;
	}

	fprintf(cikti, "------------------------------------------------------------\n");
	fprintf(cikti, "Karar sırası: #%llu\n", (unsigned long long)karar->karar_no);
	fprintf(cikti, "Makine zamanı: %llu ns (tekdüze: %llu ns)\n",
		(unsigned long long)karar->zaman.makine_ns,
		(unsigned long long)karar->zaman.tekduze_ns);
	fprintf(cikti, "İnsan zamanı: %s\n", karar->zaman.insan_zamani);
	fprintf(cikti, "Aktif dal: Dal #%llu", (unsigned long long)karar->dal_no);
	if (m != NULL && karar->dal_indisi < m->dal_sayisi) {
		fprintf(cikti, " (%s)", m->dallar[karar->dal_indisi].ad);
	}
	fprintf(cikti, "\n");
	fprintf(cikti, "Karar durumu: %s\n", echo_parca3_karar_durumu_adi(karar->durum));

	if (karar->hareket_secildi) {
		echo_el_olay_metin(&karar->secilen_hareket, har_metin, sizeof(har_metin));
		fprintf(cikti, "Seçilen hareket: %s (çekiş payı: %%%.2f)\n",
			har_metin, karar->secilen_cekis_payi * 100.0);
	} else {
		fprintf(cikti, "Seçilen hareket: Dal işlemi (hareket üretilmedi)\n");
	}

	if (karar->kaynak_zincir_no > 0ULL) {
		fprintf(cikti, "Dayanak bellek: Zincir #%llu, Halka #%llu",
			(unsigned long long)karar->kaynak_zincir_no,
			(unsigned long long)karar->kaynak_halka_no);
		if (karar->sonuc_halka_no > 0ULL) {
			fprintf(cikti, " -> Sonuç halkası #%llu",
				(unsigned long long)karar->sonuc_halka_no);
		}
		fprintf(cikti, "\n");
	}

	if (karar->ilgili_dal_sayisi > 0u && karar->ilgili_dal_nolari != NULL) {
		fprintf(cikti, "Birleştirilen veya kaynak dallar (%zu adet): ",
			karar->ilgili_dal_sayisi);
		for (i = 0; i < karar->ilgili_dal_sayisi; i++) {
			fprintf(cikti, "%sDal #%llu",
				(i > 0u) ? ", " : "",
				(unsigned long long)karar->ilgili_dal_nolari[i]);
		}
		fprintf(cikti, "\n");
	}

	if (karar->anlik_ardisik_bos_adim > 0ULL || karar->goreli_gerilim > 0.0) {
		fprintf(cikti,
			"Durgunluk ritmi: ardışık boş adım=%llu | geçmiş ortalama=%.2f | göreli gerilim=%%%.1f\n",
			(unsigned long long)karar->anlik_ardisik_bos_adim,
			karar->gecmis_ortalama_bos_adim,
			karar->goreli_gerilim * 100.0);
	}

	if (karar->aciklama[0] != '\0') {
		fprintf(cikti, "Açıklama: %s\n", karar->aciklama);
	}

	if (karar->aday_sayisi > 0u && karar->adaylar != NULL) {
		fprintf(cikti, "Aday çekiş dağılımı (%zu aday; sıfıra kilitlenen yok):\n",
			karar->aday_sayisi);
		for (i = 0; i < karar->aday_sayisi; i++) {
			const echo_karar_adayi *a = &karar->adaylar[i];
			echo_el_olay_metin(&a->hareket, har_metin, sizeof(har_metin));
			fprintf(cikti,
				"  %zu. %s [%s] — çekiş payı: %%%.2f | zincir kanıtı: %zu | doygunluk: %zu | değişim: %.4f",
				i + 1u,
				har_metin,
				aday_kokeni_adi(a->koken),
				a->cekis_payi * 100.0,
				a->tekrar_sayisi,
				a->doygunluk_yuku,
				a->gozlenen_degisim_orani);
			if (a->kaynak_zincir_no > 0ULL) {
				fprintf(cikti, " | Zincir #%llu",
					(unsigned long long)a->kaynak_zincir_no);
			}
			fprintf(cikti, "\n");
		}
	}
}

void echo_parca3_dal_agaci_yazdir(const echo_parca3_motor *m, FILE *cikti)
{
	size_t i;
	size_t k;

	if (m == NULL || cikti == NULL) {
		return;
	}

	fprintf(cikti, "Dal ağacı (%zu canlı dal; silme ve budama yok):\n", m->dal_sayisi);
	for (i = 0; i < m->dal_sayisi; i++) {
		const echo_dal *d = &m->dallar[i];
		int etkin = (i == m->aktif_dal_indisi);
		fprintf(cikti,
			"  Dal #%llu [%s]%s — %zu zincir, %zu halka, %zu karar\n",
			(unsigned long long)d->dal_no,
			d->ad,
			etkin ? " [Aktif dal]" : "",
			d->bellek.zincir_sayisi,
			d->bellek.zaman_cizgisi_sayisi,
			d->karar_sayisi);
		fprintf(cikti,
			"    Oluşturma — Makine zamanı: %llu ns | İnsan zamanı: %s\n",
			(unsigned long long)d->olusturma_zamani.makine_ns,
			d->olusturma_zamani.insan_zamani);
		if (d->kaynak_dal_sayisi == 0u) {
			fprintf(cikti, "    Köken: Başlangıç kök dalı\n");
		} else {
			fprintf(cikti, "    Köken (%s, %zu kaynak dal): ",
				d->karistirma_dali ? "Çoklu dal karıştırma" : "Canlı dallanma",
				d->kaynak_dal_sayisi);
			for (k = 0; k < d->kaynak_dal_sayisi; k++) {
				size_t ki = d->kaynak_dal_indisleri[k];
				uint64_t kno = (ki < m->dal_sayisi) ? m->dallar[ki].dal_no : 0ULL;
				fprintf(cikti, "%sDal #%llu",
					(k > 0u) ? " + " : "",
					(unsigned long long)kno);
			}
			fprintf(cikti, "\n");
		}
	}
}

void echo_parca3_durum_yazdir(const echo_parca3_motor *m, FILE *cikti)
{
	const echo_dal *aktif;
	const echo_karar_kaydi *son;
	echo_zaman simdi;

	if (m == NULL || cikti == NULL) {
		return;
	}
	aktif = echo_parca3_aktif_dal_salt(m);
	son = echo_parca3_son_karar(m);
	simdi = (son != NULL) ? son->zaman : echo_zaman_simdi();

	fprintf(cikti, "============================================================\n");
	fprintf(cikti, "Makine zamanı: %llu ns (tekdüze: %llu ns)\n",
		(unsigned long long)simdi.makine_ns,
		(unsigned long long)simdi.tekduze_ns);
	fprintf(cikti, "İnsan zamanı: %s\n", simdi.insan_zamani);
	fprintf(cikti, "Akış düzeni: %s\n", akis_adi(m->akis_modu));
	if (aktif != NULL) {
		fprintf(cikti, "Aktif dal: Dal #%llu (%s)\n",
			(unsigned long long)aktif->dal_no, aktif->ad);
	}
	echo_parca3_dal_agaci_yazdir(m, cikti);
	if (son != NULL) {
		echo_parca3_karar_yazdir(m, son, cikti);
	} else {
		fprintf(cikti, "Karar durumu: Henüz karar verilmedi\n");
	}
}
