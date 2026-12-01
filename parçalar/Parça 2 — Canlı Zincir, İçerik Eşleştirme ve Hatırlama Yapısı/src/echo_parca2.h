/*
 * echo_parca2.h — echo Parça 2: Canlı Zincir, İçerik Eşleştirme ve
 * Hatırlama Yapısı.
 *
 * 0x14 Ekosistemi — Parça 1'in ham görsel algı paketleri ile El'den ayrı
 * gelen ham hareket sinyallerini sabit eşik, sabit süre penceresi, silme,
 * budama veya unutma varsayımı olmadan canlı deneyim zincirlerinde ören,
 * geriye dönük zenginleştiren ve içerik/bağlam örtüşmesiyle hatırlayan
 * bellek ve eşleştirme katmanı.
 *
 * ============================================================================
 * KALICI MİMARİ NOT — AKIŞ KURALI VE AÇIK UÇLU SERBEST MOD
 * ============================================================================
 * 1. Standart Akış (ECHO_AKIS_STANDART — echo_parca1.h ile birebir uyumlu):
 *      - Görsel yol  : Göz -> Sinaps -> ML (echo)
 *      - Hareket yolu: El  -> Sinaps -> ML (echo) (yolda birleştirilmeden ayrı
 *                      ham sinyal olarak ulaşır)
 *      - Tepki yolu  : ML (echo) -> Sinaps -> El
 *      - ML (echo) içinde Parça 1 (ham görsel algı) ürettiği gerçek gözlem
 *        paketlerini (Genel sahne içeriği, Değişen parçalar, Eylem öncesiyle
 *        karşılaştırma, Makine zamanı, İnsan zamanı) ve ayrı gelen ham hareket
 *        sinyallerini Parça 2'ye aktarır; Parça 2 ikisini kendi Makine zamanı
 *        değerleriyle aynı zaman çizgisinde hizalar.
 *
 * 2. Serbest Mod (ECHO_AKIS_SERBEST):
 *      - İleride bu standart akışın yanında, her parçanın kendi başına bağımsız
 *        akış olabildiği serbest mod da desteklenecektir.
 *      - Bu nedenle akış yönlendirmesi sabit bir boru hattına kilitlenmez;
 *        akis_modu, kaynak kanal kimliği ve açık uçlu yayın/dinleyici kancası
 *        her olay ve zincir kaydında doğrudan taşınır.
 * ============================================================================
 *
 * KESİN TASARIM İLKELERİ (TAVİZSİZ):
 *   - Sabit eşik, sabit katsayı ve sabit süre penceresi varsayımı yoktur;
 *     yakınlık dereceleri ve geçen süreler kesilmeden ham değerleriyle korunur.
 *   - Silme, budama, eleme, kapasite üst sınırı veya otomatik unutma
 *     yoktur; tüm halkalar, eşleştirmeler, zenginleştirmeler ve zincirler
 *     dinamik büyüyen bellek yapısında eksiksiz saklanır.
 *   - Hazır yapay zekâ / pekiştirmeli öğrenme kütüphanesi, ödül-ceza puanı,
 *     yargı etiketi ve anlık görüntü kimliği bürokrasisi yoktur.
 *   - İkili zaman (Makine zamanı + yerel Türkçe İnsan zamanı) doğrudan
 *     Parça 1'in echo_zaman.c katmanından kullanılır (Z'li ISO yasaktır).
 *   - Görüntü küçültülmez/ezilmez; Parça 1'in tam çözünürlüklü yapısal imzası
 *     ve echo_icerik_karsilastir doğrudan kullanılır.
 *   - Kullanıcıya görünen tüm etiket ve rapor alanları arı Türkçedir.
 */
#ifndef ECHO_PARCA2_H
#define ECHO_PARCA2_H

#include "echo_parca1.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define ECHO_PARCA2_SURUM "0.1.0"

/* ----------------------------------------------------- halka ve olay türleri */

