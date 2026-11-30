/*
 * main.c — echo Parça 2 komut satırı arayüzü.
 *
 * 0x14 Ekosistemi gerçek biyolojik akış kuralları (echo_parca1.h ile uyumlu):
 *   - Görsel yol  : Göz -> Sinaps -> ML (echo)  [--goz-kanal veya standart girdi]
 *   - Hareket yolu: El  -> Sinaps -> ML (echo)  [--el-kanal, ayrı ham sinyal]
 *   - Tepki yolu  : ML (echo) -> Sinaps -> El
 *   - Serbest mod : --akis serbest (her parçanın kendi başına akış olabildiği
 *                   açık uçlu düzen)
 *
 * Desteklenen çalışma kipleri:
 *   1. Canlı biyolojik doğrulama kipi (--test-zincir):
 *      Göz'ü ve El'i asla bypasslamadan gerçek `goz` piksel akışı ve ayrı
 *      gerçek zamanlı `pthread` El kanalıyla canlı Parça 1 -> Parça 2 zincir
 *      penceresi ve zaman damgalı Türkçe bölüm işaretli MP4 video kaydı.
 *   2. Canlı akış kipi:
 *      Ayrı gerçek zamanlı `pthread` El kuyruğuyla (mikro kilitli, sıfır veri
 *      yarışlı) Göz ve El kanallarını kendi Makine zamanı ile hizalayıp
 *      arı Türkçe raporlar üretir.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca2.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static atomic_int g_durdur = 0;

static void sinyal_yakala(int sig)
{
	(void)sig;
	atomic_store(&g_durdur, 1);
}

static void kisa_uyku_ms(long ms)
{
	struct timespec ts;
	ts.tv_sec = ms / 1000L;
	ts.tv_nsec = (ms % 1000L) * 1000000L;
	nanosleep(&ts, NULL);
}

static void yardim_yaz(const char *prog)
{
	printf("echo Parça 2 (%s) — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı\n\n"
	       "Kullanım:\n"
	       "  %s --test-zincir [--ekran GxY] [--goz-kanal DOSYA] [--el-kanal DOSYA] [seçenekler]\n"
	       "  %s [--ekran GxY] [--goz-kanal DOSYA] [--el-kanal DOSYA] [--akis standart|serbest]\n\n"
	       "Seçenekler:\n"
	       "  --test-zincir            Gerçek Göz/El akışıyla canlı zincir penceresi + MP4 doğrulama kipini açar\n"
	       "  --kare N                 Test kipinde işlenecek gözlem karesi sayısı (0 = Q/Esc/Ctrl+C'ye kadar)\n"
	       "  --video DOSYA.mp4        Test videosu çıkış yolu (varsayılan: parca2_test_zincir.mp4)\n"
	       "  --ayrinti                Canlı pencerede sayısal/teknik ayrıntıları açık başlatır (varsayılan: kapalı)\n"
	       "  --pencere-kapali         Canlı X11 penceresi açmadan yalnızca terminal + video çalıştırır\n"
	       "  --rapor DOSYA            Oturum sonu özet raporunu ayrıca belirtilen dosyaya yazar\n"
	       "  --ekran GxY              Göz retina çözünürlüğü (varsayılan: 1920x1200)\n"
	       "  --goz-kanal DOSYA        Göz -> Sinaps -> ML ham piksel akışı (varsayılan: standart girdi)\n"
	       "  --el-kanal DOSYA         El  -> Sinaps -> ML ayrı gerçek zamanlı ham hareket akışı\n"
	       "  --akis standart|serbest  Akış düzeni (varsayılan: standart)\n"
	       "  --surum                  Sürüm bilgisini gösterir\n"
	       "  -h, --yardim             Bu yardım metnini gösterir\n",
	       ECHO_PARCA2_SURUM, prog, prog);
}

static int ekran_coz(const char *metin, int32_t *g, int32_t *y)
{
	int a = 0;
	int b = 0;

	if (sscanf(metin, "%dx%d", &a, &b) != 2 || a <= 0 || b <= 0) {
		return -1;
	}
	*g = (int32_t)a;
	*y = (int32_t)b;
	return 0;
}

/* ------------------------------------------- hızlı tamponlu satır okuyucu */

