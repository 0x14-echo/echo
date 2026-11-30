/*
 * echo_parca2_yazdir.c — Parça 2 arı Türkçe durum, halka ve hatırlama
 * rapor yazdırıcısı.
 *
 * Kesin kurallar:
 *   - Z'li ISO zaman biçimi kullanılmaz; Makine zamanı + yerel Türkçe
 *     İnsan zamanı birlikte gösterilir.
 *   - İngilizce veya alt çizgili çıktı alanı yoktur.
 *   - Ödül/ceza puanı, yargı etiketi veya anlık görüntü kimliği yoktur.
 */
#include "echo_parca2.h"

#include <stdio.h>

void echo_parca2_sure_bicimle(uint64_t sure_ns, char *tampon, size_t boyut)
{
	if (tampon == NULL || boyut == 0) {
		return;
	}
	if (sure_ns < 1000ULL) {
		snprintf(tampon, boyut, "%llu ns", (unsigned long long)sure_ns);
	} else if (sure_ns < 1000000ULL) {
		snprintf(tampon, boyut, "%.3f mikrosaniye (%llu ns)",
			 (double)sure_ns / 1000.0, (unsigned long long)sure_ns);
	} else if (sure_ns < 1000000000ULL) {
		snprintf(tampon, boyut, "%.3f ms (%llu ns)",
			 (double)sure_ns / 1000000.0, (unsigned long long)sure_ns);
	} else {
		snprintf(tampon, boyut, "%.3f sn (%llu ns)",
			 (double)sure_ns / 1000000000.0, (unsigned long long)sure_ns);
	}
}

static const char *akis_adi_turkce(echo_akis_modu mod)
{
	return (mod == ECHO_AKIS_SERBEST)
		? "Serbest mod (her parça kendi başına akış olabilir)"
		: "Standart akış (Göz -> Sinaps -> Parça 1 -> Parça 2, El -> Sinaps -> Parça 2)";
}

static const char *kanal_adi_turkce(echo_kanal_turu kanal)
{
	switch (kanal) {
	case ECHO_KANAL_GOZ:
		return "Göz -> Sinaps -> Parça 1 -> Parça 2";
	case ECHO_KANAL_EL:
		return "El -> Sinaps -> Parça 2";
	case ECHO_KANAL_TEPKI:
		return "Tepki çıkış yolu";
	default:
		return "Bilinmeyen kanal";
	}
}

