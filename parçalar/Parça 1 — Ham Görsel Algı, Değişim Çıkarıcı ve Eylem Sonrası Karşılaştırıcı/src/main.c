/*
 * main.c — echo Parça 1 komut satırı arayüzü.
 *
 * Desteklenen çalışma kipleri:
 *   1. Standart veya serbest akış kipi:
 *      - Göz ham ekran sinyali (--goz-kanal veya stdin): "[X, Y, R, G, B]"
 *      - El  ham hareket sinyali (--el-kanal): "MOVE_ABS/MOVE_REL/BTN_* /KEY_*"
 *      İki ham sinyal yolda birleştirilmeden ayrı gelir; yalnızca ML (Parça 1)
 *      bir araya getirip değerlendirir.
 *   2. Zorunlu doğrulama kipi (--test-bolge):
 *      Gerçek 1920x1200 ekranda kare gözlem bölgesi ve zaman damgalı MP4 video.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca1.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t g_durdur = 0;

static void sinyal_yakala(int sig)
{
	(void)sig;
	g_durdur = 1;
}

static void yardim_yaz(const char *prog)
{
	printf("echo Parça 1 (%s) — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı\n\n"
	       "Kullanım:\n"
	       "  %s --test-bolge [seçenekler]\n"
	       "  %s [--ekran GxY] [--goz-kanal DOSYA] [--el-kanal DOSYA] [--akis standart|serbest]\n\n"
	       "Seçenekler:\n"
	       "  --test-bolge             Gerçek ekranda kare gözlem bölgesi doğrulama kipini açar\n"
	       "  --bolge X,Y,KENAR        Kare gözlem bölgesini elle belirler (verilmezse rastgele)\n"
	       "  --kenar PX               Rastgele kare gözlem bölgesinin kenar uzunluğu (varsayılan: 320)\n"
	       "  --kare N                 Test kipinde yakalanacak kare sayısı (0 = Ctrl+C'ye kadar)\n"
	       "  --video DOSYA.mp4        Test videosu çıkış yolu (varsayılan: parca1_test_bolge.mp4)\n"
	       "  --pencere-kapali         Canlı X11 penceresi açmadan yalnızca terminal + video çalıştırır\n"
	       "  --ekran GxY              Akış kipinde ekran çözünürlüğü (varsayılan: 1920x1200)\n"
	       "  --goz-kanal DOSYA        Göz -> Sinaps -> ML ham piksel akışı (varsayılan: stdin)\n"
	       "  --el-kanal DOSYA         El  -> Sinaps -> ML ham hareket akışı (ayrı kanal)\n"
	       "  --akis standart|serbest  Akış düzeni (varsayılan: standart)\n"
	       "  --surum                  Sürüm bilgisini gösterir\n"
	       "  -h, --yardim             Bu yardım metnini gösterir\n",
	       ECHO_PARCA1_SURUM, prog, prog);
}

static int bolge_coz(const char *metin, int32_t *x, int32_t *y, int32_t *kenar)
{
	int a = 0;
	int b = 0;
	int c = 0;
	if (sscanf(metin, "%d,%d,%d", &a, &b, &c) != 3 || c <= 0) {
		return -1;
	}
	*x = (int32_t)a;
	*y = (int32_t)b;
	*kenar = (int32_t)c;
	return 0;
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

static int akis_kipi_calistir(int32_t genislik, int32_t yukseklik,
			      echo_akis_modu akis_modu,
			      const char *goz_yolu, const char *el_yolu)
{
	echo_parca1_motor motor;
	FILE *goz_dosya = stdin;
	FILE *el_dosya = NULL;
	char satir[512];
	int goz_acildi = 0;
	uint64_t biriken_piksel = 0;
	struct sigaction sa;

	if (echo_parca1_baslat(&motor, genislik, yukseklik, akis_modu) != 0) {
		fprintf(stderr, "echo: Parça 1 motoru başlatılamadı\n");
		return 1;
	}

	if (goz_yolu != NULL) {
		goz_dosya = fopen(goz_yolu, "r");
		if (goz_dosya == NULL) {
			fprintf(stderr, "echo: Göz kanalı açılamadı (%s): %s\n",
				goz_yolu, strerror(errno));
			echo_parca1_yoket(&motor);
			return 1;
		}
		goz_acildi = 1;
	}

	if (el_yolu != NULL) {
		el_dosya = fopen(el_yolu, "r");
		if (el_dosya == NULL) {
			fprintf(stderr, "echo: El kanalı açılamadı (%s): %s\n",
				el_yolu, strerror(errno));
			if (goz_acildi) fclose(goz_dosya);
			echo_parca1_yoket(&motor);
			return 1;
		}
	}

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = sinyal_yakala;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	while (!g_durdur) {
		int veri_geldi = 0;

		if (el_dosya != NULL && fgets(satir, sizeof(satir), el_dosya) != NULL) {
			echo_el_olayi el_olay;
			veri_geldi = 1;
			if (echo_el_satir_ayristir(satir, &el_olay) == 1) {
				(void)echo_parca1_el_olayi_isle(&motor, &el_olay, NULL);
			}
		}

		if (fgets(satir, sizeof(satir), goz_dosya) != NULL) {
			echo_goz_olayi goz_olay;
			int r = echo_goz_satir_ayristir(satir, &goz_olay);
			veri_geldi = 1;
			if (r == 1) {
				if (echo_parca1_goz_piksel_isle(&motor, &goz_olay) == 0) {
					biriken_piksel++;
				}
			} else if (r == 0 && biriken_piksel > 0) {
				/* Boş satır kare sınırını bildirir */
				const echo_algi_paketi *p =
					echo_parca1_aktif_kareyi_degerlendir(&motor, NULL);
				if (p != NULL) {
					echo_algi_paketi_yazdir(p, stdout);
					fflush(stdout);
				}
				biriken_piksel = 0;
			}
		} else if (!veri_geldi) {
			break;
		}
	}

	if (biriken_piksel > 0) {
		const echo_algi_paketi *p =
			echo_parca1_aktif_kareyi_degerlendir(&motor, NULL);
		if (p != NULL) {
			echo_algi_paketi_yazdir(p, stdout);
			fflush(stdout);
		}
	}

	if (el_dosya != NULL) fclose(el_dosya);
	if (goz_acildi) fclose(goz_dosya);
	echo_parca1_yoket(&motor);
	return 0;
}

