/*
 * echo_parca4.c — echo birleşik çekirdek yöneticisi (saf native C):
 *   - Parça 1 -> Parça 2 -> Parça 3 canlı akışını sıfır kopyayla birleştirir.
 *   - Tüm 6 aşamanın (`Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> El`)
 *     canlı durumunu, Parça 1 değişim kutularını ve Parça 2'nin uyanan eski
 *     anı karelerini (`öncesi -> hareket -> sonrası`) insanın tek bakışta
 *     anlayacağı biçimde tutar.
 *   - Bölüm (chapter) spam'i yapmaz: yalnızca gerçek durum/olay geçişinde açar.
 *   - Yapay kimlik olmadan ön ekten canlı fork (`Buradan dallan`) ve sınırsız
 *     N-yönlü dal karıştırma (`Seçili dalları karıştır`) yürütür.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca4.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* ----------------------------------------------------- genel yardımcılar */

static int dizin_olustur(const char *yol)
{
	char tmp[512];
	char *p;
	size_t len;

	if (yol == NULL || yol[0] == '\0') return -1;
	len = strlen(yol);
	if (len >= sizeof(tmp)) return -1;
	memcpy(tmp, yol, len + 1u);
	if (len > 1u && tmp[len - 1u] == '/') tmp[len - 1u] = '\0';
	for (p = tmp + 1; *p != '\0'; p++) {
		if (*p == '/') {
			*p = '\0';
			if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
			*p = '/';
		}
	}
	if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
	return 0;
}

const char *echo_parca4_bolum_turu_adi(echo_bolum_turu tur)
{
	switch (tur) {
	case ECHO_BOLUM_BASLANGIC:            return "Dal başlangıcı";
	case ECHO_BOLUM_YENI_ZINCIR:          return "Yeni zincir";
	case ECHO_BOLUM_HATIRLANAN_YOL:       return "Hatırlanan yol";
	case ECHO_BOLUM_KESIF:                return "Keşif";
	case ECHO_BOLUM_KOPUS:                return "Kopuş";
	case ECHO_BOLUM_ENKAZDAN_DENEME:      return "Enkazdan deneme";
	case ECHO_BOLUM_YENI_DAL:             return "Yeni dal";
	case ECHO_BOLUM_COKLU_DAL_KARISTIRMA: return "Çoklu dal karıştırma";
	default:                              return "Bölüm";
	}
}

static echo_bolum_turu karar_durumundan_bolum_turu(echo_karar_durumu d)
{
	switch (d) {
	case ECHO_KARAR_HATIRLANAN_YOL:       return ECHO_BOLUM_HATIRLANAN_YOL;
	case ECHO_KARAR_KESIF:                return ECHO_BOLUM_KESIF;
	case ECHO_KARAR_KOPUS:                return ECHO_BOLUM_KOPUS;
	case ECHO_KARAR_ENKAZDAN_DENEME:      return ECHO_BOLUM_ENKAZDAN_DENEME;
	case ECHO_KARAR_YENI_DAL:             return ECHO_BOLUM_YENI_DAL;
	case ECHO_KARAR_COKLU_DAL_KARISTIRMA: return ECHO_BOLUM_COKLU_DAL_KARISTIRMA;
	default:                              return ECHO_BOLUM_KESIF;
	}
}

static int64_t dal_gecen_ms(const echo_dal_kaydi *dk, const echo_zaman *simdi)
{
	int64_t ms = dk->birikimli_sure_ms;

	if (dk->aktif_kayit_acik && simdi != NULL &&
	    simdi->tekduze_ns >= dk->baslangic_tekduze_ns) {
		ms += (int64_t)((simdi->tekduze_ns - dk->baslangic_tekduze_ns) / 1000000ULL);
	}
	return (ms < 0) ? 0 : ms;
}

int64_t echo_parca4_dal_suresi_ms(const echo_dal_kaydi *dk, const echo_zaman *simdi)
{
	int64_t sure = 0;

	if (dk == NULL) return 0;
	if (dk->video.paket_sayisi > 0u) {
		sure = dk->video.paketler[dk->video.paket_sayisi - 1u].pts_ms;
	}
	if (dk->bolum_sayisi > 0u &&
	    dk->bolumler[dk->bolum_sayisi - 1u].zaman_ms > sure) {
		sure = dk->bolumler[dk->bolum_sayisi - 1u].zaman_ms;
	}
	if (dk->aktif_kayit_acik && simdi != NULL) {
		int64_t canli = dal_gecen_ms(dk, simdi);
		if (canli > sure) sure = canli;
	}
	return sure;
}

/* ------------------------------------------- Parça 2 görsel anı küçük kareleri */

static void ani_karesi_kaydet(echo_parca4_motor *m,
			      const echo_kare *kare,
			      uint64_t makine_ns)
{
	uint8_t *argb;
	int32_t y;
	int32_t x;

	if (m == NULL || kare == NULL || kare->piksel == NULL ||
	    kare->genislik <= 0 || kare->yukseklik <= 0) {
		return;
	}
	if (m->ani_kare_sayisi == m->ani_kare_kapasitesi) {
		size_t yk = (m->ani_kare_kapasitesi == 0u) ? 64u : m->ani_kare_kapasitesi * 2u;
		echo_ani_karesi *yeni = (echo_ani_karesi *)realloc(
			m->ani_kareleri, yk * sizeof(echo_ani_karesi));
		if (yeni == NULL) return;
		m->ani_kareleri = yeni;
		m->ani_kare_kapasitesi = yk;
	}
	argb = (uint8_t *)malloc((size_t)ECHO_P4_ANI_W * (size_t)ECHO_P4_ANI_H * 4u);
	if (argb == NULL) return;

	for (y = 0; y < ECHO_P4_ANI_H; y++) {
		int32_t sy = (int32_t)(((int64_t)y * kare->yukseklik) / ECHO_P4_ANI_H);
		const uint8_t *srow = kare->piksel + (size_t)sy * (size_t)kare->genislik * 3u;
		uint8_t *drow = argb + (size_t)y * (size_t)ECHO_P4_ANI_W * 4u;
		for (x = 0; x < ECHO_P4_ANI_W; x++) {
			int32_t sx = (int32_t)(((int64_t)x * kare->genislik) / ECHO_P4_ANI_W);
			const uint8_t *sp = srow + (size_t)sx * 3u;
			uint8_t *dp = drow + (size_t)x * 4u;
			dp[0] = sp[2];
			dp[1] = sp[1];
			dp[2] = sp[0];
			dp[3] = 255u;
		}
	}

	m->ani_kareleri[m->ani_kare_sayisi].makine_ns = makine_ns;
	m->ani_kareleri[m->ani_kare_sayisi].argb = argb;
	m->ani_kare_sayisi++;
}