static void halka_icerigi_yazdir(const echo_zincir_halkasi *halka,
				 const char *baslik,
				 FILE *cikti)
{
	char sure_metni[96];
	size_t i;

	if (halka == NULL || cikti == NULL) {
		return;
	}

	fprintf(cikti, "%s:\n", (baslik != NULL && baslik[0] != '\0') ? baslik : "Halka olayı");
	fprintf(cikti, "  Halka sırası: #%llu (Zincir #%zu, sıra %zu)\n",
		(unsigned long long)halka->halka_no,
		halka->zincir_indisi + 1,
		halka->zincir_ici_indis + 1);
	fprintf(cikti, "  Olay türü: %s\n",
		halka->tur == ECHO_HALKA_GOZLEM
			? "Görsel gözlem paketi"
			: "Ham el hareketi");
	fprintf(cikti, "  Kaynak akış: %s\n", kanal_adi_turkce(halka->kaynak_kanal));
	fprintf(cikti, "  Makine zamanı: %llu ns (tekdüze: %llu ns)\n",
		(unsigned long long)halka->zaman.makine_ns,
		(unsigned long long)halka->zaman.tekduze_ns);
	fprintf(cikti, "  İnsan zamanı: %s\n", halka->zaman.insan_zamani);

	if (halka->onceki_halka_var) {
		echo_parca2_sure_bicimle(halka->onceki_halkadan_gecen_ns,
					 sure_metni, sizeof(sure_metni));
		fprintf(cikti, "  Önceki halkadan geçen gerçek süre: %s\n", sure_metni);
	} else {
		fprintf(cikti, "  Önceki halkadan geçen gerçek süre: Zincirin ilk halkası\n");
	}

	if (halka->tur == ECHO_HALKA_HAREKET && halka->hareket_mevcut) {
		char metin[96];
		echo_el_olay_metin(&halka->hareket, metin, sizeof(metin));
		fprintf(cikti, "  Ham hareket: %s\n", metin);
	}

	if (halka->tur == ECHO_HALKA_GOZLEM && halka->gozlem_mevcut) {
		const echo_algi_paketi *p = &halka->gozlem;

		if (halka->ilgili_hareket_var) {
			echo_parca2_sure_bicimle(halka->son_hareketten_gecen_ns,
						 sure_metni, sizeof(sure_metni));
			fprintf(cikti,
				"  Hareketten bu gözleme geçen gerçek süre: %s (Hareket halkası #%llu)\n",
				sure_metni,
				(unsigned long long)halka->ilgili_hareket_halka_no);
		} else {
			fprintf(cikti, "  Hareketten bu gözleme geçen gerçek süre: Öncesinde hareket yok\n");
		}

		fprintf(cikti,
			"  Genel sahne içeriği: %dx%d | Kenar enerjisi: %.2f | "
			"Ortalama kontrast: %.2f | Ortalama parlaklık: %.2f | Anahtar nokta: %zu\n",
			p->genel_sahne.genislik, p->genel_sahne.yukseklik,
			p->genel_sahne.kenar_enerjisi,
			p->genel_sahne.ortalama_kontrast,
			p->genel_sahne.parlaklik_ort,
			p->genel_sahne.anahtar_nokta_sayisi);
		fprintf(cikti,
			"  Değişen parçalar: %zu adet (değişen piksel: %llu, genel şiddet: %.2f)\n",
			p->degisen_parca_sayisi,
			(unsigned long long)p->toplam_degisen_piksel,
			p->genel_degisim_siddeti);

		for (i = 0; i < p->degisen_parca_sayisi; i++) {
			const echo_degisen_parca *dp = &p->degisen_parcalar[i];
			fprintf(cikti,
				"    Parça %zu: konum=(%d, %d), boyut=%dx%d, şiddet=%.2f, "
				"yön benzerliği=%.4f, yeni beliren=%zu, kaybolan=%zu, sabit kalan=%zu\n",
				i + 1, dp->x, dp->y, dp->genislik, dp->yukseklik,
				dp->degisim_siddeti,
				dp->icerik_farki.yon_benzerligi,
				dp->icerik_farki.yeni_beliren_yapi,
				dp->icerik_farki.kaybolan_yapi,
				dp->icerik_farki.sabit_kalan_yapi);
		}

		if (p->eylem_karsilastirma.mevcut) {
			const echo_eylem_karsilastirma *ek = &p->eylem_karsilastirma;
			fprintf(cikti,
				"  Eylem öncesiyle karşılaştırma: değişen piksel=%llu, "
				"ayrışan bölge=%zu, yeni beliren=%zu, kaybolan=%zu, sabit kalan=%zu, "
				"yön benzerliği=%.4f\n",
				(unsigned long long)ek->referansa_gore_degisen_px,
				ek->yeni_beliren_bolge_sayisi,
				ek->sahne_farki.yeni_beliren_yapi,
				ek->sahne_farki.kaybolan_yapi,
				ek->sahne_farki.sabit_kalan_yapi,
				ek->sahne_farki.yon_benzerligi);
		}

		fprintf(cikti,
			"  Ham geçmiş içerik karşılaştırmaları (kesmesiz): %zu halka kıyaslandı\n",
			halka->eslesme_sayisi);
	}

	if (halka->zenginlestirme_sayisi > 0) {
		fprintf(cikti, "  Geriye dönük zenginleştirmeler (%zu adet):\n",
			halka->zenginlestirme_sayisi);
		for (i = 0; i < halka->zenginlestirme_sayisi; i++) {
			const echo_zenginlestirme_kaydi *zk = &halka->zenginlestirmeler[i];
			echo_parca2_sure_bicimle(zk->eylemden_gecen_ns,
						 sure_metni, sizeof(sure_metni));
			fprintf(cikti,
				"    Zenginleştirme %zu (Kaynak gözlem #%llu, eylemden sonra %s): "
				"yeni beliren=%zu, kaybolan=%zu, sabit kalan=%zu, "
				"yön benzerliği=%.4f, değişen piksel=%llu\n",
				i + 1,
				(unsigned long long)zk->kaynak_gozlem_halka_no,
				sure_metni,
				zk->ilk_sahneye_gore_fark.yeni_beliren_yapi,
				zk->ilk_sahneye_gore_fark.kaybolan_yapi,
				zk->ilk_sahneye_gore_fark.sabit_kalan_yapi,
				zk->ilk_sahneye_gore_fark.yon_benzerligi,
				(unsigned long long)zk->referansa_gore_degisen_px);
		}
	}
}

void echo_parca2_halka_yazdir(const echo_zincir_halkasi *halka, FILE *cikti)
{
	halka_icerigi_yazdir(halka, "Halka olayı", cikti);
}

