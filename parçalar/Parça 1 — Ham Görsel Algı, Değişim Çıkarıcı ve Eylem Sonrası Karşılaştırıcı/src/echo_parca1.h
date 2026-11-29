/*
 * echo_parca1.h — echo Parça 1: Ham Görsel Algı, Değişim Çıkarıcı ve
 * Eylem Sonrası Karşılaştırıcı.
 *
 * 0x14 Ekosistemi — Varsayımsız, statik ağırlıksız, gerçek çözünürlüklü
 * algı omurgası.
 *
 * ============================================================================
 * KALICI MİMARİ NOT — AKIŞ KURALI VE AÇIK UÇLU SERBEST MOD
 * ============================================================================
 * 1. Standart Akış (ECHO_AKIS_STANDART):
 *      - Göz ham ekran sinyalini Sinaps'a ayrı gönderir:  Göz -> Sinaps -> ML
 *      - El ham hareket sinyalini Sinaps'a ayrı gönderir: El  -> Sinaps -> ML
 *      - Yolda hiçbir birleştirme veya işlem yapılmaz; iki ayrı ham sinyali
 *        bir araya getirip değerlendiren tek yer ML'dir.
 *      - Yeni tepki akışı:                                ML  -> Sinaps -> El
 *
 * 2. Serbest Mod (ECHO_AKIS_SERBEST):
 *      - İleride standart akışın yanında, her parçanın kendi başına bağımsız
 *        akış olabildiği (örneğin gözün gördüğünü elin kendi inisiyatifiyle
 *        doğrudan tetikleyebildiği) serbest mod da desteklenecektir.
 *      - Bu nedenle akış yönlendirme arayüzü sabit boru hattına kilitlenmez;
 *        kanal kimliği ve yönlendirme kancası açık uçlu bırakılır.
 * ============================================================================
 *
 * KESİN TASARIM İLKELERİ:
 *   - Sabit eşik ve sabit bekleme süresi varsayımı yoktur.
 *   - Görüntü hiçbir aşamada küçültülmez veya sabit boyuta ezilmez; hem
 *     Genel sahne içeriği hem Değişen parçalar gerçek çözünürlükte işlenir.
 *   - Hiçbir kayıt silinmez, budanmaz veya unutulmaz (sadece eklemeli tarihçe).
 *   - Zaman iki ayrı alanda tutulur: Makine zamanı ve İnsan zamanı (Z'li ISO yok).
 *   - Kullanıcıya görünen tüm etiketler arı Türkçedir.
 */
#ifndef ECHO_PARCA1_H
#define ECHO_PARCA1_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define ECHO_PARCA1_SURUM "0.1.0"

/* ------------------------------------------------------ akış yönlendirmesi */

typedef enum echo_akis_modu {
	ECHO_AKIS_STANDART = 0, /* Göz->Sinaps->ML, El->Sinaps->ML, ML->Sinaps->El */
	ECHO_AKIS_SERBEST = 1   /* Her parçanın kendi başına akış olabildiği açık uçlu mod */
} echo_akis_modu;

typedef enum echo_kanal_turu {
	ECHO_KANAL_GOZ = 1,    /* Göz -> Sinaps -> ML ham ekran sinyali */
	ECHO_KANAL_EL = 2,     /* El  -> Sinaps -> ML ham hareket sinyali */
	ECHO_KANAL_TEPKI = 3   /* ML  -> Sinaps -> El tepki çıkış yolu */
} echo_kanal_turu;

/* ----------------------------------------------------------- ikili zaman */

/*
 * Makine zamanı: parçalar arası dahili hassas nanosaniye damgası.
 * İnsan zamanı : kullanıcıya gösterilen yerel Türkçe zaman biçimi
 *                (ör. "12:37 AM - 30 Kasım 2026"). Z'li ISO biçimi yasaktır.
 */
typedef struct echo_zaman {
	uint64_t makine_ns;     /* CLOCK_REALTIME nanosaniye */
	uint64_t tekduze_ns;    /* CLOCK_MONOTONIC nanosaniye (sıralama/fark için) */
	char insan_zamani[64];  /* Yerel Türkçe görünüm */
} echo_zaman;

echo_zaman echo_zaman_simdi(void);
void echo_zaman_insan_bicimle(uint64_t makine_ns, char *tampon, size_t boyut);

/* -------------------------------------------------- gerçek arayüz sinyalleri */

/* goz çıktısı: "[X, Y, R, G, B]" */
typedef struct echo_goz_olayi {
	int32_t x;
	int32_t y;
	uint8_t r;
	uint8_t g;
	uint8_t b;
} echo_goz_olayi;