static const uint8_t *ani_karesi_bul(const echo_parca4_motor *m, uint64_t makine_ns)
{
	size_t i;
	size_t en_yakin = 0u;
	uint64_t en_kucuk_fark = UINT64_MAX;

	if (m == NULL || m->ani_kare_sayisi == 0u) return NULL;
	for (i = 0; i < m->ani_kare_sayisi; i++) {
		uint64_t ts = m->ani_kareleri[i].makine_ns;
		uint64_t fark = (ts >= makine_ns) ? (ts - makine_ns) : (makine_ns - ts);
		if (fark == 0ULL) return m->ani_kareleri[i].argb;
		if (fark < en_kucuk_fark) {
			en_kucuk_fark = fark;
			en_yakin = i;
		}
	}
	return m->ani_kareleri[en_yakin].argb;
}

static void uyanan_ani_goruntusunu_guncelle(echo_parca4_motor *m, const echo_zaman *simdi)
{
	const echo_dal *aktif = echo_parca3_aktif_dal_salt(&m->p3);
	const echo_hatirlama_sonucu *hr;
	const echo_uyanan_zincir *uz;
	const echo_deneyim_zinciri *z;
	const echo_zincir_halkasi *h;
	const uint8_t *resim;
	size_t hi;

	memset(&m->p2_uyanan_ani, 0, sizeof(m->p2_uyanan_ani));
	if (aktif == NULL) return;
	hr = &aktif->bellek.son_hatirlama;
	if (hr->uyanan_sayisi == 0u || hr->uyananlar == NULL) return;

	uz = &hr->uyananlar[0];
	if (uz->zincir_indisi >= aktif->bellek.zincir_sayisi) return;
	z = &aktif->bellek.zincirler[uz->zincir_indisi];
	if (uz->en_yakin_halka_indisi >= z->halka_sayisi) return;
	h = &z->halkalar[uz->en_yakin_halka_indisi];

	m->p2_uyanan_ani.mevcut = 1;
	m->p2_uyanan_ani.zincir_no = uz->zincir_no;
	m->p2_uyanan_ani.halka_no = uz->en_yakin_halka_no;
	m->p2_uyanan_ani.onceki_makine_ns = h->zaman.makine_ns;
	if (simdi != NULL && simdi->makine_ns >= h->zaman.makine_ns) {
		m->p2_uyanan_ani.kac_sn_once =
			(double)(simdi->makine_ns - h->zaman.makine_ns) / 1e9;
	}
	snprintf(m->p2_uyanan_ani.onceki_insan_zamani,
		 sizeof(m->p2_uyanan_ani.onceki_insan_zamani), "%s", h->zaman.insan_zamani);

	resim = ani_karesi_bul(m, h->zaman.makine_ns);
	if (resim != NULL) {
		memcpy(m->p2_uyanan_ani.ani_argb, resim, sizeof(m->p2_uyanan_ani.ani_argb));
		m->p2_uyanan_ani.ani_karesi_var = 1;
	}

	/* Bu anının hemen ardından yapılan hareketi ve sonrasında ne olduğunu bul */
	for (hi = uz->en_yakin_halka_indisi + 1u; hi < z->halka_sayisi; hi++) {
		const echo_zincir_halkasi *sh = &z->halkalar[hi];
		if (!m->p2_uyanan_ani.yapilan_hareket_var &&
		    sh->tur == ECHO_HALKA_HAREKET && sh->hareket_mevcut) {
			echo_el_olay_metin(&sh->hareket,
					   m->p2_uyanan_ani.yapilan_hareket,
					   sizeof(m->p2_uyanan_ani.yapilan_hareket));
			m->p2_uyanan_ani.yapilan_hareket_var = 1;
		} else if (sh->tur == ECHO_HALKA_GOZLEM && sh->gozlem_mevcut) {
			const uint8_t *sonra_resim = ani_karesi_bul(m, sh->zaman.makine_ns);
			if (sonra_resim != NULL) {
				memcpy(m->p2_uyanan_ani.sonrasi_argb, sonra_resim,
				       sizeof(m->p2_uyanan_ani.sonrasi_argb));
				m->p2_uyanan_ani.sonrasi_karesi_var = 1;
			}
			break;
		}
	}
}

static void neden_metni_kur(const echo_parca4_motor *m,
			    const echo_karar_kaydi *k,
			    char *cikti,
			    size_t boyut)
{
	if (cikti == NULL || boyut == 0u) return;
	if (k == NULL) {
		snprintf(cikti, boyut, "İlk canlı ekran karesi bekleniyor.");
		return;
	}
	switch (k->durum) {
	case ECHO_KARAR_HATIRLANAN_YOL:
		if (m->p2_uyanan_ani.mevcut) {
			snprintf(cikti, boyut,
				 "%.1f sn önceki anı uyandı (Zincir #%llu); o sahnede ekranı değiştiren yol seçildi.",
				 m->p2_uyanan_ani.kac_sn_once,
				 (unsigned long long)k->kaynak_zincir_no);
		} else {
			snprintf(cikti, boyut,
				 "Geçmiş Zincir #%llu anısı uyandı; daha önce değişim üreten hareket seçildi.",
				 (unsigned long long)k->kaynak_zincir_no);
		}
		break;
	case ECHO_KARAR_KOPUS:
		snprintf(cikti, boyut,
			 "Üst üste %llu harekette ekran değişmedi; saplanmayı kesip farklı yöne koptu.",
			 (unsigned long long)(k->anlik_ardisik_bos_adim > 0ULL ? k->anlik_ardisik_bos_adim : 1ULL));
		break;
	case ECHO_KARAR_ENKAZDAN_DENEME:
		snprintf(cikti, boyut,
			 "Bu sahnede tepki alınamadı; başka bir geçmiş zincirde (Zincir #%llu) işe yarayan hareket deneniyor.",
			 (unsigned long long)k->kaynak_zincir_no);
		break;
	case ECHO_KARAR_YENI_DAL:
		snprintf(cikti, boyut,
			 "Önceki dal korunarak bu noktadan yeni canlı dal başlatıldı.");
		break;
	case ECHO_KARAR_COKLU_DAL_KARISTIRMA:
		snprintf(cikti, boyut,
			 "Seçili dalların tüm anıları tek dalda birleştirildi; hiçbir eski dal silinmedi.");
		break;
	default:
		if (m->p2_uyanan_ani.mevcut) {
			snprintf(cikti, boyut,
				 "%.1f sn önceki anı uyandı; determinist kilitlenmeyi kırmak için olasılıksal keşif seçildi.",
				 m->p2_uyanan_ani.kac_sn_once);
		} else if (m->p1_son_bolge_sayisi > 0u) {
			snprintf(cikti, boyut,
				 "Ekranda %zu bölge değişti; eşleşen eski anı yok, olasılıksal keşif deneniyor.",
				 m->p1_son_bolge_sayisi);
		} else {
			snprintf(cikti, boyut,
				 "Yeni sahne bağlamı — olasılıksal keşif hareketi deneniyor.");
		}
		break;
	}
}

