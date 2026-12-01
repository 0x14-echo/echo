# echo Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı
CC      := gcc
CFLAGS  := -std=c11 -O2 -Wall -Wextra -Werror -pedantic -pthread -D_POSIX_C_SOURCE=200809L
ASAN_FL := -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer

PKGS    := x11 cairo libavformat libavcodec libswscale libavutil
PKG_CF  := $(shell pkg-config --cflags $(PKGS))
PKG_LD  := $(shell pkg-config --libs $(PKGS)) -lm -pthread

PARCA1_SRC := ../Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı/src
INC_FL     := -I"$(PARCA1_SRC)" -Isrc

PARCA1_CEK := "$(PARCA1_SRC)/echo_zaman.c" \
              "$(PARCA1_SRC)/echo_protokol.c" \
              "$(PARCA1_SRC)/echo_yapi.c" \
              "$(PARCA1_SRC)/echo_parca1.c"

PARCA2_CEK := src/echo_parca2.c src/echo_parca2_yazdir.c
TUM_C      := src/main.c src/echo_test_zincir.c $(PARCA2_CEK) $(PARCA1_CEK)

.PHONY: all asan test test-zincir canli clean

all: echo-parca2

echo-parca2: src/main.c src/echo_test_zincir.c $(PARCA2_CEK) src/echo_parca2.h
	$(CC) $(CFLAGS) $(INC_FL) $(PKG_CF) -o $@ $(TUM_C) $(PKG_LD)

asan: src/main.c src/echo_test_zincir.c $(PARCA2_CEK) src/echo_parca2.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(INC_FL) $(PKG_CF) -o echo-parca2-asan $(TUM_C) $(PKG_LD)

echo-parca2-asan: asan

tests/test_parca2: tests/test_parca2.c $(PARCA2_CEK) src/echo_parca2.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(INC_FL) -o $@ tests/test_parca2.c $(PARCA2_CEK) $(PARCA1_CEK) -lm

test: tests/test_parca2
	./tests/test_parca2

test-zincir: echo-parca2
	./echo-parca2 --test-zincir

canli: echo-parca2
	./canli-test.sh

clean:
	rm -f echo-parca2 echo-parca2-asan tests/test_parca2 *.o