int main(int argc, char **argv)
{
	int test_bolge = 0;
	echo_test_bolge_ayar test_ayar;
	int32_t ekran_g = 1920;
	int32_t ekran_y = 1200;
	echo_akis_modu akis_modu = ECHO_AKIS_STANDART;
	const char *goz_yolu = NULL;
	const char *el_yolu = NULL;
	int i;

	memset(&test_ayar, 0, sizeof(test_ayar));
	test_ayar.rastgele_konum = 1;
	test_ayar.kenar = 320;
	test_ayar.kare_sayisi = 0;
	test_ayar.video_yolu = "parca1_test_bolge.mp4";
	test_ayar.el_kanal_yolu = NULL;
	test_ayar.pencere_ac = 1;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--test-bolge") == 0) {
			test_bolge = 1;
		} else if (strcmp(argv[i], "--bolge") == 0 && i + 1 < argc) {
			if (bolge_coz(argv[++i], &test_ayar.x, &test_ayar.y, &test_ayar.kenar) != 0) {
				fprintf(stderr, "echo: geçersiz --bolge biçimi (X,Y,KENAR bekleniyor)\n");
				return 2;
			}
			test_ayar.rastgele_konum = 0;
		} else if (strcmp(argv[i], "--kenar") == 0 && i + 1 < argc) {
			test_ayar.kenar = (int32_t)strtol(argv[++i], NULL, 10);
			if (test_ayar.kenar <= 0) {
				fprintf(stderr, "echo: geçersiz --kenar değeri\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--kare") == 0 && i + 1 < argc) {
			test_ayar.kare_sayisi = (int32_t)strtol(argv[++i], NULL, 10);
			if (test_ayar.kare_sayisi < 0) {
				fprintf(stderr, "echo: geçersiz --kare değeri\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--video") == 0 && i + 1 < argc) {
			test_ayar.video_yolu = argv[++i];
		} else if (strcmp(argv[i], "--pencere-kapali") == 0) {
			test_ayar.pencere_ac = 0;
		} else if (strcmp(argv[i], "--ekran") == 0 && i + 1 < argc) {
			if (ekran_coz(argv[++i], &ekran_g, &ekran_y) != 0) {
				fprintf(stderr, "echo: geçersiz --ekran biçimi (GxY bekleniyor)\n");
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
				fprintf(stderr, "echo: geçersiz --akis değeri (standart veya serbest)\n");
				return 2;
			}
		} else if (strcmp(argv[i], "--surum") == 0) {
			printf("echo Parça 1 %s\n", ECHO_PARCA1_SURUM);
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

	if (test_bolge) {
		test_ayar.el_kanal_yolu = el_yolu;
		return echo_test_bolge_calistir(&test_ayar) == 0 ? 0 : 1;
	}

	return akis_kipi_calistir(ekran_g, ekran_y, akis_modu, goz_yolu, el_yolu);
}