typedef enum echo_halka_turu {
	ECHO_HALKA_GOZLEM = 1,   /* Göz -> Sinaps -> ML (Parça 1 algı paketi) */
	ECHO_HALKA_HAREKET = 2   /* El  -> Sinaps -> ML (ayrı ham hareket) */
} echo_halka_turu;

/* ------------------------------------------- sabit eşiksiz içerik eşleştirme */

/*
 * İki yapısal içeriğin Parça 1'deki echo_icerik_karsilastir üzerinden
 * kesme çizgisi olmadan elde edilen ham yakınlık ölçümü.
 */
typedef struct echo_yakinlik_olcusu {
	echo_icerik_karsilastirma ham_fark; /* Parça 1'in ham karşılaştırma sonucu */
	double yapisal_ortaklik_orani;      /* sabit / (sabit + yeni + kaybolan), yoksa 0 */
	double kenar_enerji_orani;          /* min/max [0, 1], ikisi 0 ise 1 */
	double kontrast_orani;              /* min/max [0, 1], ikisi 0 ise 1 */
	double parlaklik_yakinligi;         /* 1 - (parlaklik_farki / 255.0) [0, 1] */
	double ham_yakinlik_derecesi;       /* Katsayısız eşit bileşen ortalaması [0, 1] */
	int ortak_anahtar_var;              /* 1 ise sabit_kalan_yapi > 0 */
	int icerik_ortustu;                 /* 1 ise sıfır-eşiksiz gerçek yapısal örtüşme var */
} echo_yakinlik_olcusu;

/*
 * Yeni gelen bir gözlem halkasının geçmişteki her bir gözlem halkasıyla
 * yapay kesme çizgisi olmadan tutulan ham eşleştirme kaydı.
 */
typedef struct echo_halka_eslesme {
	size_t gecmis_zincir_indisi;
	size_t gecmis_halka_indisi;
	uint64_t gecmis_halka_no;

	echo_yakinlik_olcusu genel_sahne_olcusu;

	int parca_karsilastirildi;
	size_t simdiki_parca_indisi;
	size_t gecmis_parca_indisi;
	echo_yakinlik_olcusu en_yakin_parca_olcusu;
	double tum_parcalar_ortalama_yakinlik; /* Tüm değişen parçaların eşit ortalaması */

	double birlesik_ham_yakinlik; /* Kesilmeden korunan ham yakınlık derecesi */
	int baglam_ortustu;           /* 1 ise sıfır-eşiksiz gerçek içerik örtüşmesi var */
} echo_halka_eslesme;

/* ------------------------------------------- geriye dönük zenginleştirme */

/*
 * Parça 1'den Eylem öncesiyle karşılaştırma verisi ulaştığında ilgili geçmiş
 * halkaya silmeden eklenen geriye dönük zenginleştirme kaydı.
 */
typedef struct echo_zenginlestirme_kaydi {
	uint64_t kaynak_gozlem_halka_no;    /* Bu sonucu üreten sonraki gözlem halkası */
	size_t kaynak_zincir_indisi;        /* Kaynak gözlem halkasının bulunduğu zincir */
	size_t kaynak_halka_indisi;
	echo_zaman gozlem_zamani;           /* Makine zamanı + İnsan zamanı */
	uint64_t eylemden_gecen_ns;         /* Eylem anından bu gözleme geçen ham süre (ns) */
	uint64_t referanstan_gecen_ns;      /* İlk referans sahneden bu gözleme geçen ham süre (ns) */

	echo_el_olayi eylem;
	uint64_t referansa_gore_degisen_px;
	double referansa_gore_siddet;
	size_t yeni_beliren_bolge_sayisi;
	echo_icerik_karsilastirma ilk_sahneye_gore_fark; /* Yeni beliren / kaybolan / sabit kalan */
} echo_zenginlestirme_kaydi;

/* ---------------------------------------------------------- zincir halkası */

