# echo Parça 4 — Saf Native C Dallanan Video İzleyici ve Canlı Birleşik Akış
CC      := gcc
CFLAGS  := -std=c11 -O2 -Wall -Wextra -Werror -pedantic -pthread -D_POSIX_C_SOURCE=200809L
ASAN_FL := -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer

AV_PKGS := libavformat libavcodec libswscale libavutil
UI_PKGS := sdl2 cairo pangocairo $(AV_PKGS)

UI_CF   := $(shell pkg-config --cflags $(UI_PKGS))
UI_LD   := $(shell pkg-config --libs $(UI_PKGS)) -lm -pthread
AV_CF   := $(shell pkg-config --cflags $(AV_PKGS))
AV_LD   := $(shell pkg-config --libs $(AV_PKGS)) -lm -pthread

PARCA1_SRC := ../Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı/src
PARCA2_SRC := ../Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı/src
PARCA3_SRC := ../Parça 3 — Gerilim ve Kopuş Mekanizması (Karar veren çekirdek)/src
INC_FL     := -I"$(PARCA1_SRC)" -I"$(PARCA2_SRC)" -I"$(PARCA3_SRC)" -Isrc

PARCA1_CEK := "$(PARCA1_SRC)/echo_zaman.c" \
              "$(PARCA1_SRC)/echo_protokol.c" \
              "$(PARCA1_SRC)/echo_yapi.c" \
              "$(PARCA1_SRC)/echo_parca1.c"

PARCA2_CEK := "$(PARCA2_SRC)/echo_parca2.c" \
              "$(PARCA2_SRC)/echo_parca2_yazdir.c"

PARCA3_CEK := "$(PARCA3_SRC)/echo_parca3.c" \
              "$(PARCA3_SRC)/echo_parca3_yazdir.c"

PARCA4_CEK := src/echo_parca4.c src/echo_parca4_video.c
PARCA4_UI  := src/echo_parca4_ui.c
TUM_C      := src/main.c $(PARCA4_CEK) $(PARCA4_UI) $(PARCA3_CEK) $(PARCA2_CEK) $(PARCA1_CEK)

.PHONY: all asan test izle canli clean

all: echo-parca4

echo-parca4: src/main.c $(PARCA4_CEK) $(PARCA4_UI) src/echo_parca4.h
	$(CC) $(CFLAGS) $(INC_FL) $(UI_CF) -o $@ $(TUM_C) $(UI_LD)

asan: src/main.c $(PARCA4_CEK) $(PARCA4_UI) src/echo_parca4.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(INC_FL) $(UI_CF) -o echo-parca4-asan $(TUM_C) $(UI_LD)

echo-parca4-asan: asan

tests/test_parca4: tests/test_parca4.c $(PARCA4_CEK) src/echo_parca4.h
	$(CC) $(CFLAGS) $(ASAN_FL) $(INC_FL) $(AV_CF) -o $@ tests/test_parca4.c $(PARCA4_CEK) $(PARCA3_CEK) $(PARCA2_CEK) $(PARCA1_CEK) $(AV_LD)

test: tests/test_parca4
	./tests/test_parca4

izle: echo-parca4
	./izleyici.sh

canli: echo-parca4
	./canli-test.sh

clean:
	rm -f echo-parca4 echo-parca4-asan tests/test_parca4 *.o
