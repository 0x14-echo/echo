/*
 * echo_parca4.h — echo Birleşik Çekirdek ve Saf Native C Görsel İzleyici.
 *
 * 0x14 Ekosistemi — Mevcut Parça 1 (ham görsel algı), Parça 2 (canlı zincir
 * ve hatırlama) ve Parça 3 (karar, kopuş ve sınırsız dallanma) katmanlarını
 * kaynak kodlarına dokunmadan tek çalışan motorda (`./echo`) birleştirir.
 *
 * ============================================================================
 * KALICI MİMARİ NOT — AKIŞ KURALI VE AÇIK UÇLU SERBEST MOD
 * ============================================================================
 * 1. Standart Akış (ECHO_AKIS_STANDART — Parça 1, 2 ve 3 ile birebir uyumlu):
 *      - Görsel + karar yolu : Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> Sinaps -> El
 *      - Ham hareket yolu    : El  -> Sinaps -> Parça 2 (yolda birleştirilmeden ayrı ham sinyal)
 *      - Tüm parçalar tek gövdede canlı haberleşir: Parça 1 değişim bölgeleri,
 *        Parça 2 uyanan eski anı kareleri (`öncesi -> hareket -> sonrası`),
 *        Parça 3 karar/kopuş nedeni ve Parça 4 bölüm/dal ağacı tek native
 *        pencerede insan gözüyle doğrudan anlaşılır biçimde görünür.
 *
 * 2. Serbest Mod (ECHO_AKIS_SERBEST):
 *      - Standart sıralı akışın yanında her parçanın kendi başına bağımsız
 *        akış olabildiği serbest mod desteği açık uçlu korunur.
 * ============================================================================
 */
#ifndef ECHO_PARCA4_H
#define ECHO_PARCA4_H

#include "echo_parca3.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define ECHO_PARCA4_SURUM "0.3.0"
#define ECHO_P4_ANI_W 192
#define ECHO_P4_ANI_H 120
#define ECHO_P4_MAX_BOLGE 12

/* ----------------------------------------------------------- bölüm türleri */

typedef enum echo_bolum_turu {
	ECHO_BOLUM_BASLANGIC = 1,            /* Dal başlangıcı */
	ECHO_BOLUM_YENI_ZINCIR = 2,          /* Yeni zincir */
	ECHO_BOLUM_HATIRLANAN_YOL = 3,       /* Hatırlanan yol */
	ECHO_BOLUM_KESIF = 4,                /* Keşif */
	ECHO_BOLUM_KOPUS = 5,                /* Kopuş */
	ECHO_BOLUM_ENKAZDAN_DENEME = 6,      /* Enkazdan deneme */
	ECHO_BOLUM_YENI_DAL = 7,             /* Yeni dal */
	ECHO_BOLUM_COKLU_DAL_KARISTIRMA = 8  /* Çoklu dal karıştırma */
} echo_bolum_turu;

/* Parça 1'in ekranda yakaladığı tek değişim kutusu (ekran koordinatları) */
typedef struct echo_degisim_kutusu {
	int32_t x;
	int32_t y;
	int32_t genislik;
	int32_t yukseklik;
} echo_degisim_kutusu;

/*
 * Parça 2 uyanan eski anı görseli için eklemeli küçük kare arşivi (silme yok).
 * Her gözlem karesi `makine_ns` damgasıyla 192x120 ARGB32 olarak saklanır;
 * Parça 2 geçmiş bir halkayı uyandırdığında insan gözü o anı karesini ve
 * sonrasındaki değişim karesini birebir görür.
 */
typedef struct echo_ani_karesi {
	uint64_t makine_ns;
	uint8_t *argb; /* ECHO_P4_ANI_W * ECHO_P4_ANI_H * 4 */
} echo_ani_karesi;

/* Parça 2'nin şu an uyandırdığı en güçlü eski anının görsel özeti */
typedef struct echo_uyanan_ani_goruntusu {
	int mevcut;
	uint64_t zincir_no;
	uint64_t halka_no;
	uint64_t onceki_makine_ns;
	double kac_sn_once;
	char onceki_insan_zamani[64];
	int yapilan_hareket_var;
	char yapilan_hareket[96];

	int ani_karesi_var;
	uint8_t ani_argb[ECHO_P4_ANI_W * ECHO_P4_ANI_H * 4];
	int sonrasi_karesi_var;
	uint8_t sonrasi_argb[ECHO_P4_ANI_W * ECHO_P4_ANI_H * 4];
} echo_uyanan_ani_goruntusu;

/*
 * Bir dalın video zaman çizelgesindeki tek bir gerçek geçiş bölümü (chapter).
 * Yapay anlık görüntü kimliği tutmaz; doğrudan dalın eklemeli canlı zincir
 * ön ekine (`kesim_makine_ns`, `halka_siniri`, `karar_siniri`) bağlıdır.
 */
