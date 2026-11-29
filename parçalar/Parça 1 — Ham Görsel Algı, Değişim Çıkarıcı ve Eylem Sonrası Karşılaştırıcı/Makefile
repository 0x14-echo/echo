# echo Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı
CC      := gcc
CFLAGS  := -std=c11 -O2 -Wall -Wextra -Werror -pedantic -D_POSIX_C_SOURCE=200809L
ASAN_FL := -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer

PKGS    := x11 xext xfixes cairo libavformat libavcodec libswscale libavutil
PKG_CF  := $(shell pkg-config --cflags $(PKGS))
PKG_LD  := $(shell pkg-config --libs $(PKGS)) -lm

CEKIRDEK := src/echo_zaman.c src/echo_protokol.c src/echo_yapi.c src/echo_parca1.c
TUM_C    := src/main.c src/echo_test_bolge.c $(CEKIRDEK)

.PHONY: all asan test clean

all: echo-parca1

echo-parca1: $(TUM_C) src/echo_parca1.h
	$(CC) $(CFLAGS) $(PKG_CF) -o $@ $(TUM_C) $(PKG_LD)

asan: $(TUM_C) src/echo_parca1.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(PKG_CF) -o echo-parca1-asan $(TUM_C) $(PKG_LD)

tests/test_parca1: tests/test_parca1.c $(CEKIRDEK) src/echo_parca1.h
	$(CC) $(CFLAGS) $(ASAN_FL) -o $@ tests/test_parca1.c $(CEKIRDEK) -lm

test: tests/test_parca1
	./tests/test_parca1

clean:
	rm -f echo-parca1 echo-parca1-asan tests/test_parca1 *.o
