/*
 * echo_parca3.h — echo Parça 3: Gerilim, Kopuş ve Sınırsız (N-Yönlü) Dallanma
 * Çekirdeği.
 *
 * 0x14 Ekosistemi — Mevcut Parça 1 (ham görsel algı) ve Parça 2 (canlı
 * zincir, içerik eşleştirme ve hatırlama) katmanlarının doğrudan üzerine
 * oturan; PRNG zar atma, sayaç tablosuyla kura çekme, sabit eşik, sabit
 * katsayı, sabit süre penceresi, silme, budama, unutma, genelleme varsayımı,
 * ödül-ceza puanı, hazır ML/RL kütüphanesi veya yapay anlık görüntü kimliği
 * bürokrasisi olmadan karar veren, durgunluktan kopan ve sınırsız (N-yönlü)
 * dallanma / çoklu dal karıştırma yürüten karar çekirdeği.
 *
 * ============================================================================
 * KALICI MİMARİ NOT — AKIŞ KURALI VE AÇIK UÇLU SERBEST MOD
 * ============================================================================
 * 1. Standart Akış (ECHO_AKIS_STANDART — echo_parca1.h ve echo_parca2.h ile
 *    birebir uyumlu):
 *      - Görsel + karar yolu : Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> Sinaps -> El
 *      - Ham hareket geri beslemesi: El -> Sinaps -> Parça 2
 *        (yolda birleştirilmeden ayrı ham sinyal olarak ulaşır)
 *      - Parça 3, doğrudan Parça 2'nin uyanan canlı zincirlerinden, Parça 1'in
 *        gerçek görsel yapısından (değişen bölgeler ve yapısal köşe noktaları)
 *        ve dalın kendi eklemeli karar/durgunluk geçmişinden türeyen gerilim-
 *        doygunluk çekişiyle hareket seçer, durgunluktan kopar ve ham `el`
 *        komutlarını Sinaps üzerinden El'e yayınlar.
 *
 * 2. Serbest Mod (ECHO_AKIS_SERBEST):
 *      - İleride standart sıralı akışın yanında her parçanın kendi başına
 *        bağımsız akış olabildiği serbest mod da desteklenecektir.
 *      - Bu nedenle Parça 3 sabit tek yönlü bir boru hattına kilitlenmez;
 *        `akis_modu`, açık uçlu tepki yayın kancası (`tepki_kancasi`) ve
 *        karar dinleyici kancası (`karar_kancasi`) her dalda ve karar
 *        kaydında açık uçlu tutulur.
 * ============================================================================
 *
 * KESİN TASARIM İLKELERİ (TAVİZSİZ):
 *   - PRNG / rastgele sayı üreteci (zar atma) yoktur: koordinat, tuş, düğme ve
 *     karar seçimi tamamen Parça 1'in gerçek görsel yapısından, Parça 2'nin
 *     yaşayan deneyim zincirlerinden ve gerilim/doygunluk dinamiğinden doğar.
 *   - Küresel sayaç tablosu ve genelleme varsayımı yoktur: başka sahnede işe
 *     yaramış bir hareket, o sahneyi uyandırmayan yeni bir sahnede sayaç
 *     puanıyla dayatılmaz; her kanıt doğrudan yaşayan Parça 2 zincirlerinden
 *     okunur.
 *   - Sabit eşik, sabit katsayı ve sabit süre penceresi varsayımı yoktur:
 *     gerilim ve kopuş sistemin kendi geçmiş akışındaki çözüm ritmine göre
 *     göreli çalışır.
 *   - Silme, budama, eleme, kapasite üst sınırı veya otomatik unutma yoktur:
 *     hiçbir dal, karar kaydı, deneyim veya zincir silinmez.
 *   - Hazır ML/RL kütüphanesi, ödül-ceza puanı, yargı etiketi veya yapay
 *     anlık görüntü kimliği bürokrasisi yoktur.
 *   - Sınırsız (N-yönlü) dallanma ve çoklu dal karıştırma: 2 dal sınırı
 *     yoktur; 3, 10 veya N tane dal tek yeni bir dalda harmanlanabilir ve
 *     tüm eski dallar eksiksiz korunur.
 *   - İkili zaman (`Makine zamanı` + yerel Türkçe `İnsan zamanı`) doğrudan
 *     Parça 1'in `echo_zaman.c` katmanından kullanılır (`Z`'li ISO yasaktır).
 *   - Kullanıcıya görünen tüm etiket, rapor ve video alanları arı Türkçedir.
 */