/* ------------------------------------------- dal kaydı yardımcıları */

static void dal_kaydi_yoket(echo_dal_kaydi *dk)
{
	if (dk == NULL) return;
	echo_dal_video_yoket(&dk->video);
	free(dk->bolumler);
	memset(dk, 0, sizeof(*dk));
}

static int dal_kaydi_yuvasi_ac(echo_parca4_motor *m,
			       size_t dal_indisi,
			       const echo_zaman *simdi,
			       int sistem_acti)
{
	echo_dal_kaydi *dk;
	uint64_t dal_no;

	if (dal_indisi >= m->p3.dal_sayisi) return -1;
	dal_no = m->p3.dallar[dal_indisi].dal_no;

	while (m->dal_kayit_sayisi <= dal_indisi) {
		if (m->dal_kayit_sayisi == m->dal_kayit_kapasitesi) {
			size_t yeni_kap = (m->dal_kayit_kapasitesi == 0u)
				? 8u : m->dal_kayit_kapasitesi * 2u;
			echo_dal_kaydi *yeni = (echo_dal_kaydi *)realloc(
				m->dal_kayitlari, yeni_kap * sizeof(echo_dal_kaydi));
			if (yeni == NULL) return -1;
			m->dal_kayitlari = yeni;
			m->dal_kayit_kapasitesi = yeni_kap;
		}
		memset(&m->dal_kayitlari[m->dal_kayit_sayisi], 0, sizeof(echo_dal_kaydi));
		m->dal_kayit_sayisi++;
	}

	dk = &m->dal_kayitlari[dal_indisi];
	dk->dal_no = dal_no;
	dk->baslangic_tekduze_ns = (simdi != NULL) ? simdi->tekduze_ns : echo_zaman_simdi().tekduze_ns;
	dk->birikimli_sure_ms = 0;
	dk->aktif_kayit_acik = 1;
	dk->sistem_acti = sistem_acti;
	dk->son_zincir_bolum_sayisi = (uint64_t)m->p3.dallar[dal_indisi].bellek.zincir_sayisi;

	if (m->video_kaydi_etkin) {
		if (echo_dal_video_baslat(&dk->video,
					  m->ekran_genislik,
					  m->ekran_yukseklik,
					  m->kayit_dizini,
					  dal_no) != 0) {
			return -1;
		}
	}
	return 0;
}

static void aktif_dal_kaydini_duraklat(echo_parca4_motor *m, const echo_zaman *simdi)
{
	size_t idx = m->p3.aktif_dal_indisi;
	echo_dal_kaydi *dk;

	if (idx >= m->dal_kayit_sayisi) return;
	dk = &m->dal_kayitlari[idx];
	if (dk->aktif_kayit_acik) {
		dk->birikimli_sure_ms = dal_gecen_ms(dk, simdi);
		dk->aktif_kayit_acik = 0;
		if (m->video_kaydi_etkin && dk->video.hazir && dk->video.paket_sayisi > 0u) {
			(void)echo_dal_video_mp4_yaz(&dk->video, dk->bolumler, dk->bolum_sayisi);
		}
	}
}

static void aktif_dal_kaydini_surdur(echo_parca4_motor *m, const echo_zaman *simdi)
{
	size_t idx = m->p3.aktif_dal_indisi;
	echo_dal_kaydi *dk;

	if (idx >= m->dal_kayit_sayisi) return;
	dk = &m->dal_kayitlari[idx];
	dk->baslangic_tekduze_ns = simdi->tekduze_ns;
	dk->aktif_kayit_acik = 1;
	m->son_zincir_sayisi = (idx < m->p3.dal_sayisi)
		? (uint64_t)m->p3.dallar[idx].bellek.zincir_sayisi : 0ULL;
}

static echo_bolum *bolum_ekle_ic(echo_parca4_motor *m,
				 size_t dal_indisi,
				 echo_bolum_turu tur,
				 const echo_zaman *zaman,
				 const echo_karar_kaydi *karar_opsiyonel,
				 const char *ozel_ozet,
				 const char *neden_opsiyonel)
{
	echo_dal_kaydi *dk;
	const echo_dal *dal;
	echo_bolum *b;
	int64_t ms;

	if (dal_indisi >= m->dal_kayit_sayisi || dal_indisi >= m->p3.dal_sayisi) return NULL;
	dk = &m->dal_kayitlari[dal_indisi];
	dal = &m->p3.dallar[dal_indisi];

	if (dk->bolum_sayisi == dk->bolum_kapasitesi) {
		size_t yeni_kap = (dk->bolum_kapasitesi == 0u) ? 16u : dk->bolum_kapasitesi * 2u;
		echo_bolum *yeni = (echo_bolum *)realloc(
			dk->bolumler, yeni_kap * sizeof(echo_bolum));
		if (yeni == NULL) return NULL;
		dk->bolumler = yeni;
		dk->bolum_kapasitesi = yeni_kap;
	}

	ms = dal_gecen_ms(dk, zaman);
	if (dk->bolum_sayisi > 0u && ms <= dk->bolumler[dk->bolum_sayisi - 1u].zaman_ms) {
		ms = dk->bolumler[dk->bolum_sayisi - 1u].zaman_ms + 1;
	}

	b = &dk->bolumler[dk->bolum_sayisi++];
	memset(b, 0, sizeof(*b));
	b->bolum_no = (uint64_t)dk->bolum_sayisi;
	b->dal_no = dal->dal_no;
	b->zaman_ms = ms;
	b->zaman = *zaman;
	b->tur = tur;

	b->halka_siniri = dal->bellek.zaman_cizgisi_sayisi;
	b->karar_siniri = dal->karar_sayisi;
	if (dal->bellek.zaman_cizgisi_sayisi > 0u) {
		b->kesim_makine_ns =
			dal->bellek.zaman_cizgisi[dal->bellek.zaman_cizgisi_sayisi - 1u].zaman.makine_ns;
	} else {
		b->kesim_makine_ns = zaman->makine_ns;
	}

	if (karar_opsiyonel != NULL) {
		b->karar_var = 1;
		b->karar_durumu = karar_opsiyonel->durum;
		b->hareket_var = karar_opsiyonel->hareket_secildi;
		b->secilen_hareket = karar_opsiyonel->secilen_hareket;
		b->kaynak_zincir_no = karar_opsiyonel->kaynak_zincir_no;
		b->kaynak_halka_no = karar_opsiyonel->kaynak_halka_no;
		b->secilen_olasilik = karar_opsiyonel->secilen_olasilik;
		b->goreli_kopma_olasiligi = karar_opsiyonel->goreli_kopma_olasiligi;

		if (karar_opsiyonel->hareket_secildi) {
			char hm[96];
			echo_el_olay_metin(&karar_opsiyonel->secilen_hareket, hm, sizeof(hm));
			snprintf(b->baslik, sizeof(b->baslik), "%s — %s (%s)",
				 echo_parca3_karar_durumu_adi(karar_opsiyonel->durum),
				 hm, zaman->insan_zamani);
		} else {
			snprintf(b->baslik, sizeof(b->baslik), "%s (%s)",
				 echo_parca3_karar_durumu_adi(karar_opsiyonel->durum),
				 zaman->insan_zamani);
		}
		snprintf(b->ozet, sizeof(b->ozet), "%s",
			 (ozel_ozet != NULL && ozel_ozet[0] != '\0')
				 ? ozel_ozet : karar_opsiyonel->aciklama);
	} else {
		snprintf(b->baslik, sizeof(b->baslik), "%s (%s)",
			 echo_parca4_bolum_turu_adi(tur), zaman->insan_zamani);
		snprintf(b->ozet, sizeof(b->ozet), "%s",
			 (ozel_ozet != NULL && ozel_ozet[0] != '\0')
				 ? ozel_ozet : echo_parca4_bolum_turu_adi(tur));
	}

	if (neden_opsiyonel != NULL && neden_opsiyonel[0] != '\0') {
		snprintf(b->neden_metni, sizeof(b->neden_metni), "%s", neden_opsiyonel);
	} else if (karar_opsiyonel != NULL) {
		neden_metni_kur(m, karar_opsiyonel, b->neden_metni, sizeof(b->neden_metni));
	} else {
		snprintf(b->neden_metni, sizeof(b->neden_metni), "%.255s", b->ozet);
	}
	return b;
}