typedef struct satir_okuyucu {
	int fd;
	int acik;
	int bitti;
	int veri_geldi;
	char *tampon;
	size_t kapasite;
	size_t bas;
	size_t son;
} satir_okuyucu;

static int okuyucu_hazirla(satir_okuyucu *ok, int fd, size_t kapasite)
{
	memset(ok, 0, sizeof(*ok));
	ok->fd = fd;
	ok->acik = (fd >= 0) ? 1 : 0;
	ok->bitti = (fd >= 0) ? 0 : 1;
	if (fd >= 0) {
		int fl;
		ok->tampon = (char *)malloc(kapasite);
		if (ok->tampon == NULL) {
			return -1;
		}
		ok->kapasite = kapasite;
		fl = fcntl(fd, F_GETFL, 0);
		if (fl >= 0) {
			(void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
		}
	}
	return 0;
}

static void okuyucu_yoket(satir_okuyucu *ok)
{
	free(ok->tampon);
	memset(ok, 0, sizeof(*ok));
}

/* Dönüş: 1 tam satır okundu, 0 henüz yeni satır yok (EAGAIN), -1 kanal EOF gördü */
static int okuyucu_satir_al(satir_okuyucu *ok, char *cikti, size_t boyut)
{
	if (!ok->acik) {
		return -1;
	}

	while (1) {
		size_t mevcut = ok->son - ok->bas;
		if (mevcut > 0) {
			char *nl = (char *)memchr(ok->tampon + ok->bas, '\n', mevcut);
			if (nl != NULL) {
				size_t len = (size_t)(nl - (ok->tampon + ok->bas));
				size_t kopya = (len < boyut - 1u) ? len : (boyut - 1u);
				memcpy(cikti, ok->tampon + ok->bas, kopya);
				cikti[kopya] = '\0';
				ok->bas += len + 1u;
				if (ok->bas == ok->son) {
					ok->bas = 0;
					ok->son = 0;
				}
				ok->veri_geldi = 1;
				return 1;
			}
			if (ok->bitti) {
				size_t kopya = (mevcut < boyut - 1u) ? mevcut : (boyut - 1u);
				memcpy(cikti, ok->tampon + ok->bas, kopya);
				cikti[kopya] = '\0';
				ok->bas = 0;
				ok->son = 0;
				ok->veri_geldi = 1;
				return 1;
			}
			if (ok->bas > 0) {
				memmove(ok->tampon, ok->tampon + ok->bas, mevcut);
				ok->bas = 0;
				ok->son = mevcut;
			}
			if (ok->son >= ok->kapasite - 1u) {
				size_t kopya = (ok->son < boyut - 1u) ? ok->son : (boyut - 1u);
				memcpy(cikti, ok->tampon, kopya);
				cikti[kopya] = '\0';
				ok->bas = 0;
				ok->son = 0;
				ok->veri_geldi = 1;
				return 1;
			}
		} else if (ok->bitti) {
			return -1;
		}

		{
			ssize_t n = read(ok->fd, ok->tampon + ok->son,
					 ok->kapasite - 1u - ok->son);
			if (n > 0) {
				ok->son += (size_t)n;
				ok->veri_geldi = 1;
				continue;
			}
			if (n == 0) {
				ok->bitti = 1;
				continue;
			}
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
				return 0;
			}
			ok->bitti = 1;
			continue;
		}
	}
}

/* ------------------------------------------- gerçek zamanlı El olay kuyruğu */

typedef struct akis_el_ogesi {
	echo_el_olayi olay;
	echo_zaman zaman;
} akis_el_ogesi;