#ifndef ECHO_PARCA3_H
#define ECHO_PARCA3_H

#include "echo_parca2.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define ECHO_PARCA3_SURUM "0.2.0"

/* ---------------------------------------------------------- karar durumları */

typedef enum echo_karar_durumu {
	ECHO_KARAR_HATIRLANAN_YOL = 1,       /* Hatırlanan yol */
	ECHO_KARAR_KESIF = 2,                /* Keşif */
	ECHO_KARAR_KOPUS = 3,                /* Kopuş */
	ECHO_KARAR_ENKAZDAN_DENEME = 4,      /* Enkazdan deneme */
	ECHO_KARAR_YENI_DAL = 5,             /* Yeni dal */
	ECHO_KARAR_COKLU_DAL_KARISTIRMA = 6  /* Çoklu dal karıştırma */
} echo_karar_durumu;

/* Bir adayın havuza hangi kaynaktan geldiğini gösterir */
typedef enum echo_aday_kokeni {
	ECHO_ADAY_HATIRLANAN_YOL = 1,   /* Parça 2 uyanan zincir devam halkası */
	ECHO_ADAY_ENKAZDAN = 2,         /* Başka geçmiş zincirde gerçek değişim yaratmış hareket */
	ECHO_ADAY_KESIF = 3,            /* Parça 1 görsel yapısına dayalı keşif hareketi */
	ECHO_ADAY_KOPUS_TURU = 4        /* Durgun hareket türünden farklı hareket türüne kopuş */
} echo_aday_kokeni;

/* ------------------------------------------------------------- aday hareket */

typedef struct echo_karar_adayi {
	echo_el_olayi hareket;
	echo_aday_kokeni koken;

	uint64_t kaynak_zincir_no;      /* 0 ise görsel keşif/kopuş kaynaklı */
	uint64_t kaynak_halka_no;       /* Uyanan veya enkazdaki başlangıç/hareket halkası */
	uint64_t sonuc_halka_no;        /* Hareket sonrasında değişimin gözlendiği halka */
	size_t tekrar_sayisi;           /* Yaşayan Parça 2 zincirlerinde doğrudan kanıt sayısı */
	double gozlenen_degisim_orani;  /* İlgili zincir halkalarında gözlenen ham değişim oranı */
	double ham_yakinlik;            /* Uyanan zincir yapısal yakınlığı (varsa) */
	double gorsel_onem;             /* Parça 1 görsel değişim/köşe belirginliği */
	size_t doygunluk_yuku;          /* Mevcut sahne içi tekrar + karşılıksızlık yorgunluğu */

	double goreli_agirlik;          /* Doygunlukla dengelenmiş etkin çekiş (> 0) */
	double cekis_payi;              /* Havuz içi normalize çekiş payı (her zaman > 0) */
} echo_karar_adayi;

/* ------------------------------------------- geçmiş çözüm ve durgunluk ritmi */

/*
 * Sabit eşiksiz, sistemin kendi geçmiş akışından türeyen değişim/durgunluk
 * ritim kaydı (sadece eklemeli toplamlar; silme/budama/sabit pencere yok).
 */