static void aktif_dala_video_karesi_yaz(echo_parca4_motor *m,
					const echo_kare *kare,
					const echo_zaman *simdi)
{
	size_t idx = m->p3.aktif_dal_indisi;
	echo_dal_kaydi *dk;
	int64_t pts_ms;

	if (!m->video_kaydi_etkin || kare == NULL || kare->piksel == NULL ||
	    idx >= m->dal_kayit_sayisi) {
		return;
	}
	dk = &m->dal_kayitlari[idx];
	if (!dk->video.hazir) return;
	pts_ms = dal_gecen_ms(dk, simdi);
	if (dk->video.kare_sayisi > 0ULL && pts_ms <= dk->video.son_pts_ms) {
		pts_ms = dk->video.son_pts_ms + 1;
	}
	(void)echo_dal_video_kare_ekle(&dk->video, kare, pts_ms);
}

static int dal_bellek_on_ekini_kur(echo_dal *hedef_dal,
				   const echo_dal *kaynak_dal,
				   size_t halka_siniri,
				   uint64_t kesim_makine_ns,
				   echo_akis_modu akis_modu)
{
	size_t zi;
	size_t eklenen = 0u;

	echo_parca2_yoket(&hedef_dal->bellek);
	if (echo_parca2_baslat(&hedef_dal->bellek, akis_modu) != 0) return -1;

	memset(&hedef_dal->ritim, 0, sizeof(hedef_dal->ritim));
	memset(hedef_dal->tur_dagilimlari, 0, sizeof(hedef_dal->tur_dagilimlari));
	free(hedef_dal->hareket_dagilimlari);
	hedef_dal->hareket_dagilimlari = NULL;
	hedef_dal->hareket_dagilim_sayisi = 0u;
	hedef_dal->hareket_dagilim_kapasitesi = 0u;
	hedef_dal->bekleyen_hareket_var = 0;
	hedef_dal->son_karar_hareketi_var = 0;
	hedef_dal->son_bos_hareket_var = 0;

	if (halka_siniri == 0u) return 0;

	for (zi = 0; zi < kaynak_dal->bellek.zincir_sayisi && eklenen < halka_siniri; zi++) {
		const echo_deneyim_zinciri *z = &kaynak_dal->bellek.zincirler[zi];
		size_t hi;
		int zincir_acildi = 0;

		for (hi = 0; hi < z->halka_sayisi && eklenen < halka_siniri; hi++) {
			const echo_zincir_halkasi *h = &z->halkalar[hi];
			if (h->zaman.makine_ns > kesim_makine_ns) continue;
			if (!zincir_acildi) {
				if (echo_parca2_yeni_zincir_baslat(&hedef_dal->bellek,
								   z->baslangic_notu,
								   &z->baslangic_zamani) != 0) {
					return -1;
				}
				zincir_acildi = 1;
			}
			if (h->tur == ECHO_HALKA_GOZLEM && h->gozlem_mevcut) {
				if (echo_parca2_gozlem_ekle(&hedef_dal->bellek, &h->gozlem) == NULL) return -1;
				eklenen++;
			} else if (h->tur == ECHO_HALKA_HAREKET && h->hareket_mevcut) {
				if (echo_parca2_el_hareketi_ekle(&hedef_dal->bellek,
								 &h->hareket, &h->zaman) == NULL) {
					return -1;
				}
				eklenen++;
			}
		}
	}
	return 0;
}

/* ----------------------------------------------------- yaşam döngüsü ve API */