typedef struct akis_el_kuyrugu {
	pthread_mutex_t kilit;
	akis_el_ogesi *ogeler;
	size_t sayi;
	size_t kapasite;
} akis_el_kuyrugu;

static void akis_el_kuyruk_ekle(akis_el_kuyrugu *k,
				const echo_el_olayi *olay,
				const echo_zaman *zaman)
{
	pthread_mutex_lock(&k->kilit);
	if (k->sayi == k->kapasite) {
		size_t yeni_kap = (k->kapasite == 0) ? 64u : k->kapasite * 2u;
		akis_el_ogesi *yeni = (akis_el_ogesi *)realloc(
			k->ogeler, yeni_kap * sizeof(akis_el_ogesi));
		if (yeni == NULL) {
			pthread_mutex_unlock(&k->kilit);
			return;
		}
		k->ogeler = yeni;
		k->kapasite = yeni_kap;
	}
	k->ogeler[k->sayi].olay = *olay;
	k->ogeler[k->sayi].zaman = *zaman;
	k->sayi++;
	pthread_mutex_unlock(&k->kilit);
}

static size_t akis_el_kuyruk_cek(akis_el_kuyrugu *k, akis_el_ogesi **cikti)
{
	size_t n;

	pthread_mutex_lock(&k->kilit);
	*cikti = k->ogeler;
	n = k->sayi;
	k->ogeler = NULL;
	k->sayi = 0;
	k->kapasite = 0;
	pthread_mutex_unlock(&k->kilit);
	return n;
}

typedef struct el_akis_baglam {
	int el_fd;
	akis_el_kuyrugu *kuyruk;
	atomic_int *goz_bitti;
} el_akis_baglam;

static void *el_akis_is_parcacigi(void *arg)
{
	el_akis_baglam *bg = (el_akis_baglam *)arg;
	satir_okuyucu el_ok;
	char satir[512];

	if (okuyucu_hazirla(&el_ok, bg->el_fd, 4096u) != 0) {
		return NULL;
	}

	while (!atomic_load(&g_durdur)) {
		int r;
		struct pollfd pfd;
		int pr;

		while ((r = okuyucu_satir_al(&el_ok, satir, sizeof(satir))) == 1) {
			echo_el_olayi el_olay;
			if (echo_el_satir_ayristir(satir, &el_olay) == 1) {
				/* Gerçek zamanlı damgalama: Göz işlemini beklemeden olay anında */
				echo_zaman el_zamani = echo_zaman_simdi();
				akis_el_kuyruk_ekle(bg->kuyruk, &el_olay, &el_zamani);
			}
		}

		if (r < 0) {
			if (el_ok.veri_geldi || atomic_load(bg->goz_bitti)) {
				break;
			}
			el_ok.bitti = 0;
			kisa_uyku_ms(10);
			continue;
		}

		if (atomic_load(bg->goz_bitti) && el_ok.bitti) {
			break;
		}

		pfd.fd = el_ok.fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = poll(&pfd, 1, 20);
		if (pr < 0) {
			if (errno == EINTR) continue;
			break;
		}
		if (pr == 0 && atomic_load(bg->goz_bitti)) {
			break;
		}
		if (pr > 0 && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) &&
		    !(pfd.revents & POLLIN)) {
			if (el_ok.veri_geldi || atomic_load(bg->goz_bitti)) {
				break;
			}
			kisa_uyku_ms(10);
		}
	}

	okuyucu_yoket(&el_ok);
	return NULL;
}

