# echo — kök derleme yönlendiricisi (Parça 1 ve Parça 2)
PARCA1_DIR := parçalar/Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı
PARCA2_DIR := parçalar/Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı

.PHONY: all asan test test-zincir clean parca1 parca2

all asan test clean:
	$(MAKE) -C "$(PARCA1_DIR)" $@
	$(MAKE) -C "$(PARCA2_DIR)" $@

parca1:
	$(MAKE) -C "$(PARCA1_DIR)" all

parca2:
	$(MAKE) -C "$(PARCA2_DIR)" all

test-zincir:
	$(MAKE) -C "$(PARCA2_DIR)" test-zincir