int echo_parca4_baslat(echo_parca4_motor *m,
		       int32_t ekran_genislik,
		       int32_t ekran_yukseklik,
		       echo_akis_modu akis_modu,
		       const char *kayit_dizini,
		       int video_kaydi_etkin)
{
	echo_zaman simdi;

	if (m == NULL || ekran_genislik <= 0 || ekran_yukseklik <= 0) return -1;
	memset(m, 0, sizeof(*m));
	m->ekran_genislik = ekran_genislik;
	m->ekran_yukseklik = ekran_yukseklik;
	m->akis_modu = akis_modu;
	m->video_kaydi_etkin = video_kaydi_etkin ? 1 : 0;
	m->otomatik_dallan = 1;
	atomic_store(&m->el_cikisi_etkin, 0);
	atomic_store(&m->ayna_koruma_etkin, 0);

	snprintf(m->kayit_dizini, sizeof(m->kayit_dizini), "%s",
		 (kayit_dizini != NULL && kayit_dizini[0] != '\0') ? kayit_dizini : "kayitlar");

	if (m->video_kaydi_etkin && dizin_olustur(m->kayit_dizini) != 0) return -1;
	if (pthread_mutex_init(&m->kilit, NULL) != 0) return -1;
	m->kilit_hazir = 1;

	if (echo_parca1_baslat(&m->p1, ekran_genislik, ekran_yukseklik, akis_modu) != 0) {
		echo_parca4_yoket(m);
		return -1;
	}
	m->p1_hazir = 1;

	if (echo_parca3_baslat(&m->p3, ekran_genislik, ekran_yukseklik, akis_modu) != 0) {
		echo_parca4_yoket(m);
		return -1;
	}
	m->p3_hazir = 1;

	simdi = echo_zaman_simdi();
	if (dal_kaydi_yuvasi_ac(m, 0u, &simdi, 1) != 0) {
		echo_parca4_yoket(m);
		return -1;
	}
	(void)bolum_ekle_ic(m, 0u, ECHO_BOLUM_BASLANGIC, &simdi, NULL,
			    "Kök dal canlı izleme ve kayıt başladı",
			    "Motor çalıştı; Göz, Sinaps ve Parça 1-3 canlı akışa bağlandı.");
	m->son_zincir_sayisi = 0ULL;
	return 0;
}

void echo_parca4_yoket(echo_parca4_motor *m)
{
	size_t i;

	if (m == NULL) return;
	for (i = 0; i < m->dal_kayit_sayisi; i++) {
		if (m->video_kaydi_etkin && m->dal_kayitlari[i].video.hazir &&
		    m->dal_kayitlari[i].video.paket_sayisi > 0u) {
			(void)echo_dal_video_mp4_yaz(&m->dal_kayitlari[i].video,
						     m->dal_kayitlari[i].bolumler,
						     m->dal_kayitlari[i].bolum_sayisi);
		}
		dal_kaydi_yoket(&m->dal_kayitlari[i]);
	}
	free(m->dal_kayitlari);
	for (i = 0; i < m->ani_kare_sayisi; i++) {
		free(m->ani_kareleri[i].argb);
	}
	free(m->ani_kareleri);
	if (m->p3_hazir) echo_parca3_yoket(&m->p3);
	if (m->p1_hazir) echo_parca1_yoket(&m->p1);
	if (m->kilit_hazir) pthread_mutex_destroy(&m->kilit);
	memset(m, 0, sizeof(*m));
}

/* ------------------------------------------- canlı akış işleme */

int echo_parca4_goz_piksel_isle(echo_parca4_motor *m, const echo_goz_olayi *olay)
{
	int r;

	if (m == NULL || olay == NULL) return -1;
	pthread_mutex_lock(&m->kilit);
	r = echo_parca1_goz_piksel_isle(&m->p1, olay);
	pthread_mutex_unlock(&m->kilit);
	return r;
}

static void zincir_gecisi_bolumu_ekle(echo_parca4_motor *m,
				      const echo_dal *aktif,
				      const echo_zaman *simdi,
				      const char *ozet)
{
	size_t idx = m->p3.aktif_dal_indisi;
	echo_dal_kaydi *dk;

	if (aktif == NULL || idx >= m->dal_kayit_sayisi) return;
	dk = &m->dal_kayitlari[idx];
	if (aktif->bellek.zincir_sayisi <= 1u ||
	    aktif->bellek.zincir_sayisi <= dk->son_zincir_bolum_sayisi) {
		dk->son_zincir_bolum_sayisi = (uint64_t)aktif->bellek.zincir_sayisi;
		return;
	}
	dk->son_zincir_bolum_sayisi = (uint64_t)aktif->bellek.zincir_sayisi;
	if (dk->bolum_sayisi > 0u) {
		echo_bolum_turu son_tur = dk->bolumler[dk->bolum_sayisi - 1u].tur;
		if (son_tur == ECHO_BOLUM_YENI_ZINCIR ||
		    son_tur == ECHO_BOLUM_BASLANGIC ||
		    son_tur == ECHO_BOLUM_YENI_DAL ||
		    son_tur == ECHO_BOLUM_COKLU_DAL_KARISTIRMA) {
			return;
		}
	}
	(void)bolum_ekle_ic(m, idx, ECHO_BOLUM_YENI_ZINCIR, simdi, NULL, ozet, ozet);
}

int echo_parca4_sinaps_sinyali_isle(echo_parca4_motor *m,
				    const echo_el_olayi *olay,
				    const echo_zaman *zaman_opsiyonel)
{
	echo_zaman simdi;

	if (m == NULL || olay == NULL || olay->tur == ECHO_EL_BOS) return -1;
	pthread_mutex_lock(&m->kilit);
	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();
	m->sinaps_sinyal_sayisi++;
	m->sinaps_son_ns = simdi.tekduze_ns;
	echo_el_olay_metin(olay, m->sinaps_son_metin, sizeof(m->sinaps_son_metin));

	/* Salt gözlem veya El beklemedeyken Sinaps dürtüsünü Parça 2'ye ham sinyal olarak işle */
	if (m->salt_gozlem || !atomic_load(&m->el_cikisi_etkin)) {
		if (olay->tur != ECHO_EL_BTN_UP && olay->tur != ECHO_EL_KEY_UP) {
			(void)echo_parca1_el_olayi_isle(&m->p1, olay, &simdi);
		}
		if (echo_parca3_el_hareketi_isle(&m->p3, olay, &simdi) != NULL) {
			m->p2_halka_sayisi++;
			m->p2_son_ns = simdi.tekduze_ns;
		}
	}
	pthread_mutex_unlock(&m->kilit);
	return 0;
}