/* el protokolü: MOVE_ABS, MOVE_REL, BTN_DOWN, BTN_UP, KEY_DOWN, KEY_UP */
typedef enum echo_el_komut_turu {
	ECHO_EL_BOS = 0,
	ECHO_EL_MOVE_ABS = 1,
	ECHO_EL_MOVE_REL = 2,
	ECHO_EL_BTN_DOWN = 3,
	ECHO_EL_BTN_UP = 4,
	ECHO_EL_KEY_DOWN = 5,
	ECHO_EL_KEY_UP = 6
} echo_el_komut_turu;

typedef enum echo_el_buton {
	ECHO_EL_BTN_SOL = 0,
	ECHO_EL_BTN_SAG = 1,
	ECHO_EL_BTN_ORTA = 2
} echo_el_buton;

typedef struct echo_el_olayi {
	echo_el_komut_turu tur;
	int32_t a;
	int32_t b;
	echo_el_buton buton;
	char ham_metin[96];
} echo_el_olayi;

/* Dönüş: 1 geçerli olay, 0 boş/yorum satırı, -1 geçersiz biçim. */
int echo_goz_satir_ayristir(const char *satir, echo_goz_olayi *cikti);
int echo_el_satir_ayristir(const char *satir, echo_el_olayi *cikti);
void echo_el_olay_metin(const echo_el_olayi *olay, char *tampon, size_t boyut);

/* --------------------------------------------------------- tam çözünürlük */

/* Gerçek çözünürlükte RGB24 kare tamponu (küçültme/ezme yok). */
typedef struct echo_kare {
	int32_t genislik;
	int32_t yukseklik;
	uint8_t *piksel; /* genislik * yukseklik * 3 bayt (R, G, B) */
} echo_kare;

int echo_kare_olustur(echo_kare *k, int32_t genislik, int32_t yukseklik);
int echo_kare_kopyala(echo_kare *hedef, const echo_kare *kaynak);
void echo_kare_yoket(echo_kare *k);

/* ---------------------------------------------------- yapısal içerik çıkarımı */

/*
 * Yerel şekil anahtar noktası:
 * Sabit eşik olmadan, pozitif yapı tensörü (det(M) > 0) ve 3x3 katı yerel
 * azami koşuluyla gerçek çözünürlükte çıkarılır.
 */
typedef struct echo_anahtar_nokta {
	int32_t x;              /* Bölge içi gerçek x konumu */
	int32_t y;              /* Bölge içi gerçek y konumu */
	float bagil_x;          /* [0, 1] normalize konum (farklı boyut karşılaştırması için) */
	float bagil_y;          /* [0, 1] normalize konum */
	uint8_t yon_kutusu;     /* 0..7 gradyan yön dilimi */
	uint8_t census_deseni;  /* 3x3 komşuluk göreli parlaklık imzası (8 bit, eşiksiz) */
	float kose_tepkisi;     /* Yapı tensörü determinantı (köşe şiddeti) */
	float yerel_kontrast;   /* 3x3 yerel parlaklık aralığı */
} echo_anahtar_nokta;

/*
 * Hem Genel sahne içeriği hem Değişen parçalar (öncesi ve sonrası) için
 * kendi gerçek çözünürlüğünde çıkarılan ortak yapısal içerik.
 */
typedef struct echo_yapisal_icerik {
	int32_t genislik;
	int32_t yukseklik;
	uint64_t piksel_sayisi;

	/* Kenarlar */
	double kenar_enerjisi;        /* Piksel başına ortalama gradyan büyüklüğü */
	double kenar_yogunlugu;       /* Sıfırdan büyük gradyanlı piksel oranı [0, 1] */
	double yon_dagilimi[8];       /* Normalize 8 yönlü kenar enerji dağılımı */

	/* Kontrast geçişleri */
	uint64_t kontrast_gecis_sayisi; /* Yatay + dikey parlaklık geçiş sayısı */
	double ortalama_kontrast;       /* 3x3 yerel kontrast ortalaması */
	double azami_kontrast;          /* Gözlenen en yüksek yerel kontrast */
	double parlaklik_ort;           /* Ortalama parlaklık [0, 255] */
	double parlaklik_sapma;         /* Parlaklık standart sapması */

	/* Köşeler ve yerel şekil anahtar noktaları (dinamik, budamasız) */
	size_t anahtar_nokta_sayisi;
	echo_anahtar_nokta *anahtar_noktalar;
} echo_yapisal_icerik;

/*
 * Farklı boyutlardaki iki görüntünün boyut eşitlenmeden doğrudan yapısal
 * içerikleri üzerinden karşılaştırılmasının sonucu.
 */