typedef struct echo_ritim_dagilimi {
	uint64_t tamamlanan_seri_sayisi;  /* Gerçek değişimle sonlanan seri sayısı */
	uint64_t toplam_seri_uzunlugu;    /* Değişim öncesindeki toplam boş adım sayısı */
	uint64_t toplam_durgun_ns;        /* Değişim öncesindeki toplam durgun süre (ns) */

	uint64_t toplam_adim_sayisi;
	uint64_t degisimli_adim_sayisi;
	uint64_t bos_adim_sayisi;

	uint64_t ardisik_bos_adim;        /* Mevcut kesintisiz karşılıksız hareket sayısı */
	uint64_t ardisik_bos_ns;          /* Mevcut kesintisiz durgun süre (ns) */
	int durgunluk_baslangic_var;
	echo_zaman durgunluk_baslangici;
} echo_ritim_dagilimi;

/* --------------------------------------------------------------- karar kaydı */

typedef struct echo_karar_kaydi {
	uint64_t karar_no;               /* 1'den başlayan tekil karar sıra numarası */
	size_t dal_indisi;
	uint64_t dal_no;
	echo_akis_modu akis_modu;
	echo_zaman zaman;                /* Makine zamanı + İnsan zamanı */

	echo_karar_durumu durum;
	int hareket_secildi;
	echo_el_olayi secilen_hareket;

	/* Seçimin kaynağı (uyanan zincir, enkaz veya çoklu dal) */
	uint64_t kaynak_zincir_no;
	uint64_t kaynak_halka_no;
	uint64_t sonuc_halka_no;
	echo_el_komut_turu kopulan_hareket_turu; /* Kopuşta terk edilen hareket türü */

	/* Gerilim ve ritim anlık özeti (tamamen kendi geçmiş akışına göreli) */
	double secilen_cekis_payi;
	double goreli_gerilim;
	double gecmis_ortalama_bos_adim;
	uint64_t anlik_ardisik_bos_adim;

	/* Bu kararda değerlendirilen tüm aday havuzu (budamasız) */
	echo_karar_adayi *adaylar;
	size_t aday_sayisi;

	/* Yeni dal / Çoklu dal karıştırma ise ilgili kaynak dal numaraları */
	uint64_t *ilgili_dal_nolari;
	size_t ilgili_dal_sayisi;

	char aciklama[256];              /* Arı Türkçe kısa karar açıklaması */
} echo_karar_kaydi;

/* -------------------------------------------------------- sınırsız dal yapısı */

typedef struct echo_dal {
	uint64_t dal_no;                 /* 1'den başlayan canlı dal numarası */
	char ad[128];
	echo_akis_modu akis_modu;

	echo_zaman olusturma_zamani;
	echo_zaman son_etkinlik_zamani;

	/* N-yönlü soy bağı (2 dal sınırı yoktur; 0, 1 veya N kaynak dal) */
	size_t *kaynak_dal_indisleri;
	size_t kaynak_dal_sayisi;
	int karistirma_dali;             /* 1 ise çoklu dal karıştırma ile doğdu */

	/* Her dal kendi canlı Parça 2 bellek ağını taşır (silme/budama yok) */
	echo_parca2_motor bellek;

	/* Dalın kendi değişim/durgunluk ritmi (sayaç/kura tablosu yok) */
	echo_ritim_dagilimi ritim;

	/* Gerçek görsel bağıl yönelim için son bilinen imleç konumu */
	int imlec_biliniyor;
	int32_t son_imlec_x;
	int32_t son_imlec_y;

	/* Son gerçek ekran değişiminin karar tarihçesindeki sınırı (silme yok) */
	size_t son_degisim_karar_indisi;

	/* Son karar / eylem sonrası değişim takibi */
	int bekleyen_hareket_var;
	echo_el_olayi bekleyen_hareket;
	echo_zaman bekleyen_hareket_zamani;
	int son_karar_hareketi_var;
	echo_el_olayi son_karar_hareketi;
	int son_bos_hareket_var;
	echo_el_olayi son_bos_hareket;

	/* Dal içi karar tarihçesi (sadece eklemeli, budamasız) */
	echo_karar_kaydi *kararlar;
	size_t karar_sayisi;
	size_t karar_kapasitesi;
} echo_dal;

