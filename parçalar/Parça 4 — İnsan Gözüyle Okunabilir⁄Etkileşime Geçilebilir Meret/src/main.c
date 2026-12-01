/*
 * main.c — echo Birleşik Motoru komut satırı girişi (Parça 1 + 2 + 3 + 4).
 *
 * 0x14 Ekosistemi gerçek biyolojik akış kuralları:
 *   - Görsel + karar yolu : Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> Sinaps -> El
 *   - Ham hareket yolu    : El  -> Sinaps -> Parça 2 (yolda birleştirilmeden ayrı ham sinyal)
 *   - Canlı Sinaps yolu   : --sinaps-kanal (Sinaps'ın gerçek BTSP motor dürtüleri; /dev/null yok)
 *   - Masaüstü koruması   : KWin kompozitörünü bozmaz, --ayna-koruma ile kendi penceresini
 *                           ayna döngüsünden izole eder, tehlikeli OS kısayol tuşlarını ve
 *                           görev çubuğu şeridini donanım El çıkışında engeller.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca4.h"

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

static atomic_int g_p4_durdur = 0;

static void p4_sinyal_yakala(int sig)
{
	(void)sig;
	atomic_store(&g_p4_durdur, 1);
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
	printf("echo (%s) — Birleşik Biyolojik Motor (Parça 1 + 2 + 3 + 4, saf native C)\n\n"
	       "Kullanım:\n"
	       "  %s [--ekran GxY] [--goz-kanal DOSYA] [--sinaps-kanal DOSYA] [--el-kanal DOSYA] [--tepki-kanal DOSYA]\n\n"
	       "Seçenekler:\n"
	       "  --ekran GxY               Göz retina çözünürlüğü (varsayılan: 1920x1200)\n"
	       "  --pencere GxY             Native pencere boyutu (varsayılan: 1600x960)\n"
	       "  --kayit-dizin DIZIN       Dal MP4 ve bölüm dosyaları dizini (varsayılan: kayitlar)\n"
	       "  --goz-kanal DOSYA         Göz -> Parça 1 ham piksel akışı (varsayılan: stdin)\n"
	       "  --sinaps-kanal DOSYA      Sinaps gerçek BTSP dürtü kanalı\n"
	       "  --el-kanal DOSYA          El -> Sinaps -> Parça 2 ayrı ham hareket geri beslemesi\n"
	       "  --tepki-kanal DOSYA       Parça 3 -> Sinaps -> El gerçek motor çıkış yolu\n"
	       "  --el-aktif                El donanım çıkışını açılışta hemen etkinleştirir\n"
	       "  --ayna-koruma             Kendi pencere alanını Göz ayna döngüsünden yalıtır\n"
	       "  --salt-gozlem             El sürücüsüne komut yazmadan yalnızca gözlem izler\n"
	       "  --otomatik-dallan-kapali  Kopuş anında sistemin kendiliğinden dal açmasını kapatır\n"
	       "  --pencere-kayit DOSYA     Native izleyici penceresini doğrudan MP4 kaydeder\n"
	       "  --penceresiz              Pencere açmadan yalnızca motor akışını yürütür\n"
	       "  --akis standart|serbest   Akış düzeni (varsayılan: standart)\n"
	       "  --rapor DOSYA             Oturum sonu arı Türkçe özet rapor dosyası\n"
	       "  --surum                   Sürüm bilgisini gösterir\n"
	       "  -h, --yardim              Bu yardım metnini gösterir\n",
	       ECHO_PARCA4_SURUM, prog);
}

static int ekran_coz(const char *metin, int32_t *g, int32_t *y)
{
	int a = 0;
	int b = 0;
	if (sscanf(metin, "%dx%d", &a, &b) != 2 || a <= 0 || b <= 0) return -1;
	*g = (int32_t)a;
	*y = (int32_t)b;
	return 0;
}

/* ------------------------------------------- tamponlu satır okuyucu */

typedef struct p4_okuyucu {
	int fd;
	int acik;
	int bitti;
	int veri_geldi;
	char *tampon;
	size_t kapasite;
	size_t bas;
	size_t son;
} p4_okuyucu;