int echo_parca4_el_hareketi_isle(echo_parca4_motor *m,
				 const echo_el_olayi *olay,
				 const echo_zaman *zaman_opsiyonel)
{
	echo_zaman simdi;
	const echo_zincir_halkasi *h;

	if (m == NULL || olay == NULL || olay->tur == ECHO_EL_BOS) return -1;
	pthread_mutex_lock(&m->kilit);
	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	if (olay->tur != ECHO_EL_BTN_UP && olay->tur != ECHO_EL_KEY_UP) {
		(void)echo_parca1_el_olayi_isle(&m->p1, olay, &simdi);
	}
	h = echo_parca3_el_hareketi_isle(&m->p3, olay, &simdi);
	if (h != NULL) {
		const echo_dal *aktif = echo_parca3_aktif_dal_salt(&m->p3);
		m->el_geri_besleme_sayisi++;
		m->el_son_ns = simdi.tekduze_ns;
		m->p2_halka_sayisi++;
		m->p2_son_ns = simdi.tekduze_ns;
		m->son_har_var = 1;
		m->son_har = *olay;
		if (aktif != NULL && aktif->bellek.zincir_sayisi > m->son_zincir_sayisi) {
			char ozet[256];
			char hm[96];
			echo_el_olay_metin(olay, hm, sizeof(hm));
			snprintf(ozet, sizeof(ozet),
				 "Yeni deneyim zinciri (#%zu) — hareket: %s",
				 aktif->bellek.zincir_sayisi, hm);
			zincir_gecisi_bolumu_ekle(m, aktif, &simdi, ozet);
			m->son_zincir_sayisi = (uint64_t)aktif->bellek.zincir_sayisi;
		}
	}
	pthread_mutex_unlock(&m->kilit);
	return (h != NULL) ? 0 : -1;
}

static void karar_sonrasi_gecis_ve_oto_dal(echo_parca4_motor *m,
					   const echo_karar_kaydi *k,
					   const echo_kare *kare_opsiyonel,
					   const echo_zaman *simdi)
{
	size_t aktif_indis;
	echo_dal_kaydi *dk;
	int durum_degisti;

	if (k == NULL) return;
	aktif_indis = m->p3.aktif_dal_indisi;
	if (aktif_indis >= m->dal_kayit_sayisi) return;
	dk = &m->dal_kayitlari[aktif_indis];

	m->p3_karar_sayisi++;
	m->p3_son_ns = simdi->tekduze_ns;

	dk->son_anlik_karar_var = 1;
	dk->son_anlik_durum = k->durum;
	dk->son_anlik_hareket_var = k->hareket_secildi;
	if (k->hareket_secildi) dk->son_anlik_hareket = k->secilen_hareket;
	dk->son_anlik_zaman = *simdi;
	neden_metni_kur(m, k, dk->son_neden_metni, sizeof(dk->son_neden_metni));

	/* BÖLÜM SPAM KORUMASI: yalnız gerçek durum geçişinde yeni bölüm */
	durum_degisti = (!dk->son_karar_bolumu_var ||
			 k->durum != dk->son_bolum_karar_durumu);
	if (durum_degisti) {
		echo_bolum_turu btur = karar_durumundan_bolum_turu(k->durum);
		(void)bolum_ekle_ic(m, aktif_indis, btur, simdi, k, NULL, dk->son_neden_metni);
		dk->son_karar_bolumu_var = 1;
		dk->son_bolum_karar_durumu = k->durum;
	}

	if (m->otomatik_dallan && k->durum == ECHO_KARAR_KOPUS) {
		size_t yeni_indis = 0u;
		uint64_t kaynak_no = m->p3.dallar[aktif_indis].dal_no;
		uint64_t kaynak_bolum_no = (dk->bolum_sayisi > 0u)
			? dk->bolumler[dk->bolum_sayisi - 1u].bolum_no : 0ULL;
		int64_t kaynak_ms = (dk->bolum_sayisi > 0u)
			? dk->bolumler[dk->bolum_sayisi - 1u].zaman_ms : 0;
		char dal_adi[128];

		aktif_dal_kaydini_duraklat(m, simdi);
		snprintf(dal_adi, sizeof(dal_adi), "Kopuş dalı (Dal #%llu)",
			 (unsigned long long)kaynak_no);
		if (echo_parca3_dal_ac(&m->p3, aktif_indis, dal_adi, simdi, &yeni_indis) == 0) {
			if (dal_kaydi_yuvasi_ac(m, yeni_indis, simdi, 1) == 0) {
				echo_dal_kaydi *ydk = &m->dal_kayitlari[yeni_indis];
				const echo_karar_kaydi *yk = echo_parca3_son_karar(&m->p3);
				ydk->bolumden_dallandi = 1;
				ydk->kaynak_dal_no = kaynak_no;
				ydk->kaynak_bolum_no = kaynak_bolum_no;
				ydk->kaynak_zaman_ms = kaynak_ms;
				(void)bolum_ekle_ic(m, yeni_indis, ECHO_BOLUM_YENI_DAL, simdi, yk,
						    "Sistem kopuş anında yeni dal açtı (eski dal korundu)",
						    "Durgunluktan koparak eski dalı bozmadan yeni keşif dalı açtı.");
				m->son_zincir_sayisi =
					(uint64_t)m->p3.dallar[yeni_indis].bellek.zincir_sayisi;
				if (kare_opsiyonel != NULL) {
					aktif_dala_video_karesi_yaz(m, kare_opsiyonel, simdi);
				}
			}
		} else {
			aktif_dal_kaydini_surdur(m, simdi);
		}
	}
}

int echo_parca4_kare_isle(echo_parca4_motor *m,
			  const echo_kare *kare_opsiyonel,
			  const echo_zaman *zaman_opsiyonel,
			  int karar_uret)
{
	echo_zaman simdi;
	const echo_algi_paketi *pkt;
	const echo_kare *kaynak_kare;
	const echo_zincir_halkasi *h;
	size_t bi;

	if (m == NULL) return -1;
	pthread_mutex_lock(&m->kilit);
	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	m->goz_kare_sayisi++;
	m->goz_son_ns = simdi.tekduze_ns;

	if (kare_opsiyonel != NULL) {
		pkt = echo_parca1_kare_degerlendir(&m->p1, kare_opsiyonel, &simdi);
		kaynak_kare = kare_opsiyonel;
	} else {
		pkt = echo_parca1_aktif_kareyi_degerlendir(&m->p1, &simdi);
		kaynak_kare = &m->p1.aktif_kare;
	}
	if (pkt == NULL) {
		pthread_mutex_unlock(&m->kilit);
		return -1;
	}

	/* Parça 1 canlı görünürlük: gerçek değişen bölge kutularını kaydet */
	m->p1_paket_sayisi++;
	m->p1_son_ns = simdi.tekduze_ns;
	m->p1_son_degisen_px = pkt->toplam_degisen_piksel;
	m->p1_son_bolge_sayisi = (pkt->degisen_parca_sayisi < ECHO_P4_MAX_BOLGE)
		? pkt->degisen_parca_sayisi : ECHO_P4_MAX_BOLGE;
	for (bi = 0; bi < m->p1_son_bolge_sayisi; bi++) {
		m->p1_son_bolgeler[bi].x = pkt->degisen_parcalar[bi].x;
		m->p1_son_bolgeler[bi].y = pkt->degisen_parcalar[bi].y;
		m->p1_son_bolgeler[bi].genislik = pkt->degisen_parcalar[bi].genislik;
		m->p1_son_bolgeler[bi].yukseklik = pkt->degisen_parcalar[bi].yukseklik;
	}

	m->son_paket_var = 1;
	m->son_kare_zamani = simdi;

	aktif_dala_video_karesi_yaz(m, kaynak_kare, &simdi);
	ani_karesi_kaydet(m, kaynak_kare, simdi.makine_ns);

	/* Parça 2 + Parça 3 sıfır kopyalı gözlem işleme */
	h = echo_parca3_gozlem_isle(&m->p3, pkt);
	if (h != NULL) {
		const echo_dal *aktif = echo_parca3_aktif_dal_salt(&m->p3);
		m->p2_halka_sayisi++;
		m->p2_son_ns = simdi.tekduze_ns;
		uyanan_ani_goruntusunu_guncelle(m, &simdi);
		if (aktif != NULL && aktif->bellek.zincir_sayisi > m->son_zincir_sayisi) {
			char ozet[256];
			snprintf(ozet, sizeof(ozet),
				 "Yeni sahne bağlamında Zincir #%zu açıldı (%zu değişen bölge)",
				 aktif->bellek.zincir_sayisi, pkt->degisen_parca_sayisi);
			zincir_gecisi_bolumu_ekle(m, aktif, &simdi, ozet);
			m->son_zincir_sayisi = (uint64_t)aktif->bellek.zincir_sayisi;
		}
	}

	if (karar_uret) {
		const echo_karar_kaydi *k = echo_parca3_karar_ver(&m->p3, pkt, &simdi);
		karar_sonrasi_gecis_ve_oto_dal(m, k, kaynak_kare, &simdi);
	}

	pthread_mutex_unlock(&m->kilit);
	return 0;
}

