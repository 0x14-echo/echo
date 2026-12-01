# Parça 4 — Saf Native Dallanan Video İzleyici ve Canlı Birleşik Akış

Mevcut **Parça 1**, **Parça 2** ve **Parça 3** katmanlarını kaynak kodlarına dokunmadan tek akıcı native C uygulamasında (`SDL2 + Cairo + PangoCairo + libav`) birleştirir. HTTP sunucusu, HTML, CSS, JS veya tarayıcı yoktur.

## Akış

- Standart akış: `Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> Sinaps -> El`
- Ham hareket geri dönüşü: `El -> Sinaps -> Parça 2` (ayrı ham kanal)
- Serbest mod: `--akis serbest` (her parçanın bağımsız akış olabildiği açık uçlu düzen)

## Bileşenler

- `src/echo_parca4.h`, `src/echo_parca4.c`: Sıfır kopyalı Parça 1-3 birleşimi, geçiş-tabanlı bölüm kaydı (bölüm spam'i yok), ön ekle canlı fork (`Buradan dallan`), sınırsız N-yönlü dal karıştırma (`Seçili dalları karıştır`).
- `src/echo_parca4_video.c`: Bellek içi GOP=8 H.264 akışı + 0-gecikmeli native oynatma/sarma çözücüsü + gömülü `AVChapter` ve `.ffmetadata` MP4 arşivleme.
- `src/echo_parca4_ui.c`: Tek ekran, sıfır kaydırmalı native SDL2 + Cairo + PangoCairo izleyici penceresi.
- `src/main.c`: Gerçek `goz`, `sinaps` ve `el` kanallarını bağlayan komut satırı girişi.

## Derleme ve Çalıştırma

```bash
make all asan test
make izle                     # Gerçek Göz -> Sinaps -> Echo -> El canlı döngüsü
./izleyici.sh --salt-gozlem   # El donanım sürücüsü kapalı salt gözlem modu
```

## Klavye Kısayolları

- `Space`: Oynat / Duraklat
- `←` / `→`: Önceki / Sonraki bölüm
- `F`: `Buradan dallan`
- `M`: `Seçili dalları karıştır`
- `L`: Canlı akış ucuna dön
- `D`: `Ayrıntılar` (`Makine zamanı` ve aday dağılımı) aç / kapat
- `Q` / `Esc`: Tüm dal videolarını gömülü bölümleriyle mühürleyip kapat