/* ----------------------------------------------------- Parça 3 ana motoru */

/* Açık uçlu karar dinleyici kancası (serbest mod ve üst katmanlar için) */
typedef void (*echo_parca3_karar_kancasi_fn)(void *baglam,
					     const echo_dal *aktif_dal,
					     const echo_karar_kaydi *karar);

typedef struct echo_parca3_motor {
	int32_t ekran_genislik;
	int32_t ekran_yukseklik;
	echo_akis_modu akis_modu;

	/* Sınırsız canlı dal ağacı (asla silinmez, budanmaz, elenmez) */
	echo_dal *dallar;
	size_t dal_sayisi;
	size_t dal_kapasitesi;
	size_t aktif_dal_indisi;

	uint64_t sonraki_dal_no;
	uint64_t sonraki_karar_no;

	/* Tüm dallar arası son karar konumu */
	int son_karar_var;
	size_t son_karar_dal_indisi;
	size_t son_karar_indisi;

	/* Açık uçlu Sinaps -> El tepki çıkışı ve karar dinleyici kancaları */
	echo_tepki_yayin_fn tepki_kancasi;
	void *tepki_baglami;
	echo_parca3_karar_kancasi_fn karar_kancasi;
	void *karar_baglami;
} echo_parca3_motor;

/* ----------------------------------------------------- yaşam döngüsü ve API */

int echo_parca3_baslat(echo_parca3_motor *m,
		       int32_t ekran_genislik,
		       int32_t ekran_yukseklik,
		       echo_akis_modu akis_modu);
void echo_parca3_yoket(echo_parca3_motor *m);

/* Açık uçlu akış kancaları (Standart ve Serbest mod uyumlu) */
void echo_parca3_tepki_kancasi_tak(echo_parca3_motor *m,
				   echo_tepki_yayin_fn fn,
				   void *baglam);
void echo_parca3_karar_kancasi_tak(echo_parca3_motor *m,
				   echo_parca3_karar_kancasi_fn fn,
				   void *baglam);

/* Aktif dal ve Parça 2 bellek erişimi */
echo_dal *echo_parca3_aktif_dal(echo_parca3_motor *m);
const echo_dal *echo_parca3_aktif_dal_salt(const echo_parca3_motor *m);
const echo_karar_kaydi *echo_parca3_son_karar(const echo_parca3_motor *m);

/*
 * Standart akış girdileri:
 *   - Parça 1 -> Parça 2 -> Parça 3 görsel gözlem paketi işleme
 *   - El -> Sinaps -> Parça 2 ayrı ham hareket sinyali işleme
 */
const echo_zincir_halkasi *echo_parca3_gozlem_isle(echo_parca3_motor *m,
						   const echo_algi_paketi *paket);
const echo_zincir_halkasi *echo_parca3_el_hareketi_isle(echo_parca3_motor *m,
							const echo_el_olayi *olay,
							const echo_zaman *zaman_opsiyonel);

/*
 * Parça 3 ana karar adımı (PRNG'siz, sayaç tablosuz):
 *   1. Aktif dalın Parça 2 uyanan zincirlerinden devam yollarını okur.
 *   2. Karşılıksız hareketler kendi geçmiş ritmini aştığında sabit eşiksiz
 *      gerilimle Kopuş veya Enkazdan deneme havuzunu kurar.
 *   3. Görsel keşif ve kopuş hareketlerini doğrudan Parça 1'in değişen
 *      bölgeleri ve yapısal köşe noktalarından çıkarır.
 *   4. Aday havuzu üstünde gerilim ve doygunluk dengesiyle (tek sabit cevaba
 *      kilitlenmeden, hiçbir adayı sıfıra indirmeden) hareket seçer.
 *   5. Tepki kancası takılıysa ham `el` protokol satırlarını Sinaps/El'e yayar.
 */