typedef struct echo_zincir_halkasi {
	uint64_t halka_no;                  /* Ağ içi tekil sıra numarası (1'den başlar) */
	size_t zincir_indisi;               /* Ait olduğu deneyim zinciri */
	size_t zincir_ici_indis;            /* Zincir içindeki konumu */
	echo_halka_turu tur;
	echo_kanal_turu kaynak_kanal;       /* ECHO_KANAL_GOZ veya ECHO_KANAL_EL */
	echo_akis_modu akis_modu;

	echo_zaman zaman;                   /* Kendi Makine zamanı + İnsan zamanı */

	/* Zaman çizgisindeki ham süre farkları (sabit süre penceresi yok) */
	int onceki_halka_var;
	size_t onceki_halka_indisi;         /* Zincir içi önceki halka */
	uint64_t onceki_halkadan_gecen_ns;  /* Önceki halkadan bu halkaya geçen ham ns */

	int sonraki_halka_var;
	size_t sonraki_halka_indisi;        /* Zincir içi sonraki halka */

	/* Hareket -> sonraki gözlem bağlantısı (ham geçen süre) */
	int ilgili_hareket_var;
	uint64_t ilgili_hareket_halka_no;
	size_t ilgili_hareket_zincir_indisi;
	size_t ilgili_hareket_halka_indisi;
	uint64_t son_hareketten_gecen_ns;   /* Hareket ile bu gözlem arası gerçek ham ns */

	/* Gözlem halkası ise: Parça 1 algı paketinin derin kopyası (küçültmesiz) */
	int gozlem_mevcut;
	echo_algi_paketi gozlem;

	/* Hareket halkası ise: El'den gelen ham hareket */
	int hareket_mevcut;
	echo_el_olayi hareket;

	/* Sabit eşiksiz geçmiş eşleştirmeleri (silmesiz, budamasız dinamik dizi) */
	echo_halka_eslesme *eslesmeler;
	size_t eslesme_sayisi;
	size_t eslesme_kapasitesi;

	/* Geriye dönük zenginleştirmeler (silmesiz, sadece eklemeli dinamik dizi) */
	echo_zenginlestirme_kaydi *zenginlestirmeler;
	size_t zenginlestirme_sayisi;
	size_t zenginlestirme_kapasitesi;
} echo_zincir_halkasi;

/* ----------------------------------------------------- canlı deneyim zinciri */

typedef struct echo_deneyim_zinciri {
	uint64_t zincir_no;                 /* 1'den başlayan zincir numarası */
	echo_akis_modu akis_modu;
	char baslangic_notu[128];

	echo_zaman baslangic_zamani;        /* İlk halkanın Makine + İnsan zamanı */
	echo_zaman son_guncelleme_zamani;   /* Son halkanın Makine + İnsan zamanı */

	/* Aynı başlangıç sahnesinden dallanan zincirde önceki gerçek başlangıç halkasına salt-okunur bağ */
	int baslangic_baglam_halka_var;
	size_t baslangic_baglam_zincir_indisi;
	size_t baslangic_baglam_halka_indisi;

	echo_zincir_halkasi *halkalar;      /* Kronolojik zaman çizgisi (budamasız) */
	size_t halka_sayisi;
	size_t halka_kapasitesi;

	size_t gozlem_sayisi;
	size_t hareket_sayisi;
	size_t toplam_zenginlestirme;
} echo_deneyim_zinciri;

/* --------------------------------------------- silmesiz hatırlama sonuçları */

typedef struct echo_uyanan_zincir {
	size_t zincir_indisi;
	uint64_t zincir_no;
	size_t en_yakin_halka_indisi;
	uint64_t en_yakin_halka_no;
	echo_zaman en_yakin_halka_zamani;

	echo_yakinlik_olcusu genel_sahne_olcusu;
	int parca_ortusmesi_var;
	echo_yakinlik_olcusu en_yakin_parca_olcusu;

	int hareket_ortusmesi_var;
	size_t ortusen_hareket_sayisi;
	echo_el_olayi ortusen_hareket;

	double ham_yakinlik_derecesi;       /* Sıralama ölçütü (kesilmeden korunur) */
	uint64_t zincir_toplam_halka;
	size_t zincir_zenginlestirme_sayisi;
} echo_uyanan_zincir;