static void akis_el_kuyrugunu_isle(akis_el_kuyrugu *kuyruk,
				   echo_parca1_motor *p1,
				   echo_parca2_motor *p2)
{
	akis_el_ogesi *dizi = NULL;
	size_t n = akis_el_kuyruk_cek(kuyruk, &dizi);
	size_t i;

	for (i = 0; i < n; i++) {
		if (dizi[i].olay.tur != ECHO_EL_BTN_UP &&
		    dizi[i].olay.tur != ECHO_EL_KEY_UP) {
			(void)echo_parca1_el_olayi_isle(p1, &dizi[i].olay, &dizi[i].zaman);
		}
		if (echo_parca2_el_hareketi_ekle(p2, &dizi[i].olay, &dizi[i].zaman) != NULL) {
			echo_parca2_durum_yazdir(p2, stdout);
			fflush(stdout);
		}
	}
	free(dizi);
}

static int akis_kipi_calistir(int32_t genislik, int32_t yukseklik,
			      echo_akis_modu akis_modu,
			      const char *goz_yolu, const char *el_yolu)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	satir_okuyucu goz_ok;
	int goz_fd = STDIN_FILENO;
	int el_fd = -1;
	int goz_acildi = 0;
	char satir[512];
	uint64_t biriken_piksel = 0;
	akis_el_kuyrugu el_kuyruk;
	pthread_t el_ip;
	int el_ip_basladi = 0;
	atomic_int goz_bitti = 0;
	el_akis_baglam el_bg;
	struct sigaction sa;

	memset(&el_kuyruk, 0, sizeof(el_kuyruk));
	atomic_store(&g_durdur, 0);

	if (echo_parca1_baslat(&p1, genislik, yukseklik, akis_modu) != 0) {
		fprintf(stderr, "echo Parça 2: Parça 1 motoru başlatılamadı\n");
		return 1;
	}
	if (echo_parca2_baslat(&p2, akis_modu) != 0) {
		fprintf(stderr, "echo Parça 2: Parça 2 motoru başlatılamadı\n");
		echo_parca1_yoket(&p1);
		return 1;
	}
	if (pthread_mutex_init(&el_kuyruk.kilit, NULL) != 0) {
		fprintf(stderr, "echo Parça 2: El kuyruğu kilidi başlatılamadı\n");
		echo_parca2_yoket(&p2);
		echo_parca1_yoket(&p1);
		return 1;
	}

	if (goz_yolu != NULL) {
		goz_fd = open(goz_yolu, O_RDONLY | O_NONBLOCK);
		if (goz_fd < 0) {
			fprintf(stderr, "echo Parça 2: Göz kanalı açılamadı (%s): %s\n",
				goz_yolu, strerror(errno));
			pthread_mutex_destroy(&el_kuyruk.kilit);
			echo_parca2_yoket(&p2);
			echo_parca1_yoket(&p1);
			return 1;
		}
		goz_acildi = 1;
	} else if (isatty(STDIN_FILENO)) {
		fprintf(stderr,
			"echo Parça 2: Göz kanalı bağlı değil (göz atlanarak akış başlatılmaz).\n"
			"Gerçek Göz akışını --goz-kanal veya boru ile bağlayın:\n"
			"  ./goz -s 1 -i | ./echo-parca2 --ekran 1920x1200 --el-kanal /yol/el.fifo\n");
		pthread_mutex_destroy(&el_kuyruk.kilit);
		echo_parca2_yoket(&p2);
		echo_parca1_yoket(&p1);
		return 1;
	}

	if (el_yolu != NULL) {
		el_fd = open(el_yolu, O_RDONLY | O_NONBLOCK);
		if (el_fd < 0) {
			fprintf(stderr, "echo Parça 2: El kanalı açılamadı (%s): %s\n",
				el_yolu, strerror(errno));
			if (goz_acildi) close(goz_fd);
			pthread_mutex_destroy(&el_kuyruk.kilit);
			echo_parca2_yoket(&p2);
			echo_parca1_yoket(&p1);
			return 1;
		}
	}

	if (okuyucu_hazirla(&goz_ok, goz_fd, 65536u) != 0) {
		fprintf(stderr, "echo Parça 2: Göz okuyucu belleği ayrılamadı\n");
		if (el_fd >= 0) close(el_fd);
		if (goz_acildi) close(goz_fd);
		pthread_mutex_destroy(&el_kuyruk.kilit);
		echo_parca2_yoket(&p2);
		echo_parca1_yoket(&p1);
		return 1;
	}

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = sinyal_yakala;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	/* El kanalı varsa ayrı gerçek zamanlı iş parçacığında başlat */
	if (el_fd >= 0) {
		memset(&el_bg, 0, sizeof(el_bg));
		el_bg.el_fd = el_fd;
		el_bg.kuyruk = &el_kuyruk;
		el_bg.goz_bitti = &goz_bitti;
		if (pthread_create(&el_ip, NULL, el_akis_is_parcacigi, &el_bg) == 0) {
			el_ip_basladi = 1;
		}
	}

	while (!atomic_load(&g_durdur)) {
		int r;
		int kare_tetikle = 0;

		akis_el_kuyrugunu_isle(&el_kuyruk, &p1, &p2);

		while ((r = okuyucu_satir_al(&goz_ok, satir, sizeof(satir))) == 1) {
			echo_goz_olayi goz_olay;
			int gr = echo_goz_satir_ayristir(satir, &goz_olay);
			if (gr == 1) {
				if (echo_parca1_goz_piksel_isle(&p1, &goz_olay) == 0) {
					biriken_piksel++;
				}
			} else if (gr == 0 && biriken_piksel > 0) {
				kare_tetikle = 1;
				break;
			}
		}

		if (r < 0) {
			if (biriken_piksel > 0) {
				kare_tetikle = 1;
			} else if (goz_ok.veri_geldi || !goz_acildi) {
				break;
			} else {
				goz_ok.bitti = 0;
				kisa_uyku_ms(10);
			}
		} else if (r == 0 && biriken_piksel > 0) {
			struct pollfd gpfd;
			gpfd.fd = goz_ok.fd;
			gpfd.events = POLLIN;
			gpfd.revents = 0;
			if (poll(&gpfd, 1, 5) == 0) {
				kare_tetikle = 1;
			}
		}

		if (kare_tetikle) {
			echo_zaman gz;
			const echo_algi_paketi *pkt;

			akis_el_kuyrugunu_isle(&el_kuyruk, &p1, &p2);
			gz = echo_zaman_simdi();
			pkt = echo_parca1_aktif_kareyi_degerlendir(&p1, &gz);
			if (pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL) {
				echo_parca2_durum_yazdir(&p2, stdout);
				fflush(stdout);
			}
			biriken_piksel = 0;
			if (r < 0 && goz_ok.bitti) {
				break;
			}
			continue;
		}

		{
			struct pollfd pfd;
			int pr;
			pfd.fd = goz_ok.fd;
			pfd.events = POLLIN;
			pfd.revents = 0;
			pr = poll(&pfd, 1, 20);
			if (pr < 0) {
				if (errno == EINTR) continue;
				break;
			}
			if (pr > 0 && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) &&
			    !(pfd.revents & POLLIN)) {
				if (goz_ok.veri_geldi || !goz_acildi) {
					break;
				}
				kisa_uyku_ms(10);
			}
		}
	}

	atomic_store(&goz_bitti, 1);
	if (el_ip_basladi) {
		(void)pthread_join(el_ip, NULL);
	}
	akis_el_kuyrugunu_isle(&el_kuyruk, &p1, &p2);

	if (biriken_piksel > 0) {
		echo_zaman gz = echo_zaman_simdi();
		const echo_algi_paketi *pkt = echo_parca1_aktif_kareyi_degerlendir(&p1, &gz);
		if (pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL) {
			echo_parca2_durum_yazdir(&p2, stdout);
			fflush(stdout);
		}
	}

	okuyucu_yoket(&goz_ok);
	if (el_fd >= 0) close(el_fd);
	if (goz_acildi) close(goz_fd);
	pthread_mutex_destroy(&el_kuyruk.kilit);
	free(el_kuyruk.ogeler);
	echo_parca2_yoket(&p2);
	echo_parca1_yoket(&p1);
	return 0;
}

