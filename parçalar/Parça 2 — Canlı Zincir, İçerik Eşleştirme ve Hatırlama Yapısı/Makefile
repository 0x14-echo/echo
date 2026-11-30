# echo Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı
CC      := gcc
CFLAGS  := -std=c11 -O2 -Wall -Wextra -Werror -pedantic -D_POSIX_C_SOURCE=200809L
ASAN_FL := -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer

PARCA1_SRC := ../Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı/src
INC_FL     := -I"$(PARCA1_SRC)" -Isrc

PARCA1_CEK := "$(PARCA1_SRC)/echo_zaman.c" \
              "$(PARCA1_SRC)/echo_protokol.c" \
              "$(PARCA1_SRC)/echo_yapi.c" \
              "$(PARCA1_SRC)/echo_parca1.c"

PARCA2_CEK := src/echo_parca2.c src/echo_parca2_yazdir.c
TUM_C      := src/main.c src/echo_test_zincir.c $(PARCA2_CEK) $(PARCA1_CEK)
BASLIKLAR  := src/echo_parca2.h "$(PARCA1_SRC)/echo_parca1.h"

.PHONY: all asan test test-zincir clean

all: echo-parca2

echo-parca2: src/main.c src/echo_test_zincir.c $(PARCA2_CEK) src/echo_parca2.h
	$(CC) $(CFLAGS) $(INC_FL) -o $@ $(TUM_C) -lm

asan: src/main.c src/echo_test_zincir.c $(PARCA2_CEK) src/echo_parca2.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(INC_FL) -o echo-parca2-asan $(TUM_C) -lm

tests/test_parca2: tests/test_parca2.c $(PARCA2_CEK) src/echo_parca2.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(INC_FL) -o $@ tests/test_parca2.c $(PARCA2_CEK) $(PARCA1_CEK) -lm

test: tests/test_parca2
	./tests/test_parca2

test-zincir: echo-parca2-asan
	./echo-parca2-asan --test-zincir

echo-parca2-asan: asan

clean:
	rm -f echo-parca2 echo-parca2-asan tests/test_parca2 *.o