/* ------------------------------------------- Buradan dallan & N-yönlü karışım */

int echo_parca4_bolumden_dallan(echo_parca4_motor *m,
				size_t kaynak_dal_indisi,
				size_t bolum_indisi,
				const char *dal_adi,
				const echo_zaman *zaman_opsiyonel,
				size_t *yeni_dal_indisi_cikti)
{
	echo_zaman simdi;
	size_t yeni_indis = 0u;
	uint64_t kaynak_dal_no;
	uint64_t kaynak_bolum_no;
	int64_t kaynak_zaman_ms;
	size_t hedef_halka_siniri;
	uint64_t hedef_kesim_ns;
	char ad_tampon[128];
	char ozet[256];

	if (m == NULL) return -1;
	pthread_mutex_lock(&m->kilit);
	if (kaynak_dal_indisi >= m->p3.dal_sayisi ||
	    kaynak_dal_indisi >= m->dal_kayit_sayisi ||
	    bolum_indisi >= m->dal_kayitlari[kaynak_dal_indisi].bolum_sayisi) {
		pthread_mutex_unlock(&m->kilit);
		return -1;
	}

	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();
	{
		const echo_bolum *bol = &m->dal_kayitlari[kaynak_dal_indisi].bolumler[bolum_indisi];
		kaynak_dal_no = m->p3.dallar[kaynak_dal_indisi].dal_no;
		kaynak_bolum_no = bol->bolum_no;
		kaynak_zaman_ms = bol->zaman_ms;
		hedef_halka_siniri = bol->halka_siniri;
		hedef_kesim_ns = bol->kesim_makine_ns;
	}

	if (dal_adi != NULL && dal_adi[0] != '\0') {
		snprintf(ad_tampon, sizeof(ad_tampon), "%s", dal_adi);
	} else {
		snprintf(ad_tampon, sizeof(ad_tampon),
			 "Dal #%llu · Bölüm #%llu dalı",
			 (unsigned long long)kaynak_dal_no,
			 (unsigned long long)kaynak_bolum_no);
	}

	aktif_dal_kaydini_duraklat(m, &simdi);
	if (echo_parca3_dal_ac(&m->p3, kaynak_dal_indisi, ad_tampon, &simdi, &yeni_indis) != 0) {
		aktif_dal_kaydini_surdur(m, &simdi);
		pthread_mutex_unlock(&m->kilit);
		return -1;
	}

	if (hedef_halka_siniri < m->p3.dallar[kaynak_dal_indisi].bellek.zaman_cizgisi_sayisi) {
		if (dal_bellek_on_ekini_kur(&m->p3.dallar[yeni_indis],
					    &m->p3.dallar[kaynak_dal_indisi],
					    hedef_halka_siniri, hedef_kesim_ns,
					    m->akis_modu) != 0) {
			pthread_mutex_unlock(&m->kilit);
			return -1;
		}
	}

	if (dal_kaydi_yuvasi_ac(m, yeni_indis, &simdi, 0) != 0) {
		pthread_mutex_unlock(&m->kilit);
		return -1;
	}

	m->dal_kayitlari[yeni_indis].bolumden_dallandi = 1;
	m->dal_kayitlari[yeni_indis].kaynak_dal_no = kaynak_dal_no;
	m->dal_kayitlari[yeni_indis].kaynak_bolum_no = kaynak_bolum_no;
	m->dal_kayitlari[yeni_indis].kaynak_zaman_ms = kaynak_zaman_ms;

	snprintf(ozet, sizeof(ozet),
		 "Dal #%llu · Bölüm #%llu (%.1f sn) ön ekinden dallandı (%zu halka miras alındı)",
		 (unsigned long long)kaynak_dal_no, (unsigned long long)kaynak_bolum_no,
		 (double)kaynak_zaman_ms / 1000.0,
		 m->p3.dallar[yeni_indis].bellek.zaman_cizgisi_sayisi);
	(void)bolum_ekle_ic(m, yeni_indis, ECHO_BOLUM_YENI_DAL, &simdi,
			    echo_parca3_son_karar(&m->p3), ozet, ozet);
	m->son_zincir_sayisi = (uint64_t)m->p3.dallar[yeni_indis].bellek.zincir_sayisi;

	if (m->p1.ilk_sahne_alindi) {
		aktif_dala_video_karesi_yaz(m, &m->p1.aktif_kare, &simdi);
	}
	if (yeni_dal_indisi_cikti != NULL) *yeni_dal_indisi_cikti = yeni_indis;

	pthread_mutex_unlock(&m->kilit);
	return 0;
}