typedef struct echo_bolum {
	uint64_t bolum_no;
	uint64_t dal_no;
	int64_t zaman_ms;
	echo_zaman zaman;
	echo_bolum_turu tur;

	int karar_var;
	echo_karar_durumu karar_durumu;
	int hareket_var;
	echo_el_olayi secilen_hareket;
	uint64_t kaynak_zincir_no;
	uint64_t kaynak_halka_no;
	double secilen_olasilik;
	double goreli_kopma_olasiligi;

	/* Canlı durum ön ek sınırları */
	size_t halka_siniri;
	size_t karar_siniri;
	uint64_t kesim_makine_ns;

	char baslik[256];
	char ozet[320];
	char neden_metni[256];           /* İnsanın tek bakışta anlayacağı Türkçe neden */
} echo_bolum;

/* ------------------------------------------- dal bazlı H.264 akış + MP4 */

typedef struct echo_h264_paket {
	int64_t pts_ms;
	int64_t dts_ms;
	int32_t flags;
	uint32_t boyut;
	uint8_t *veri;
} echo_h264_paket;

typedef struct echo_dal_video {
	int hazir;
	uint64_t dal_no;
	int32_t genislik;
	int32_t yukseklik;
	char video_yolu[512];
	char metadata_yolu[512];

	void *kodlayici_ic;
	uint8_t *ek_veri;
	size_t ek_veri_boyutu;

	echo_h264_paket *paketler;
	size_t paket_sayisi;
	size_t paket_kapasitesi;

	uint8_t *son_kare_rgb;
	size_t son_kare_boyutu;
	int son_kare_var;

	uint64_t kare_sayisi;
	int64_t son_pts_ms;
	uint64_t son_mux_kare;
	size_t son_mux_bolum;
} echo_dal_video;

typedef struct echo_video_cozucu {
	void *ic;
	uint64_t acik_dal_no;
	size_t son_paket_indisi;
	int son_kare_hazir;
	int32_t cikti_genislik;
	int32_t cikti_yukseklik;
	uint8_t *argb_tampon;
	size_t argb_boyutu;
} echo_video_cozucu;

typedef struct echo_pencere_kaydedici {
	void *ic;
	int hazir;
	int32_t genislik;
	int32_t yukseklik;
	uint64_t kare_sayisi;
} echo_pencere_kaydedici;

/* ------------------------------------------- dal kaydı (video + bölümler) */

typedef struct echo_dal_kaydi {
	uint64_t dal_no;
	uint64_t baslangic_tekduze_ns;
	int64_t birikimli_sure_ms;
	int aktif_kayit_acik;

	int sistem_acti;
	int bolumden_dallandi;
	uint64_t kaynak_dal_no;
	uint64_t kaynak_bolum_no;
	int64_t kaynak_zaman_ms;

	/* Bölüm spam koruması: yalnız gerçek durum/olay geçişinde yeni bölüm açılır */
	int son_karar_bolumu_var;
	echo_karar_durumu son_bolum_karar_durumu;
	uint64_t son_zincir_bolum_sayisi;

	/* Aktif dalın anlık karar ve açıklama telemetrisi */
	int son_anlik_karar_var;
	echo_karar_durumu son_anlik_durum;
	int son_anlik_hareket_var;
	echo_el_olayi son_anlik_hareket;
	echo_zaman son_anlik_zaman;
	char son_neden_metni[256];

	echo_bolum *bolumler;
	size_t bolum_sayisi;
	size_t bolum_kapasitesi;

	echo_dal_video video;
} echo_dal_kaydi;

/* ----------------------------------------------------- Parça 4 / echo ana motoru */

typedef struct echo_parca4_motor {
	pthread_mutex_t kilit;
	int kilit_hazir;

	int32_t ekran_genislik;
	int32_t ekran_yukseklik;
	echo_akis_modu akis_modu;
	char kayit_dizini[512];

	/* Mevcut Parça 1 ve Parça 3 (içinde her dalın Parça 2 belleği) sıfır kopyayla gömülü */
	echo_parca1_motor p1;
	echo_parca3_motor p3;
	int p1_hazir;
	int p3_hazir;

	echo_dal_kaydi *dal_kayitlari;
	size_t dal_kayit_sayisi;
	size_t dal_kayit_kapasitesi;

	/* Eklemeli küçük kare arşivi (Parça 2 uyanan anıları gözle görmek için; silme yok) */
	echo_ani_karesi *ani_kareleri;
	size_t ani_kare_sayisi;
	size_t ani_kare_kapasitesi;

	/* Canlı 6 aşamalı boru hattı görünürlüğü (Göz -> Sinaps -> P1 -> P2 -> P3 -> El) */
	uint64_t goz_kare_sayisi;
	uint64_t goz_son_ns;
	uint64_t sinaps_sinyal_sayisi;
	uint64_t sinaps_son_ns;
	char sinaps_son_metin[96];
	uint64_t p1_paket_sayisi;
	uint64_t p1_son_ns;
	uint64_t p1_son_degisen_px;
	size_t p1_son_bolge_sayisi;
	echo_degisim_kutusu p1_son_bolgeler[ECHO_P4_MAX_BOLGE];
	uint64_t p2_halka_sayisi;
	uint64_t p2_son_ns;
	echo_uyanan_ani_goruntusu p2_uyanan_ani;
	uint64_t p3_karar_sayisi;
	uint64_t p3_son_ns;
	uint64_t el_geri_besleme_sayisi;
	uint64_t el_son_ns;

	/* Kendi pencere dikdörtgeni (ayna döngüsü ve yanlış tıklama koruması) */
	atomic_int pencere_x;
	atomic_int pencere_y;
	atomic_int pencere_w;
	atomic_int pencere_h;
	atomic_int ayna_koruma_etkin;

	int son_paket_var;
	echo_zaman son_kare_zamani;
	uint64_t son_zincir_sayisi;
	int son_har_var;
	echo_el_olayi son_har;
	int video_kaydi_etkin;
	int otomatik_dallan;
	int salt_gozlem;
	atomic_int el_cikisi_etkin;
	int el_bagli;
	int sinaps_bagli;
	uint64_t gonderilen_el_komutu;
} echo_parca4_motor;