typedef struct echo_hatirlama_sonucu {
	echo_zaman sorgu_zamani;
	size_t incelenen_gecmis_zincir;
	size_t incelenen_gecmis_halka;

	/* Yalnızca gerçek içerik/bağlam örtüşmesi gösteren zincirler (yakınlık sırasıyla) */
	echo_uyanan_zincir *uyananlar;
	size_t uyanan_sayisi;
	size_t uyanan_kapasitesi;
} echo_hatirlama_sonucu;

/* ------------------------------------------- küresel kronolojik zaman çizgisi */

typedef struct echo_zaman_cizgisi_girdisi {
	uint64_t halka_no;
	size_t zincir_indisi;
	size_t halka_indisi;
	echo_halka_turu tur;
	echo_kanal_turu kaynak_kanal;
	echo_zaman zaman;
} echo_zaman_cizgisi_girdisi;

/* ----------------------------------------------------- Parça 2 ana motoru */

/* İleride serbest mod veya üst katman (Parça 3) için açık uçlu olay kancası */
typedef void (*echo_parca2_olay_kancasi_fn)(void *baglam,
					    const echo_zincir_halkasi *son_halka,
					    const echo_hatirlama_sonucu *uyananlar);

typedef struct echo_parca2_motor {
	echo_akis_modu akis_modu;

	/* Canlı zincir ağı (silmesiz, budamasız, dinamik büyüyen) */
	echo_deneyim_zinciri *zincirler;
	size_t zincir_sayisi;
	size_t zincir_kapasitesi;
	size_t aktif_zincir_indisi;
	int aktif_zincir_var;

	/* Tüm akışların Makine zamanı ile hizalanmış küresel zaman çizgisi */
	echo_zaman_cizgisi_girdisi *zaman_cizgisi;
	size_t zaman_cizgisi_sayisi;
	size_t zaman_cizgisi_kapasitesi;

	uint64_t sonraki_halka_no;
	uint64_t sonraki_zincir_no;

	/* Son halka olayı ve son hatırlama durumu */
	int son_halka_var;
	size_t son_zincir_indisi;
	size_t son_halka_indisi;

	echo_hatirlama_sonucu son_hatirlama;

	/* Açık uçlu serbest mod / dinleyici kancası */
	echo_parca2_olay_kancasi_fn olay_kancasi;
	void *olay_kancasi_baglami;
} echo_parca2_motor;

/* ----------------------------------------------------- yaşam döngüsü ve API */

int echo_parca2_baslat(echo_parca2_motor *m, echo_akis_modu akis_modu);
void echo_parca2_yoket(echo_parca2_motor *m);

void echo_parca2_olay_kancasi_tak(echo_parca2_motor *m,
				  echo_parca2_olay_kancasi_fn fn,
				  void *baglam);

/*
 * Yeni bir deneyim zinciri başlatır; önceki tüm zincirler ağda eksiksiz
 * korunur (asla silinmez).
 */
int echo_parca2_yeni_zincir_baslat(echo_parca2_motor *m,
				   const char *baslangic_notu,
				   const echo_zaman *zaman_opsiyonel);

/*
 * İki yapısal içerik arasında Parça 1'in echo_icerik_karsilastir fonksiyonunu
 * doğrudan kullanarak sabit eşiksiz ham yakınlık ölçüsü üretir.
 */
echo_yakinlik_olcusu echo_parca2_icerik_yakinligi(const echo_yapisal_icerik *onceki,
						  const echo_yapisal_icerik *sonraki);

/*
 * İki sahnenin sabit eşik veya sabit süre olmadan Parça 1 yapısal içeriği
 * üzerinden birbirinden ayrılmış farklı sahneler olup olmadığını bildirir
 * (değişen yapısal içerik, korunan ortak yapısal içerikten fazlaysa 1 döner).
 */