void echo_parca2_uyananlar_yazdir(const echo_hatirlama_sonucu *sonuc, FILE *cikti)
{
	size_t i;

	if (sonuc == NULL || cikti == NULL) {
		return;
	}

	fprintf(cikti, "Şu an uyanan zincirler (%zu adet; incelenen geçmiş zincir: %zu, halka: %zu):\n",
		sonuc->uyanan_sayisi,
		sonuc->incelenen_gecmis_zincir,
		sonuc->incelenen_gecmis_halka);

	if (sonuc->uyanan_sayisi == 0) {
		fprintf(cikti, "  Örtüşen geçmiş zincir yok (hatırlamama korundu; hiçbir kayıt silinmedi).\n");
		return;
	}

	for (i = 0; i < sonuc->uyanan_sayisi; i++) {
		const echo_uyanan_zincir *u = &sonuc->uyananlar[i];
		fprintf(cikti,
			"  %zu. Zincir #%llu (En yakın halka #%llu | İnsan zamanı: %s | Makine zamanı: %llu ns)\n",
			i + 1,
			(unsigned long long)u->zincir_no,
			(unsigned long long)u->en_yakin_halka_no,
			u->en_yakin_halka_zamani.insan_zamani,
			(unsigned long long)u->en_yakin_halka_zamani.makine_ns);
		fprintf(cikti,
			"     Ham yakınlık derecesi: %.6f | Genel sahne yön benzerliği: %.4f | "
			"Yapısal ortaklık: %.4f (sabit=%zu, yeni=%zu, kaybolan=%zu)\n",
			u->ham_yakinlik_derecesi,
			u->genel_sahne_olcusu.ham_fark.yon_benzerligi,
			u->genel_sahne_olcusu.yapisal_ortaklik_orani,
			u->genel_sahne_olcusu.ham_fark.sabit_kalan_yapi,
			u->genel_sahne_olcusu.ham_fark.yeni_beliren_yapi,
			u->genel_sahne_olcusu.ham_fark.kaybolan_yapi);
		if (u->parca_ortusmesi_var) {
			fprintf(cikti,
				"     Değişen parça örtüşmesi: ham yakınlık=%.6f, yön benzerliği=%.4f, "
				"sabit yapı=%zu\n",
				u->en_yakin_parca_olcusu.ham_yakinlik_derecesi,
				u->en_yakin_parca_olcusu.ham_fark.yon_benzerligi,
				u->en_yakin_parca_olcusu.ham_fark.sabit_kalan_yapi);
		}
		if (u->hareket_ortusmesi_var) {
			char har_metin[96];
			echo_el_olay_metin(&u->ortusen_hareket, har_metin, sizeof(har_metin));
			fprintf(cikti, "     Hareket bağlamı örtüşmesi: %s (%zu adet)\n",
				har_metin, u->ortusen_hareket_sayisi);
		}
		fprintf(cikti, "     Zincir büyüklüğü: %llu halka, %zu geriye dönük zenginleştirme\n",
			(unsigned long long)u->zincir_toplam_halka,
			u->zincir_zenginlestirme_sayisi);
	}
}

void echo_parca2_durum_yazdir(const echo_parca2_motor *m, FILE *cikti)
{
	size_t i;
	const echo_zincir_halkasi *son;
	echo_zaman simdi;

	if (m == NULL || cikti == NULL) {
		return;
	}

	son = echo_parca2_son_halka(m);
	simdi = (son != NULL) ? son->zaman : echo_zaman_simdi();

	fprintf(cikti, "============================================================\n");
	fprintf(cikti, "Makine zamanı: %llu ns (tekdüze: %llu ns)\n",
		(unsigned long long)simdi.makine_ns,
		(unsigned long long)simdi.tekduze_ns);
	fprintf(cikti, "İnsan zamanı: %s\n", simdi.insan_zamani);
	fprintf(cikti, "Akış düzeni: %s\n", akis_adi_turkce(m->akis_modu));

	fprintf(cikti, "Canlı zincir ağı (%zu zincir, %zu toplam halka; silme/budama yok):\n",
		m->zincir_sayisi, m->zaman_cizgisi_sayisi);
	for (i = 0; i < m->zincir_sayisi; i++) {
		const echo_deneyim_zinciri *z = &m->zincirler[i];
		fprintf(cikti,
			"  Zincir #%llu [%s]: %zu halka (%zu gözlem, %zu hareket, %zu geriye dönük zenginleştirme)%s\n",
			(unsigned long long)z->zincir_no,
			z->baslangic_notu,
			z->halka_sayisi,
			z->gozlem_sayisi,
			z->hareket_sayisi,
			z->toplam_zenginlestirme,
			(m->aktif_zincir_var && i == m->aktif_zincir_indisi) ? " [Etkin]" : "");
		fprintf(cikti,
			"    Başlangıç — Makine zamanı: %llu ns | İnsan zamanı: %s\n",
			(unsigned long long)z->baslangic_zamani.makine_ns,
			z->baslangic_zamani.insan_zamani);
	}

	if (son != NULL) {
		halka_icerigi_yazdir(son, "Son halka olayı", cikti);
	} else {
		fprintf(cikti, "Son halka olayı:\n  Henüz halka kaydedilmedi.\n");
	}

	echo_parca2_uyananlar_yazdir(&m->son_hatirlama, cikti);
}
