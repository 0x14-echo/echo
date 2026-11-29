/*
 * echo_zaman.c — İkili zaman katmanı (Makine zamanı + İnsan zamanı).
 *
 * Z'li ISO zaman biçimi kesinlikle kullanılmaz.
 * Makine zamanı: nanosaniye hassasiyetli dahili damga.
 * İnsan zamanı : yerel Türkçe saat ve tarih (ör. "12:37 AM - 30 Kasım 2026").
 */
#include "echo_parca1.h"

#include <stdio.h>
#include <time.h>

static const char *TURKCE_AYLAR[12] = {
	"Ocak",
	"Şubat",
	"Mart",
	"Nisan",
	"Mayıs",
	"Haziran",
	"Temmuz",
	"Ağustos",
	"Eylül",
	"Ekim",
	"Kasım",
	"Aralık"
};

void echo_zaman_insan_bicimle(uint64_t makine_ns, char *tampon, size_t boyut)
{
	time_t saniye;
	struct tm yerel;
	int saat24;
	int saat12;
	const char *donem;
	int ay_indis;

	if (tampon == NULL || boyut == 0) {
		return;
	}

	saniye = (time_t)(makine_ns / 1000000000ULL);
	if (localtime_r(&saniye, &yerel) == NULL) {
		snprintf(tampon, boyut, "Bilinmeyen zaman");
		return;
	}

	saat24 = yerel.tm_hour;
	donem = (saat24 >= 12) ? "PM" : "AM";
	saat12 = saat24 % 12;
	if (saat12 == 0) {
		saat12 = 12;
	}
	ay_indis = yerel.tm_mon;
	if (ay_indis < 0 || ay_indis > 11) {
		ay_indis = 0;
	}

	snprintf(tampon, boyut, "%02d:%02d %s - %d %s %d",
		 saat12, yerel.tm_min, donem,
		 yerel.tm_mday, TURKCE_AYLAR[ay_indis], yerel.tm_year + 1900);
}

echo_zaman echo_zaman_simdi(void)
{
	echo_zaman z;
	struct timespec gercek;
	struct timespec tekduze;

	if (clock_gettime(CLOCK_REALTIME, &gercek) == 0) {
		z.makine_ns = (uint64_t)gercek.tv_sec * 1000000000ULL +
			      (uint64_t)gercek.tv_nsec;
	} else {
		z.makine_ns = 0;
	}

	if (clock_gettime(CLOCK_MONOTONIC, &tekduze) == 0) {
		z.tekduze_ns = (uint64_t)tekduze.tv_sec * 1000000000ULL +
			       (uint64_t)tekduze.tv_nsec;
	} else {
		z.tekduze_ns = 0;
	}

	echo_zaman_insan_bicimle(z.makine_ns, z.insan_zamani, sizeof(z.insan_zamani));
	return z;
}
