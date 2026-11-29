# echo — kök derleme yönlendiricisi (şu an yalnızca Parça 1)
PARCA1_DIR := parçalar/Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı

.PHONY: all asan test clean

all asan test clean:
	$(MAKE) -C "$(PARCA1_DIR)" $@