const echo_karar_kaydi *echo_parca3_karar_ver(echo_parca3_motor *m,
					      const echo_algi_paketi *son_paket_opsiyonel,
					      const echo_zaman *zaman_opsiyonel);

/*
 * Sınırsız (N-yönlü) dallanma ve çoklu dal karıştırma:
 *   - Yapay anlık görüntü kimliği olmadan doğrudan canlı daldan yeni dal açar.
 *   - Sayı sınırı olmadan (3, 10, N) dalın Parça 2 zincirlerini ve ritim
 *     geçmişini tek yeni dalda harmanlar; hiçbir kaynak dal silinmez.
 */
int echo_parca3_dal_ac(echo_parca3_motor *m,
		       size_t kaynak_dal_indisi,
		       const char *dal_adi,
		       const echo_zaman *zaman_opsiyonel,
		       size_t *yeni_dal_indisi_cikti);

int echo_parca3_dallari_karistir(echo_parca3_motor *m,
				 const size_t *kaynak_dal_indisleri,
				 size_t kaynak_dal_sayisi,
				 const char *dal_adi,
				 const echo_zaman *zaman_opsiyonel,
				 size_t *yeni_dal_indisi_cikti);

int echo_parca3_dal_sec(echo_parca3_motor *m, size_t dal_indisi);

/* ------------------------------------------- el protokolü ve Türkçe rapor */

const char *echo_parca3_karar_durumu_adi(echo_karar_durumu durum);
const char *echo_parca3_hareket_turu_adi(echo_el_komut_turu tur);

/* Parça 3 -> Sinaps -> El ham protokol satırı üreticisi */
int echo_parca3_el_komut_bicimle(const echo_el_olayi *olay,
				 char *tampon,
				 size_t boyut);
int echo_parca3_el_birakma_komutu_bicimle(const echo_el_olayi *olay,
					  char *tampon,
					  size_t boyut);

void echo_parca3_karar_yazdir(const echo_parca3_motor *m,
			      const echo_karar_kaydi *karar,
			      FILE *cikti);
void echo_parca3_dal_agaci_yazdir(const echo_parca3_motor *m, FILE *cikti);
void echo_parca3_durum_yazdir(const echo_parca3_motor *m, FILE *cikti);

/* ------------------------------------------- zorunlu doğrulama: --test-karar */

typedef struct echo_test_karar_ayar {
	int32_t ekran_genislik;     /* Göz retina genişliği (varsayılan: 1920) */
	int32_t ekran_yukseklik;    /* Göz retina yüksekliği (varsayılan: 1200) */
	int32_t kare_sayisi;        /* 0 ise kullanıcı Q/Esc/Ctrl+C basana kadar canlı çalışır */
	echo_akis_modu akis_modu;   /* Varsayılan: ECHO_AKIS_STANDART */
	const char *video_yolu;     /* MP4 kayıt dosyası (varsayılan: parca3_test_karar.mp4) */
	const char *goz_kanal_yolu; /* Göz -> Sinaps -> Parça 1 kanalı (NULL = standart girdi) */
	const char *el_kanal_yolu;  /* El -> Sinaps -> Parça 2 ayrı ham hareket kanalı (opsiyonel) */
	const char *tepki_kanal_yolu; /* Parça 3 -> Sinaps -> El çıkış kanalı (opsiyonel) */
	const char *komut_kanal_yolu; /* Canlı dal/karıştırma/karar kontrol kanalı (opsiyonel) */
	const char *rapor_yolu;     /* Oturum sonu Türkçe rapor dosyası (opsiyonel) */
	int pencere_ac;             /* 1 ise Always-On-Top X11/Cairo penceresi açar */
	int ayrinti_acik;           /* 0 = görsel karar ekranı, 1 = sayısal ayrıntı paneli */
	int otomatik_karar;         /* 1 ise her gözlem adımında karar üretir */
} echo_test_karar_ayar;

int echo_test_karar_calistir(const echo_test_karar_ayar *ayar);

#endif /* ECHO_PARCA3_H */