static int p4_okuyucu_hazirla(p4_okuyucu *ok, int fd, size_t kap)
{
	memset(ok, 0, sizeof(*ok));
	ok->fd = fd;
	ok->acik = (fd >= 0) ? 1 : 0;
	ok->bitti = (fd >= 0) ? 0 : 1;
	if (fd >= 0) {
		int fl;
		ok->tampon = (char *)malloc(kap);
		if (ok->tampon == NULL) return -1;
		ok->kapasite = kap;
		fl = fcntl(fd, F_GETFL, 0);
		if (fl >= 0) (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
	}
	return 0;
}

static void p4_okuyucu_yoket(p4_okuyucu *ok)
{
	free(ok->tampon);
	memset(ok, 0, sizeof(*ok));
}

static int p4_okuyucu_satir_al(p4_okuyucu *ok, char *cikti, size_t boyut)
{
	if (!ok->acik) return -1;
	while (1) {
		size_t mevcut = ok->son - ok->bas;
		if (mevcut > 0u) {
			char *nl = (char *)memchr(ok->tampon + ok->bas, '\n', mevcut);
			if (nl != NULL) {
				size_t len = (size_t)(nl - (ok->tampon + ok->bas));
				size_t kopya = (len < boyut - 1u) ? len : (boyut - 1u);
				memcpy(cikti, ok->tampon + ok->bas, kopya);
				cikti[kopya] = '\0';
				ok->bas += len + 1u;
				if (ok->bas == ok->son) { ok->bas = 0u; ok->son = 0u; }
				ok->veri_geldi = 1;
				return 1;
			}
			if (ok->bitti) {
				size_t kopya = (mevcut < boyut - 1u) ? mevcut : (boyut - 1u);
				memcpy(cikti, ok->tampon + ok->bas, kopya);
				cikti[kopya] = '\0';
				ok->bas = 0u;
				ok->son = 0u;
				ok->veri_geldi = 1;
				return 1;
			}
			if (ok->bas > 0u) {
				memmove(ok->tampon, ok->tampon + ok->bas, mevcut);
				ok->bas = 0u;
				ok->son = mevcut;
			}
			if (ok->son >= ok->kapasite - 1u) {
				size_t kopya = (ok->son < boyut - 1u) ? ok->son : (boyut - 1u);
				memcpy(cikti, ok->tampon, kopya);
				cikti[kopya] = '\0';
				ok->bas = 0u;
				ok->son = 0u;
				ok->veri_geldi = 1;
				return 1;
			}
		} else if (ok->bitti) {
			return -1;
		}
		{
			ssize_t n = read(ok->fd, ok->tampon + ok->son, ok->kapasite - 1u - ok->son);
			if (n > 0) { ok->son += (size_t)n; ok->veri_geldi = 1; continue; }
			if (n == 0) { ok->bitti = 1; continue; }
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
			ok->bitti = 1;
			continue;
		}
	}
}

/* ------------------------------------------- Göz, Sinaps ve El iş parçacıkları */

typedef struct goz_kanal_bg {
	int goz_fd;
	int goz_acildi;
	echo_parca4_motor *motor;
	atomic_int *goz_bitti;
} goz_kanal_bg;

static int pencere_icinde_mi(const echo_parca4_motor *m, int32_t x, int32_t y)
{
	int px, py, pw, ph;
	if (!atomic_load(&m->ayna_koruma_etkin)) return 0;
	pw = atomic_load(&m->pencere_w);
	ph = atomic_load(&m->pencere_h);
	if (pw <= 0 || ph <= 0) return 0;
	px = atomic_load(&m->pencere_x);
	py = atomic_load(&m->pencere_y);
	return (x >= px - 8 && x <= px + pw + 8 && y >= py - 36 && y <= py + ph + 8);
}

static void piksel_toplu_bosalt(echo_parca4_motor *m,
				const echo_goz_olayi *toplu,
				size_t sayi)
{
	size_t i;
	if (sayi == 0u) return;
	pthread_mutex_lock(&m->kilit);
	for (i = 0; i < sayi; i++) {
		(void)echo_parca1_goz_piksel_isle(&m->p1, &toplu[i]);
	}
	pthread_mutex_unlock(&m->kilit);
}

static void *goz_kanal_ip(void *arg)
{
	goz_kanal_bg *bg = (goz_kanal_bg *)arg;
	p4_okuyucu ok;
	char satir[512];
	echo_goz_olayi toplu[2048];
	size_t toplu_n = 0u;
	uint64_t biriken_piksel = 0ULL;
	int ilk_kare_alindi = 0;

	if (p4_okuyucu_hazirla(&ok, bg->goz_fd, 262144u) != 0) {
		atomic_store(bg->goz_bitti, 1);
		return NULL;
	}

	while (!atomic_load(&g_p4_durdur)) {
		int r;
		int kare_tetikle = 0;

		while ((r = p4_okuyucu_satir_al(&ok, satir, sizeof(satir))) == 1) {
			echo_goz_olayi goz_olay;
			int gr = echo_goz_satir_ayristir(satir, &goz_olay);
			if (gr == 1) {
				/* Ayna koruması: ilk kareden sonra kendi penceremizdeki piksel kendi kendini tetiklemez */
				if (ilk_kare_alindi &&
				    pencere_icinde_mi(bg->motor, goz_olay.x, goz_olay.y)) {
					continue;
				}
				toplu[toplu_n++] = goz_olay;
				biriken_piksel++;
				if (toplu_n == 2048u) {
					piksel_toplu_bosalt(bg->motor, toplu, toplu_n);
					toplu_n = 0u;
				}
			} else if (gr == 0 && biriken_piksel > 0ULL) {
				kare_tetikle = 1;
				break;
			}
		}

		if (toplu_n > 0u) {
			piksel_toplu_bosalt(bg->motor, toplu, toplu_n);
			toplu_n = 0u;
		}

		if (r < 0) {
			if (biriken_piksel > 0ULL) {
				kare_tetikle = 1;
			} else if (ok.veri_geldi || !bg->goz_acildi) {
				atomic_store(bg->goz_bitti, 1);
				kisa_uyku_ms(40);
				continue;
			} else {
				ok.bitti = 0;
				kisa_uyku_ms(10);
			}
		} else if (r == 0 && biriken_piksel > 0ULL) {
			struct pollfd gpfd;
			gpfd.fd = ok.fd;
			gpfd.events = POLLIN;
			gpfd.revents = 0;
			if (poll(&gpfd, 1, 5) == 0) kare_tetikle = 1;
		}

		if (kare_tetikle) {
			echo_zaman gz = echo_zaman_simdi();
			(void)echo_parca4_kare_isle(bg->motor, NULL, &gz, 1);
			ilk_kare_alindi = 1;
			biriken_piksel = 0ULL;
			continue;
		}

		{
			struct pollfd pfd;
			pfd.fd = ok.fd;
			pfd.events = POLLIN;
			pfd.revents = 0;
			(void)poll(&pfd, 1, 15);
		}
	}

	atomic_store(bg->goz_bitti, 1);
	p4_okuyucu_yoket(&ok);
	return NULL;
}

typedef struct sinyal_kanal_bg {
	int fd;
	int sinaps_kanali; /* 1 = Sinaps dürtü kanalı, 0 = El geri besleme kanalı */
	echo_parca4_motor *motor;
	atomic_int *goz_bitti;
} sinyal_kanal_bg;

static void *sinyal_kanal_ip(void *arg)
{
	sinyal_kanal_bg *bg = (sinyal_kanal_bg *)arg;
	p4_okuyucu ok;
	char satir[512];

	if (p4_okuyucu_hazirla(&ok, bg->fd, 4096u) != 0) return NULL;
	while (!atomic_load(&g_p4_durdur)) {
		int r;
		struct pollfd pfd;
		int pr;

		while ((r = p4_okuyucu_satir_al(&ok, satir, sizeof(satir))) == 1) {
			echo_el_olayi olay;
			if (echo_el_satir_ayristir(satir, &olay) == 1) {
				echo_zaman ez = echo_zaman_simdi();
				if (bg->sinaps_kanali) {
					(void)echo_parca4_sinaps_sinyali_isle(bg->motor, &olay, &ez);
				} else {
					(void)echo_parca4_el_hareketi_isle(bg->motor, &olay, &ez);
				}
			}
		}
		if (r < 0) {
			if (ok.veri_geldi && atomic_load(bg->goz_bitti)) break;
			ok.bitti = 0;
			kisa_uyku_ms(10);
			continue;
		}
		pfd.fd = ok.fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = poll(&pfd, 1, 20);
		if (pr < 0 && errno != EINTR) break;
	}
	p4_okuyucu_yoket(&ok);
	return NULL;
}

/* ------------------------------------------- masaüstü güvenlik kapılı El çıkışı */

typedef struct tepki_hatti {
	int fd;
	echo_parca4_motor *motor;
} tepki_hatti;

static int tehlikeli_tus_kodu_mu(int kod)
{
	/* Esc, Ctrl, Alt, Super/Meta, F1..F12, SysRq, Power asla donanıma basılmaz */
	if (kod == 1 || kod == 29 || kod == 56 || kod == 97 || kod == 99 ||
	    kod == 100 || kod == 116 || kod == 125 || kod == 126) {
		return 1;
	}
	if ((kod >= 59 && kod <= 68) || kod == 87 || kod == 88) {
		return 1;
	}
	return 0;
}

static int el_komut_guvenli_mi(const echo_parca4_motor *m, const char *satir)
{
	int x = 0, y = 0, kod = 0;

	if (sscanf(satir, "KEY_DOWN %d", &kod) == 1 ||
	    sscanf(satir, "KEY_UP %d", &kod) == 1) {
		if (tehlikeli_tus_kodu_mu(kod)) return 0;
	}
	if (sscanf(satir, "MOVE_ABS %d %d", &x, &y) == 2) {
		if (atomic_load(&m->ayna_koruma_etkin)) {
			/* Görev çubuğu şeridi ve kendi pencere dikdörtgeni korunur */
			if (y < 48 || y > m->ekran_yukseklik - 64) return 0;
			if (pencere_icinde_mi(m, x, y)) return 0;
		}
	}
	return 1;
}

static void tepki_hatta_yaz(void *baglam, echo_kanal_turu kanal, const char *satir)
{
	tepki_hatti *th = (tepki_hatti *)baglam;
	char buf[256];
	int n;

	(void)kanal;
	if (th == NULL || th->fd < 0 || satir == NULL || th->motor == NULL) return;
	if (th->motor->salt_gozlem || !atomic_load(&th->motor->el_cikisi_etkin)) return;
	if (!el_komut_guvenli_mi(th->motor, satir)) return;

	n = snprintf(buf, sizeof(buf), "%s\n", satir);
	if (n > 0) {
		ssize_t w = write(th->fd, buf, (size_t)n);
		if (w > 0) {
			th->motor->gonderilen_el_komutu++;
			th->motor->el_son_ns = echo_zaman_simdi().tekduze_ns;
		}
	}
}

/* ------------------------------------------- ana giriş */

int main(int argc, char **argv)
{
	int32_t ekran_g = 1920;
	int32_t ekran_y = 1200;
	int32_t pencere_g = 1600;
	int32_t pencere_y = 960;
	echo_akis_modu akis_modu = ECHO_AKIS_STANDART;
	const char *kayit_dizini = "kayitlar";
	const char *goz_yolu = NULL;
	const char *sinaps_yolu = NULL;
	const char *el_yolu = NULL;
	const char *tepki_yolu = NULL;
	const char *pencere_kayit_yolu = NULL;
	const char *rapor_yolu = NULL;
	int otomatik_dallan = 1;
	int salt_gozlem = 0;
	int el_aktif_basla = 0;
	int ayna_koruma = 0;
	int penceresiz = 0;
	int i;

	echo_parca4_motor motor;
	int goz_fd = STDIN_FILENO;
	int goz_acildi = 0;
	int sinaps_fd = -1;
	int el_fd = -1;
	int tepki_fd = -1;
	tepki_hatti tepki_ctx;
	pthread_t goz_ip, sinaps_ip, el_ip;
	int goz_ip_basladi = 0, sinaps_ip_basladi = 0, el_ip_basladi = 0;
	atomic_int goz_bitti = 0;
	goz_kanal_bg goz_bg;
	sinyal_kanal_bg sinaps_bg, el_bg;
	struct sigaction sa;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--ekran") == 0 && i + 1 < argc) {
			if (ekran_coz(argv[++i], &ekran_g, &ekran_y) != 0) {
				fprintf(stderr, "echo: geçersiz --ekran biçimi (GxY bekleniyor)\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--pencere") == 0 && i + 1 < argc) {
			if (ekran_coz(argv[++i], &pencere_g, &pencere_y) != 0) {
				fprintf(stderr, "echo: geçersiz --pencere biçimi (GxY bekleniyor)\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--kayit-dizin") == 0 && i + 1 < argc) {
			kayit_dizini = argv[++i];
		} else if (strcmp(argv[i], "--goz-kanal") == 0 && i + 1 < argc) {
			goz_yolu = argv[++i];
		} else if (strcmp(argv[i], "--sinaps-kanal") == 0 && i + 1 < argc) {
			sinaps_yolu = argv[++i];
		} else if (strcmp(argv[i], "--el-kanal") == 0 && i + 1 < argc) {
			el_yolu = argv[++i];
		} else if (strcmp(argv[i], "--tepki-kanal") == 0 && i + 1 < argc) {
			tepki_yolu = argv[++i];
		} else if (strcmp(argv[i], "--pencere-kayit") == 0 && i + 1 < argc) {
			pencere_kayit_yolu = argv[++i];
		} else if (strcmp(argv[i], "--rapor") == 0 && i + 1 < argc) {
			rapor_yolu = argv[++i];
		} else if (strcmp(argv[i], "--el-aktif") == 0) {
			el_aktif_basla = 1;
		} else if (strcmp(argv[i], "--ayna-koruma") == 0) {
			ayna_koruma = 1;
		} else if (strcmp(argv[i], "--salt-gozlem") == 0) {
			salt_gozlem = 1;
		} else if (strcmp(argv[i], "--otomatik-dallan-kapali") == 0) {
			otomatik_dallan = 0;
		} else if (strcmp(argv[i], "--penceresiz") == 0) {
			penceresiz = 1;
		} else if (strcmp(argv[i], "--akis") == 0 && i + 1 < argc) {
			const char *m = argv[++i];
			if (strcmp(m, "standart") == 0) akis_modu = ECHO_AKIS_STANDART;
			else if (strcmp(m, "serbest") == 0) akis_modu = ECHO_AKIS_SERBEST;
			else {
				fprintf(stderr, "echo: geçersiz --akis değeri\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--surum") == 0) {
			printf("echo %s (Parça 1 %s + Parça 2 %s + Parça 3 %s + Parça 4 %s — saf native C)\n",
			       ECHO_PARCA4_SURUM, ECHO_PARCA1_SURUM, ECHO_PARCA2_SURUM,
			       ECHO_PARCA3_SURUM, ECHO_PARCA4_SURUM);
			return 0;
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--yardim") == 0) {
			yardim_yaz(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "echo: bilinmeyen seçenek: %s\n", argv[i]);
			yardim_yaz(argv[0]);
			return 2;
		}
	}

	if (goz_yolu != NULL) {
		goz_fd = open(goz_yolu, O_RDONLY | O_NONBLOCK);
		if (goz_fd < 0) {
			fprintf(stderr, "echo: Göz kanalı açılamadı (%s): %s\n", goz_yolu, strerror(errno));
			return 1;
		}
		goz_acildi = 1;
	} else if (isatty(STDIN_FILENO)) {
		fprintf(stderr,
			"echo: Göz kanalı bağlı değil.\n"
			"Tüm motoru (Göz -> Sinaps -> Parça 1..4 -> El) başlatmak için:\n"
			"  ./baslat.sh   veya   make calistir\n");
		return 1;
	}

	if (sinaps_yolu != NULL) {
		sinaps_fd = open(sinaps_yolu, O_RDONLY | O_NONBLOCK);
		if (sinaps_fd < 0) {
			fprintf(stderr, "echo: Sinaps kanalı açılamadı (%s): %s\n", sinaps_yolu, strerror(errno));
			if (goz_acildi) close(goz_fd);
			return 1;
		}
	}

	if (el_yolu != NULL) {
		el_fd = open(el_yolu, O_RDONLY | O_NONBLOCK);
		if (el_fd < 0) {
			fprintf(stderr, "echo: El kanalı açılamadı (%s): %s\n", el_yolu, strerror(errno));
			if (sinaps_fd >= 0) close(sinaps_fd);
			if (goz_acildi) close(goz_fd);
			return 1;
		}
	}

	if (tepki_yolu != NULL && !salt_gozlem) {
		tepki_fd = open(tepki_yolu, O_WRONLY | O_NONBLOCK);
		if (tepki_fd < 0) tepki_fd = open(tepki_yolu, O_RDWR | O_NONBLOCK);
	}

	if (echo_parca4_baslat(&motor, ekran_g, ekran_y, akis_modu, kayit_dizini, 1) != 0) {
		fprintf(stderr, "echo: motor başlatılamadı\n");
		if (tepki_fd >= 0) close(tepki_fd);
		if (el_fd >= 0) close(el_fd);
		if (sinaps_fd >= 0) close(sinaps_fd);
		if (goz_acildi) close(goz_fd);
		return 1;
	}
	motor.otomatik_dallan = otomatik_dallan;
	motor.salt_gozlem = salt_gozlem;
	motor.sinaps_bagli = (sinaps_fd >= 0) ? 1 : 0;
	motor.el_bagli = (tepki_fd >= 0 && !salt_gozlem) ? 1 : 0;
	atomic_store(&motor.el_cikisi_etkin, (motor.el_bagli && el_aktif_basla) ? 1 : 0);
	atomic_store(&motor.ayna_koruma_etkin, ayna_koruma ? 1 : 0);

	if (tepki_fd >= 0) {
		tepki_ctx.fd = tepki_fd;
		tepki_ctx.motor = &motor;
		echo_parca3_tepki_kancasi_tak(&motor.p3, tepki_hatta_yaz, &tepki_ctx);
	}

	atomic_store(&g_p4_durdur, 0);
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = p4_sinyal_yakala;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	memset(&goz_bg, 0, sizeof(goz_bg));
	goz_bg.goz_fd = goz_fd;
	goz_bg.goz_acildi = goz_acildi;
	goz_bg.motor = &motor;
	goz_bg.goz_bitti = &goz_bitti;
	if (pthread_create(&goz_ip, NULL, goz_kanal_ip, &goz_bg) == 0) goz_ip_basladi = 1;

	if (sinaps_fd >= 0) {
		memset(&sinaps_bg, 0, sizeof(sinaps_bg));
		sinaps_bg.fd = sinaps_fd;
		sinaps_bg.sinaps_kanali = 1;
		sinaps_bg.motor = &motor;
		sinaps_bg.goz_bitti = &goz_bitti;
		if (pthread_create(&sinaps_ip, NULL, sinyal_kanal_ip, &sinaps_bg) == 0) {
			sinaps_ip_basladi = 1;
		}
	}

	if (el_fd >= 0) {
		memset(&el_bg, 0, sizeof(el_bg));
		el_bg.fd = el_fd;
		el_bg.sinaps_kanali = 0;
		el_bg.motor = &motor;
		el_bg.goz_bitti = &goz_bitti;
		if (pthread_create(&el_ip, NULL, sinyal_kanal_ip, &el_bg) == 0) el_ip_basladi = 1;
	}

	{
		echo_zaman bas = echo_zaman_simdi();
		fprintf(stdout,
			"echo — Birleşik Biyolojik Motor Başladı\n"
			"  İnsan zamanı : %s\n"
			"  Göz retina   : %dx%d | Pencere: %dx%d\n"
			"  Sinaps hattı : %s\n"
			"  El hattı     : %s\n"
			"  Ayna koruması: %s\n",
			bas.insan_zamani,
			ekran_g, ekran_y, pencere_g, pencere_y,
			motor.sinaps_bagli ? "Bağlı (canlı BTSP dürtü kanalı)" : "Bağlı değil",
			salt_gozlem ? "Salt gözlem"
				    : (motor.el_bagli
					       ? (el_aktif_basla ? "Canlı etkin" : "Hazır (pencereden tek tıkla etkinleşir)")
					       : "Bağlı değil"),
			ayna_koruma ? "Açık (masaüstü ve görev çubuğu korumalı)" : "Kapalı");
		fflush(stdout);
	}

	if (!penceresiz) {
		echo_parca4_pencere_ayar payar;
		memset(&payar, 0, sizeof(payar));
		payar.genislik = pencere_g;
		payar.yukseklik = pencere_y;
		payar.kayit_mp4_yolu = pencere_kayit_yolu;
		payar.durdur_bayragi = &g_p4_durdur;
		(void)echo_parca4_pencere_calistir(&motor, &payar);
		atomic_store(&g_p4_durdur, 1);
	} else {
		while (!atomic_load(&g_p4_durdur) && !atomic_load(&goz_bitti)) {
			kisa_uyku_ms(20);
		}
		atomic_store(&g_p4_durdur, 1);
	}

	if (goz_ip_basladi) (void)pthread_join(goz_ip, NULL);
	if (sinaps_ip_basladi) (void)pthread_join(sinaps_ip, NULL);
	if (el_ip_basladi) (void)pthread_join(el_ip, NULL);

	(void)echo_parca4_tum_videolari_muhurle(&motor);
	echo_parca4_ozet_yazdir(&motor, stdout);
	if (rapor_yolu != NULL) {
		FILE *rf = fopen(rapor_yolu, "w");
		if (rf != NULL) {
			echo_parca4_ozet_yazdir(&motor, rf);
			fclose(rf);
		}
	}

	if (tepki_fd >= 0) close(tepki_fd);
	if (el_fd >= 0) close(el_fd);
	if (sinaps_fd >= 0) close(sinaps_fd);
	if (goz_acildi) close(goz_fd);
	echo_parca4_yoket(&motor);
	return 0;
}
