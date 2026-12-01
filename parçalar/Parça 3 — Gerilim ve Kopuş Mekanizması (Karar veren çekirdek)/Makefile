# echo Parça 3 — Karar, Kopuş ve Sınırsız (N-Yönlü) Dallanma Çekirdeği
CC      := gcc
CFLAGS  := -std=c11 -O2 -Wall -Wextra -Werror -pedantic -pthread -D_POSIX_C_SOURCE=200809L
ASAN_FL := -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer

PKGS    := x11 cairo libavformat libavcodec libswscale libavutil
PKG_CF  := $(shell pkg-config --cflags $(PKGS))
PKG_LD  := $(shell pkg-config --libs $(PKGS)) -lm -pthread

PARCA1_SRC := ../Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı/src
PARCA2_SRC := ../Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı/src
INC_FL     := -I"$(PARCA1_SRC)" -I"$(PARCA2_SRC)" -Isrc

PARCA1_CEK := "$(PARCA1_SRC)/echo_zaman.c" \
              "$(PARCA1_SRC)/echo_protokol.c" \
              "$(PARCA1_SRC)/echo_yapi.c" \
              "$(PARCA1_SRC)/echo_parca1.c"

PARCA2_CEK := "$(PARCA2_SRC)/echo_parca2.c" \
              "$(PARCA2_SRC)/echo_parca2_yazdir.c"

PARCA3_CEK := src/echo_parca3.c src/echo_parca3_yazdir.c
TUM_C      := src/main.c src/echo_test_karar.c $(PARCA3_CEK) $(PARCA2_CEK) $(PARCA1_CEK)

.PHONY: all asan test test-karar canli clean

all: echo-parca3

echo-parca3: src/main.c src/echo_test_karar.c $(PARCA3_CEK) src/echo_parca3.h
	$(CC) $(CFLAGS) $(INC_FL) $(PKG_CF) -o $@ $(TUM_C) $(PKG_LD)

asan: src/main.c src/echo_test_karar.c $(PARCA3_CEK) src/echo_parca3.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(INC_FL) $(PKG_CF) -o echo-parca3-asan $(TUM_C) $(PKG_LD)

echo-parca3-asan: asan

tests/test_parca3: tests/test_parca3.c $(PARCA3_CEK) src/echo_parca3.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(INC_FL) -o $@ tests/test_parca3.c $(PARCA3_CEK) $(PARCA2_CEK) $(PARCA1_CEK) -lm

test: tests/test_parca3
	./tests/test_parca3

test-karar: echo-parca3
	./echo-parca3 --test-karar

canli: echo-parca3
	./canli-test.sh

clean:
	rm -f echo-parca3 echo-parca3-asan tests/test_parca3 *.o