typedef struct echo_icerik_karsilastirma {
	double yon_benzerligi;        /* [0, 1] 8-yön dağılım kesişimi */
	double kenar_enerji_farki;    /* Mutlak kenar enerjisi farkı */
	double kontrast_farki;        /* Mutlak ortalama kontrast farkı */
	double parlaklik_farki;       /* Mutlak ortalama parlaklık farkı */
	size_t yeni_beliren_yapi;     /* Sonraki içerikte olup öncekinde eşleşmeyen anahtar nokta */
	size_t kaybolan_yapi;         /* Önceki içerikte olup sonrakinde eşleşmeyen anahtar nokta */
	size_t sabit_kalan_yapi;      /* İki içerikte yapısal olarak korunan anahtar nokta */
} echo_icerik_karsilastirma;

int echo_yapisal_cikar(const echo_kare *kare, int32_t x0, int32_t y0,
		       int32_t genislik, int32_t yukseklik,
		       echo_yapisal_icerik *cikti);
void echo_yapisal_yoket(echo_yapisal_icerik *icerik);
int echo_yapisal_kopyala(echo_yapisal_icerik *hedef, const echo_yapisal_icerik *kaynak);

echo_icerik_karsilastirma echo_icerik_karsilastir(const echo_yapisal_icerik *onceki,
						  const echo_yapisal_icerik *sonraki);

/* ------------------------------------------------------- değişen parçalar */

typedef struct echo_degisen_parca {
	int32_t x;
	int32_t y;
	int32_t genislik;
	int32_t yukseklik;
	uint64_t degisen_piksel_sayisi;
	double degisim_siddeti;         /* Değişen piksellerde ortalama kanal farkı [0, 255] */
	uint8_t azami_kanal_farki;      /* En büyük tek kanal farkı [0, 255] */
	echo_yapisal_icerik onceki_icerik;   /* Değişmeden önceki içerik */
	echo_yapisal_icerik sonraki_icerik;  /* Değiştikten sonraki içerik */
	echo_icerik_karsilastirma icerik_farki;
} echo_degisen_parca;

/* ------------------------------------------- eylem öncesiyle karşılaştırma */

typedef struct echo_eylem_karsilastirma {
	int mevcut;                          /* 1 ise geçerli bir eylem referansı var */
	echo_el_olayi eylem;                 /* Referansı kilitleyen El hareket sinyali */
	echo_zaman eylem_zamani;             /* El sinyalinin ulaştığı zaman */
	echo_zaman referans_zamani;          /* Eylemden önce Parça 1'in kendi gönderdiği sahne zamanı */
	uint64_t referansa_gore_degisen_px;  /* İlk referans sahneye göre değişen toplam piksel */
	double referansa_gore_siddet;        /* Referansa göre ortalama değişim şiddeti */
	size_t yeni_beliren_bolge_sayisi;    /* İlk referans sahneye göre ayrışan değişen bölge sayısı */
	echo_icerik_karsilastirma sahne_farki; /* Yeni beliren, kaybolan, sabit kalan yapılar */
} echo_eylem_karsilastirma;

/* ---------------------------------------------- opsiyonel ortam katmanı yuvası */

/*
 * Ana omurga yalnızca saf görsel yapıyı üretir. İleride ses, dokunma veya
 * başka bir ortam/duyu katmanı eklendiğinde bu yuva üzerinden paketin yanına
 * takılabilir.
 */
typedef struct echo_ortam_eklenti {
	char katman_adi[64];
	char ozet[256];
	void *ham_veri;
	size_t ham_boyut;
	void (*serbest_birak)(void *ham_veri);
} echo_ortam_eklenti;

typedef int (*echo_ortam_topla_fn)(void *baglam, const echo_zaman *zaman,
				   echo_ortam_eklenti *cikti);

typedef struct echo_ortam_yuvasi {
	const char *katman_adi;
	echo_ortam_topla_fn topla;
	void *baglam;
} echo_ortam_yuvasi;

/* ----------------------------------------------------------- algı paketi */

typedef struct echo_algi_paketi {
	echo_zaman zaman;                         /* Makine zamanı + İnsan zamanı */
	echo_akis_modu akis_modu;
	int durgun;                               /* 1 ise piksel değişimi yok, durgunluk korundu */
	uint64_t toplam_degisen_piksel;
	double genel_degisim_siddeti;

	echo_yapisal_icerik genel_sahne;          /* Genel sahne içeriği (tam çözünürlük) */

	size_t degisen_parca_sayisi;              /* Değişen parçalar */
	echo_degisen_parca *degisen_parcalar;

	echo_eylem_karsilastirma eylem_karsilastirma; /* Eylem öncesiyle karşılaştırma */

	int ortam_eklentisi_var;                  /* Opsiyonel ortam katmanı yuvası çıktısı */
	echo_ortam_eklenti ortam_eklentisi;
} echo_algi_paketi;

void echo_algi_paketi_yoket(echo_algi_paketi *paket);
void echo_algi_paketi_yazdir(const echo_algi_paketi *paket, FILE *cikti);

/* ----------------------------------------------- budamasız eklemeli tarihçe */