/* ----------------------------------------------------- yaşam döngüsü ve API */

int echo_parca4_baslat(echo_parca4_motor *m,
		       int32_t ekran_genislik,
		       int32_t ekran_yukseklik,
		       echo_akis_modu akis_modu,
		       const char *kayit_dizini,
		       int video_kaydi_etkin);
void echo_parca4_yoket(echo_parca4_motor *m);

int echo_parca4_goz_piksel_isle(echo_parca4_motor *m, const echo_goz_olayi *olay);
int echo_parca4_sinaps_sinyali_isle(echo_parca4_motor *m,
				    const echo_el_olayi *olay,
				    const echo_zaman *zaman_opsiyonel);
int echo_parca4_el_hareketi_isle(echo_parca4_motor *m,
				 const echo_el_olayi *olay,
				 const echo_zaman *zaman_opsiyonel);

int echo_parca4_kare_isle(echo_parca4_motor *m,
			  const echo_kare *kare_opsiyonel,
			  const echo_zaman *zaman_opsiyonel,
			  int karar_uret);

int echo_parca4_bolumden_dallan(echo_parca4_motor *m,
				size_t kaynak_dal_indisi,
				size_t bolum_indisi,
				const char *dal_adi,
				const echo_zaman *zaman_opsiyonel,
				size_t *yeni_dal_indisi_cikti);

int echo_parca4_dallari_karistir(echo_parca4_motor *m,
				 const size_t *kaynak_dal_indisleri,
				 size_t kaynak_dal_sayisi,
				 const char *dal_adi,
				 const echo_zaman *zaman_opsiyonel,
				 size_t *yeni_dal_indisi_cikti);

int echo_parca4_dal_sec(echo_parca4_motor *m, size_t dal_indisi);
int64_t echo_parca4_dal_suresi_ms(const echo_dal_kaydi *dk, const echo_zaman *simdi);
int echo_parca4_tum_videolari_muhurle(echo_parca4_motor *m);

/* ------------------------------------------- video kodlama, çözme ve MP4 */

int echo_dal_video_baslat(echo_dal_video *v,
			  int32_t genislik,
			  int32_t yukseklik,
			  const char *kayit_dizini,
			  uint64_t dal_no);
int echo_dal_video_kare_ekle(echo_dal_video *v,
			     const echo_kare *kare,
			     int64_t pts_ms);
int echo_dal_video_mp4_yaz(echo_dal_video *v,
			   const echo_bolum *bolumler,
			   size_t bolum_sayisi);
void echo_dal_video_yoket(echo_dal_video *v);

void echo_video_cozucu_baslat(echo_video_cozucu *c);
void echo_video_cozucu_yoket(echo_video_cozucu *c);
int echo_video_cozucu_kare_getir(echo_video_cozucu *c,
				 const echo_dal_video *v,
				 int64_t hedef_ms,
				 int32_t hedef_genislik,
				 int32_t hedef_yukseklik);

int echo_pencere_kaydedici_baslat(echo_pencere_kaydedici *k,
				  const char *dosya_yolu,
				  int32_t genislik,
				  int32_t yukseklik,
				  int32_t fps);
int echo_pencere_kaydedici_kare_yaz(echo_pencere_kaydedici *k,
				    const uint8_t *argb_piksel,
				    int stride,
				    int64_t pts_ms);
void echo_pencere_kaydedici_kapat(echo_pencere_kaydedici *k);

/* ------------------------------------------- arı Türkçe etiketler ve özet */

const char *echo_parca4_bolum_turu_adi(echo_bolum_turu tur);
void echo_parca4_ozet_yazdir(echo_parca4_motor *m, FILE *cikti);

/* ------------------------------------------- saf native SDL2 + Cairo arayüz */

typedef struct echo_parca4_pencere_ayar {
	int32_t genislik;
	int32_t yukseklik;
	const char *kayit_mp4_yolu;
	atomic_int *durdur_bayragi;
} echo_parca4_pencere_ayar;

int echo_parca4_pencere_calistir(echo_parca4_motor *m,
				 const echo_parca4_pencere_ayar *ayar);

#endif /* ECHO_PARCA4_H */