int main(int argc, char **argv)
{
	int test_zincir = 0;
	echo_test_zincir_ayar test_ayar;
	int32_t ekran_g = 1920;
	int32_t ekran_y = 1200;
	echo_akis_modu akis_modu = ECHO_AKIS_STANDART;
	const char *goz_yolu = NULL;
	const char *el_yolu = NULL;
	int i;

	memset(&test_ayar, 0, sizeof(test_ayar));
	test_ayar.ekran_genislik = ekran_g;
	test_ayar.ekran_yukseklik = ekran_y;
	test_ayar.kare_sayisi = 0;
	test_ayar.akis_modu = ECHO_AKIS_STANDART;
	test_ayar.video_yolu = "parca2_test_zincir.mp4";
	test_ayar.goz_kanal_yolu = NULL;
	test_ayar.el_kanal_yolu = NULL;
	test_ayar.rapor_yolu = NULL;
	test_ayar.pencere_ac = 1;
	test_ayar.ayrinti_acik = 0;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--test-zincir") == 0) {
			test_zincir = 1;
		} else if (strcmp(argv[i], "--ayrinti") == 0) {
			test_ayar.ayrinti_acik = 1;
		} else if (strcmp(argv[i], "--kare") == 0 && i + 1 < argc) {
			test_ayar.kare_sayisi = (int32_t)strtol(argv[++i], NULL, 10);
			if (test_ayar.kare_sayisi < 0) {
				fprintf(stderr, "echo Parça 2: geçersiz --kare değeri\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--video") == 0 && i + 1 < argc) {
			test_ayar.video_yolu = argv[++i];
		} else if (strcmp(argv[i], "--pencere-kapali") == 0) {
			test_ayar.pencere_ac = 0;
		} else if (strcmp(argv[i], "--ekran") == 0 && i + 1 < argc) {
			if (ekran_coz(argv[++i], &ekran_g, &ekran_y) != 0) {
				fprintf(stderr, "echo Parça 2: geçersiz --ekran biçimi (GxY bekleniyor)\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--goz-kanal") == 0 && i + 1 < argc) {
			goz_yolu = argv[++i];
		} else if (strcmp(argv[i], "--el-kanal") == 0 && i + 1 < argc) {
			el_yolu = argv[++i];
		} else if (strcmp(argv[i], "--akis") == 0 && i + 1 < argc) {
			const char *m = argv[++i];
			if (strcmp(m, "standart") == 0) {
				akis_modu = ECHO_AKIS_STANDART;
			} else if (strcmp(m, "serbest") == 0) {
				akis_modu = ECHO_AKIS_SERBEST;
			} else {
				fprintf(stderr, "echo Parça 2: geçersiz --akis değeri (standart veya serbest)\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--rapor") == 0 && i + 1 < argc) {
			test_ayar.rapor_yolu = argv[++i];
		} else if (strcmp(argv[i], "--surum") == 0) {
			printf("echo Parça 2 %s (Parça 1 %s üzerinde)\n",
			       ECHO_PARCA2_SURUM, ECHO_PARCA1_SURUM);
			return 0;
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--yardim") == 0) {
			yardim_yaz(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "echo Parça 2: bilinmeyen seçenek: %s\n", argv[i]);
			yardim_yaz(argv[0]);
			return 2;
		}
	}

	if (test_zincir) {
		test_ayar.ekran_genislik = ekran_g;
		test_ayar.ekran_yukseklik = ekran_y;
		test_ayar.akis_modu = akis_modu;
		test_ayar.goz_kanal_yolu = goz_yolu;
		test_ayar.el_kanal_yolu = el_yolu;
		return echo_test_zincir_calistir(&test_ayar) == 0 ? 0 : 1;
	}

	return akis_kipi_calistir(ekran_g, ekran_y, akis_modu, goz_yolu, el_yolu);
}
