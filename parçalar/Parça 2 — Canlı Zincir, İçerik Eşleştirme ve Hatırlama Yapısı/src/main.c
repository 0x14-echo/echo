/*
 * main.c — echo Parça 2 komut satırı arayüzü.
 *
 * Desteklenen çalışma kipleri:
 *   1. Canlı gerçek ekran doğrulama kipi (--test-zincir):
 *      Gerçek X11 ekranında MIT-SHM + XFixes + XInput2 (veya --el-kanal) ile
 *      canlı Parça 1 -> Parça 2 zincir akışı, ekranda her zaman üstte canlı
 *      Cairo/X11 penceresi ve zaman damgalı Türkçe bölüm işaretli MP4 video.
 *   2. Canlı akış kipi:
 *      - Göz -> Sinaps -> Parça 1 -> Parça 2 (--goz-kanal veya stdin)
 *      - El  -> Sinaps -> Parça 2 (--el-kanal, yolda birleştirilmeden ayrı)
 *      - Açık uçlu serbest mod (--akis serbest) desteği.
 */
#define _POSIX_C_SOURCE 200809L

#include "echo_parca2.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile sig_atomic_t g_durdur = 0;

static void sinyal_yakala(int sig)
{
	(void)sig;
	g_durdur = 1;
}

static void yardim_yaz(const char *prog)
{
	printf("echo Parça 2 (%s) — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı\n\n"
	       "Kullanım:\n"
	       "  %s --test-zincir [seçenekler]\n"
	       "  %s [--ekran GxY] [--goz-kanal DOSYA] [--el-kanal DOSYA] [--akis standart|serbest]\n\n"
	       "Seçenekler:\n"
	       "  --test-zincir            Gerçek ekranda canlı zincir penceresi + MP4 doğrulama kipini açar\n"
	       "  --canli-senaryo          --test-zincir içinde gerçek X11 etkileşim tahtasıyla canlı senaryoyu oynatır\n"
	       "  --kare N                 Test kipinde yakalanacak kare sayısı (0 = Q/Esc/Ctrl+C'ye kadar)\n"
	       "  --video DOSYA.mp4        Test videosu çıkış yolu (varsayılan: parca2_test_zincir.mp4)\n"
	       "  --pencere-kapali         Canlı X11 penceresi açmadan yalnızca terminal + video çalıştırır\n"
	       "  --rapor DOSYA            Oturum sonu özet raporunu ayrıca belirtilen dosyaya yazar\n"
	       "  --ekran GxY              Akış kipinde ekran çözünürlüğü (varsayılan: 1920x1200)\n"
	       "  --goz-kanal DOSYA        Göz -> Sinaps -> Parça 1 -> Parça 2 ham piksel akışı (varsayılan: stdin)\n"
	       "  --el-kanal DOSYA         El  -> Sinaps -> Parça 2 ayrı ham hareket akışı\n"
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

static int akis_kipi_calistir(int32_t genislik, int32_t yukseklik,
			      echo_akis_modu akis_modu,
			      const char *goz_yolu, const char *el_yolu)
{
	echo_parca1_motor p1;
	echo_parca2_motor p2;
	FILE *goz_dosya = stdin;
	FILE *el_dosya = NULL;
	char satir[512];
	int goz_acildi = 0;
	uint64_t biriken_piksel = 0;
	struct sigaction sa;

	if (echo_parca1_baslat(&p1, genislik, yukseklik, akis_modu) != 0) {
		fprintf(stderr, "echo Parça 2: Parça 1 motoru başlatılamadı\n");
		return 1;
	}
	if (echo_parca2_baslat(&p2, akis_modu) != 0) {
		fprintf(stderr, "echo Parça 2: Parça 2 motoru başlatılamadı\n");
		echo_parca1_yoket(&p1);
		return 1;
	}

	if (goz_yolu != NULL) {
		goz_dosya = fopen(goz_yolu, "r");
		if (goz_dosya == NULL) {
			fprintf(stderr, "echo Parça 2: Göz kanalı açılamadı (%s): %s\n",
				goz_yolu, strerror(errno));
			echo_parca2_yoket(&p2);
			echo_parca1_yoket(&p1);
			return 1;
		}
		goz_acildi = 1;
	}

	if (el_yolu != NULL) {
		el_dosya = fopen(el_yolu, "r");
		if (el_dosya == NULL) {
			fprintf(stderr, "echo Parça 2: El kanalı açılamadı (%s): %s\n",
				el_yolu, strerror(errno));
			if (goz_acildi) fclose(goz_dosya);
			echo_parca2_yoket(&p2);
			echo_parca1_yoket(&p1);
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
				echo_zaman el_zamani = echo_zaman_simdi();
				(void)echo_parca1_el_olayi_isle(&p1, &el_olay, &el_zamani);
				if (echo_parca2_el_hareketi_ekle(&p2, &el_olay, &el_zamani) != NULL) {
					echo_parca2_durum_yazdir(&p2, stdout);
					fflush(stdout);
				}
			}
		}

		if (fgets(satir, sizeof(satir), goz_dosya) != NULL) {
			echo_goz_olayi goz_olay;
			int r = echo_goz_satir_ayristir(satir, &goz_olay);
			veri_geldi = 1;
			if (r == 1) {
				if (echo_parca1_goz_piksel_isle(&p1, &goz_olay) == 0) {
					biriken_piksel++;
				}
			} else if (r == 0 && biriken_piksel > 0) {
				const echo_algi_paketi *pkt =
					echo_parca1_aktif_kareyi_degerlendir(&p1, NULL);
				if (pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL) {
					echo_parca2_durum_yazdir(&p2, stdout);
					fflush(stdout);
				}
				biriken_piksel = 0;
			}
		} else if (!veri_geldi) {
			break;
		}
	}

	if (biriken_piksel > 0) {
		const echo_algi_paketi *pkt =
			echo_parca1_aktif_kareyi_degerlendir(&p1, NULL);
		if (pkt != NULL && echo_parca2_gozlem_ekle(&p2, pkt) != NULL) {
			echo_parca2_durum_yazdir(&p2, stdout);
			fflush(stdout);
		}
	}

	if (el_dosya != NULL) fclose(el_dosya);
	if (goz_acildi) fclose(goz_dosya);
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
	test_ayar.kare_sayisi = 0;
	test_ayar.akis_modu = ECHO_AKIS_STANDART;
	test_ayar.video_yolu = "parca2_test_zincir.mp4";
	test_ayar.el_kanal_yolu = NULL;
	test_ayar.rapor_yolu = NULL;
	test_ayar.pencere_ac = 1;
	test_ayar.canli_senaryo = 0;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--test-zincir") == 0) {
			test_zincir = 1;
		} else if (strcmp(argv[i], "--canli-senaryo") == 0) {
			test_ayar.canli_senaryo = 1;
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
		test_ayar.akis_modu = akis_modu;
		test_ayar.el_kanal_yolu = el_yolu;
		return echo_test_zincir_calistir(&test_ayar) == 0 ? 0 : 1;
	}

	return akis_kipi_calistir(ekran_g, ekran_y, akis_modu, goz_yolu, el_yolu);
}
