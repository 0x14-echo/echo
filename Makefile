# echo — Birleşik Biyolojik Motor (Parça 1 + Parça 2 + Parça 3 + Parça 4)
PARCA1_DIR := parçalar/Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı
PARCA2_DIR := parçalar/Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı
PARCA3_DIR := parçalar/Parça 3 — Gerilim ve Kopuş Mekanizması (Karar veren çekirdek)
PARCA4_DIR := parçalar/Parça 4 — İnsan Gözüyle Okunabilir⁄Etkileşime Geçilebilir Meret

.PHONY: all asan test test-zincir test-karar calistir izle clean parca1 parca2 parca3 parca4

all: echo parca1 parca2 parca3 parca4

# Kök dizinde tüm parçaları tek gövdede birleştiren ana motor ikilisi (./echo)
echo: parca4
	cp -f "$(PARCA4_DIR)/echo-parca4" ./echo

asan test:
	$(MAKE) -C "$(PARCA1_DIR)" $@
	$(MAKE) -C "$(PARCA2_DIR)" $@
	$(MAKE) -C "$(PARCA3_DIR)" $@
	$(MAKE) -C "$(PARCA4_DIR)" $@

clean:
	rm -f ./echo
	$(MAKE) -C "$(PARCA1_DIR)" clean
	$(MAKE) -C "$(PARCA2_DIR)" clean
	$(MAKE) -C "$(PARCA3_DIR)" clean
	$(MAKE) -C "$(PARCA4_DIR)" clean

parca1:
	$(MAKE) -C "$(PARCA1_DIR)" all

parca2:
	$(MAKE) -C "$(PARCA2_DIR)" all

parca3:
	$(MAKE) -C "$(PARCA3_DIR)" all

parca4:
	$(MAKE) -C "$(PARCA4_DIR)" all

test-zincir:
	$(MAKE) -C "$(PARCA2_DIR)" test-zincir

test-karar:
	$(MAKE) -C "$(PARCA3_DIR)" test-karar

calistir: echo
	./baslat.sh

izle: calistir