/* Silme, budama ve unutma yasaktır: kayıtlar yalnızca büyüyen diziye eklenir. */
typedef struct echo_algi_gecmisi {
	echo_algi_paketi *kayitlar;
	size_t sayi;
	size_t kapasite;
} echo_algi_gecmisi;

/* ----------------------------------------------------- Parça 1 motoru */

/* İleride serbest mod veya ML -> Sinaps -> El tepki çıkışı için açık uçlu kanca */
typedef void (*echo_tepki_yayin_fn)(void *baglam, echo_kanal_turu hedef_kanal,
				    const char *satir);

typedef struct echo_parca1_motor {
	int32_t genislik;
	int32_t yukseklik;
	echo_akis_modu akis_modu;

	int ilk_sahne_alindi;
	echo_kare onceki_kare;
	echo_kare aktif_kare;
	echo_yapisal_icerik son_yayinlanan_sahne;
	echo_zaman son_yayinlanan_zaman;

	/* Eylem öncesi kilitlenen ilk referans sahne */
	int eylem_bekleniyor;
	echo_el_olayi son_el_olayi;
	echo_zaman son_el_zamani;
	echo_kare referans_kare;
	echo_yapisal_icerik referans_sahne;
	echo_zaman referans_zamani;

	/* Sıcak yolda yeniden ayırma yapmamak için bağlı bileşen çalışma tamponları */
	uint8_t *fark_maskesi;
	uint8_t *ziyaret_maskesi;
	int32_t *bfs_kuyruk;

	/* Opsiyonel ortam katmanı yuvası */
	int ortam_yuvasi_etkin;
	echo_ortam_yuvasi ortam_yuvasi;

	/* Açık uçlu tepki / serbest akış kancası */
	echo_tepki_yayin_fn tepki_kancasi;
	void *tepki_baglami;

	/* Budamasız tarihçe */
	echo_algi_gecmisi gecmis;
} echo_parca1_motor;

int echo_parca1_baslat(echo_parca1_motor *m, int32_t genislik, int32_t yukseklik,
		       echo_akis_modu akis_modu);
void echo_parca1_yoket(echo_parca1_motor *m);

void echo_parca1_ortam_yuvasi_tak(echo_parca1_motor *m, const echo_ortam_yuvasi *yuva);
void echo_parca1_tepki_kancasi_tak(echo_parca1_motor *m, echo_tepki_yayin_fn fn, void *baglam);

/* Göz -> Sinaps -> ML kanalından gelen ham piksel güncellemesini aktif kareye işler */
int echo_parca1_goz_piksel_isle(echo_parca1_motor *m, const echo_goz_olayi *olay);

/* El -> Sinaps -> ML kanalından gelen ham hareket sinyalini işler ve eylem öncesi referansı kilitler */
int echo_parca1_el_olayi_isle(echo_parca1_motor *m, const echo_el_olayi *olay,
			      const echo_zaman *zaman_opsiyonel);

/* Mevcut son sahneyi doğrudan karşılaştırma referansı olarak kilitler (--test-bolge başlangıç referansı için) */
int echo_parca1_referans_kilitle(echo_parca1_motor *m, const char *aciklama,
				 const echo_zaman *zaman_opsiyonel);

/* Tam çözünürlüklü yeni bir kareyi değerlendirir, paketi tarihçeye ekler ve işaretçisini döner */
const echo_algi_paketi *echo_parca1_kare_degerlendir(echo_parca1_motor *m,
						     const echo_kare *yeni_kare,
						     const echo_zaman *zaman_opsiyonel);

/* Göz piksel olaylarıyla birikmiş aktif kareyi değerlendirir */
const echo_algi_paketi *echo_parca1_aktif_kareyi_degerlendir(echo_parca1_motor *m,
							     const echo_zaman *zaman_opsiyonel);

/* ------------------------------------------- zorunlu doğrulama: --test-bolge */

typedef struct echo_test_bolge_ayar {
	int rastgele_konum;       /* 1 ise gerçek 1920x1200 ekranda rastgele kare seç */
	int32_t x;
	int32_t y;
	int32_t kenar;            /* Kare gözlem bölgesi kenarı (varsayılan 320 px) */
	int32_t kare_sayisi;      /* 0 ise kullanıcı Q/Esc/Ctrl+C basana kadar canlı çalışır */
	const char *video_yolu;   /* MP4 kayıt dosyası */
	const char *el_kanal_yolu; /* Gerçek El -> Sinaps -> ML ham hareket kanalı (opsiyonel) */
	int pencere_ac;           /* 1 ise canlı etkileşimli X11 gözlem penceresi açar */
} echo_test_bolge_ayar;

int echo_test_bolge_calistir(const echo_test_bolge_ayar *ayar);

#endif /* ECHO_PARCA1_H */