int echo_parca4_dallari_karistir(echo_parca4_motor *m,
				 const size_t *kaynak_dal_indisleri,
				 size_t kaynak_dal_sayisi,
				 const char *dal_adi,
				 const echo_zaman *zaman_opsiyonel,
				 size_t *yeni_dal_indisi_cikti)
{
	echo_zaman simdi;
	size_t yeni_indis = 0u;
	char ozet[256];

	if (m == NULL || kaynak_dal_indisleri == NULL || kaynak_dal_sayisi < 2u) return -1;
	pthread_mutex_lock(&m->kilit);
	simdi = (zaman_opsiyonel != NULL) ? *zaman_opsiyonel : echo_zaman_simdi();

	aktif_dal_kaydini_duraklat(m, &simdi);
	if (echo_parca3_dallari_karistir(&m->p3, kaynak_dal_indisleri, kaynak_dal_sayisi,
					 dal_adi, &simdi, &yeni_indis) != 0) {
		aktif_dal_kaydini_surdur(m, &simdi);
		pthread_mutex_unlock(&m->kilit);
		return -1;
	}

	if (dal_kaydi_yuvasi_ac(m, yeni_indis, &simdi, 0) != 0) {
		pthread_mutex_unlock(&m->kilit);
		return -1;
	}

	snprintf(ozet, sizeof(ozet),
		 "%zu farklı dalın anıları harmanlandı (%zu zincir, %zu halka; eski dallar korundu)",
		 kaynak_dal_sayisi,
		 m->p3.dallar[yeni_indis].bellek.zincir_sayisi,
		 m->p3.dallar[yeni_indis].bellek.zaman_cizgisi_sayisi);
	(void)bolum_ekle_ic(m, yeni_indis, ECHO_BOLUM_COKLU_DAL_KARISTIRMA, &simdi,
			    echo_parca3_son_karar(&m->p3), ozet, ozet);
	m->son_zincir_sayisi = (uint64_t)m->p3.dallar[yeni_indis].bellek.zincir_sayisi;

	if (m->p1.ilk_sahne_alindi) {
		aktif_dala_video_karesi_yaz(m, &m->p1.aktif_kare, &simdi);
	}
	if (yeni_dal_indisi_cikti != NULL) *yeni_dal_indisi_cikti = yeni_indis;

	pthread_mutex_unlock(&m->kilit);
	return 0;
}

int echo_parca4_dal_sec(echo_parca4_motor *m, size_t dal_indisi)
{
	echo_zaman simdi;

	if (m == NULL) return -1;
	pthread_mutex_lock(&m->kilit);
	if (dal_indisi >= m->p3.dal_sayisi || dal_indisi >= m->dal_kayit_sayisi) {
		pthread_mutex_unlock(&m->kilit);
		return -1;
	}
	simdi = echo_zaman_simdi();
	if (dal_indisi != m->p3.aktif_dal_indisi) {
		aktif_dal_kaydini_duraklat(m, &simdi);
		(void)echo_parca3_dal_sec(&m->p3, dal_indisi);
		aktif_dal_kaydini_surdur(m, &simdi);
	}
	pthread_mutex_unlock(&m->kilit);
	return 0;
}

int echo_parca4_tum_videolari_muhurle(echo_parca4_motor *m)
{
	size_t i;
	int hata = 0;

	if (m == NULL) return -1;
	pthread_mutex_lock(&m->kilit);
	for (i = 0; i < m->dal_kayit_sayisi; i++) {
		echo_dal_kaydi *dk = &m->dal_kayitlari[i];
		if (m->video_kaydi_etkin && dk->video.hazir && dk->video.paket_sayisi > 0u) {
			if (echo_dal_video_mp4_yaz(&dk->video, dk->bolumler, dk->bolum_sayisi) != 0) {
				hata = -1;
			}
		}
	}
	pthread_mutex_unlock(&m->kilit);
	return hata;
}

void echo_parca4_ozet_yazdir(echo_parca4_motor *m, FILE *cikti)
{
	size_t i;
	size_t k;
	echo_zaman simdi;

	if (m == NULL || cikti == NULL) return;
	pthread_mutex_lock(&m->kilit);
	simdi = echo_zaman_simdi();

	fprintf(cikti, "============================================================\n");
	fprintf(cikti, "echo — Birleşik Biyolojik Motor Özeti\n");
	fprintf(cikti, "Makine zamanı: %llu ns\n", (unsigned long long)simdi.makine_ns);
	fprintf(cikti, "İnsan zamanı: %s\n", simdi.insan_zamani);
	fprintf(cikti, "Akış sayaçları: Göz=%llu kare | Sinaps=%llu sinyal | Parça 1=%llu paket | Parça 2=%llu halka | Parça 3=%llu karar | El=%llu komut\n",
		(unsigned long long)m->goz_kare_sayisi,
		(unsigned long long)m->sinaps_sinyal_sayisi,
		(unsigned long long)m->p1_paket_sayisi,
		(unsigned long long)m->p2_halka_sayisi,
		(unsigned long long)m->p3_karar_sayisi,
		(unsigned long long)m->gonderilen_el_komutu);
	if (m->p3.aktif_dal_indisi < m->p3.dal_sayisi) {
		const echo_dal *ad = &m->p3.dallar[m->p3.aktif_dal_indisi];
		fprintf(cikti, "Aktif dal: Dal #%llu (%s)\n",
			(unsigned long long)ad->dal_no, ad->ad);
	}
	fprintf(cikti, "Dal ağacı (%zu canlı dal; silme ve budama yok):\n", m->p3.dal_sayisi);
	for (i = 0; i < m->p3.dal_sayisi; i++) {
		const echo_dal *d = &m->p3.dallar[i];
		const echo_dal_kaydi *dk = (i < m->dal_kayit_sayisi) ? &m->dal_kayitlari[i] : NULL;
		fprintf(cikti, "  Dal #%llu [%s] — %zu zincir, %zu halka, %zu bölüm",
			(unsigned long long)d->dal_no, d->ad,
			d->bellek.zincir_sayisi,
			d->bellek.zaman_cizgisi_sayisi,
			(dk != NULL) ? dk->bolum_sayisi : 0u);
		if (dk != NULL && m->video_kaydi_etkin) {
			fprintf(cikti, " | Video: %s (%llu kare)",
				dk->video.video_yolu, (unsigned long long)dk->video.kare_sayisi);
		}
		fprintf(cikti, "\n");
		if (dk != NULL) {
			for (k = 0; k < dk->bolum_sayisi; k++) {
				const echo_bolum *b = &dk->bolumler[k];
				fprintf(cikti,
					"    Bölüm #%llu [%.2f sn | %s | Makine zamanı: %llu ns] %s\n",
					(unsigned long long)b->bolum_no,
					(double)b->zaman_ms / 1000.0,
					b->zaman.insan_zamani,
					(unsigned long long)b->zaman.makine_ns,
					b->baslik);
			}
		}
	}
	pthread_mutex_unlock(&m->kilit);
}