int echo_parca2_sahne_baska_baglam_mi(const echo_yapisal_icerik *a,
				      const echo_yapisal_icerik *b);

/*
 * Parça 1'den gelen gerçek algı paketini zaman çizgisine yerleştirir, geçmiş
 * halkalarla sabit eşiksiz içerik eşleştirmesi yapar, Eylem öncesiyle
 * karşılaştırma varsa ilgili geçmiş halkayı geriye dönük zenginleştirir ve
 * Şu an uyanan zincirler listesini günceller.
 */
const echo_zincir_halkasi *echo_parca2_gozlem_ekle(echo_parca2_motor *m,
						   const echo_algi_paketi *paket);

/*
 * El -> Sinaps -> ML kanalından ayrı gelen ham hareket sinyalini kendi
 * Makine zamanı ile zaman çizgisine yerleştirir.
 */
const echo_zincir_halkasi *echo_parca2_el_hareketi_ekle(echo_parca2_motor *m,
							const echo_el_olayi *olay,
							const echo_zaman *zaman_opsiyonel);

/*
 * Dışarıdan verilen bir gözlem paketi ve opsiyonel son hareket için geçmiş
 * zincirler üzerinde silmesiz/unutmasız hatırlama sorgusu çalıştırır.
 */
int echo_parca2_hatirla(const echo_parca2_motor *m,
			const echo_algi_paketi *paket,
			const echo_el_olayi *son_hareket_opsiyonel,
			size_t haric_zincir_indisi,
			int haric_zincir_kullan,
			echo_hatirlama_sonucu *cikti);

void echo_hatirlama_sonucu_yoket(echo_hatirlama_sonucu *sonuc);

/* Son halka olayına salt-okunur erişim */
const echo_zincir_halkasi *echo_parca2_son_halka(const echo_parca2_motor *m);

/* ------------------------------------------- arı Türkçe rapor yazdırıcıları */

void echo_parca2_sure_bicimle(uint64_t sure_ns, char *tampon, size_t boyut);
void echo_parca2_halka_yazdir(const echo_zincir_halkasi *halka, FILE *cikti);
void echo_parca2_uyananlar_yazdir(const echo_hatirlama_sonucu *sonuc, FILE *cikti);
void echo_parca2_durum_yazdir(const echo_parca2_motor *m, FILE *cikti);

/* ----------------------------------------- zorunlu doğrulama: --test-zincir */

typedef struct echo_test_zincir_ayar {
	int32_t ekran_genislik;     /* Göz retina genişliği (varsayılan: 1920) */
	int32_t ekran_yukseklik;    /* Göz retina yüksekliği (varsayılan: 1200) */
	int32_t kare_sayisi;        /* 0 ise kullanıcı Q/Esc/Ctrl+C basana kadar canlı çalışır */
	echo_akis_modu akis_modu;   /* Varsayılan: ECHO_AKIS_STANDART */
	const char *video_yolu;     /* MP4 kayıt dosyası (varsayılan: parca2_test_zincir.mp4) */
	const char *goz_kanal_yolu; /* Göz -> Sinaps -> ML ham piksel kanalı (NULL = standart girdi) */
	const char *el_kanal_yolu;  /* El  -> Sinaps -> ML ayrı ham hareket kanalı (opsiyonel) */
	const char *rapor_yolu;     /* Opsiyonel: özet raporun yazılacağı dosya */
	int pencere_ac;             /* 1 ise ekranda Always-On-Top canlı X11/Cairo penceresi açar */
	int ayrinti_acik;           /* 0 = sade görsel görünüm (varsayılan), 1 = sayısal ayrıntı paneli */
} echo_test_zincir_ayar;

int echo_test_zincir_calistir(const echo_test_zincir_ayar *ayar);

#endif /* ECHO_PARCA2_H */
