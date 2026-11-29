# Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı

**echo** makine öğrenimi modelinin ilk katmanıdır. Sabit eşik, sabit bekleme süresi, görüntü küçültme veya kayıt budama varsayımlarının hiçbirini kullanmadan gerçek çözünürlükte ham görsel algı üretir.

## Ne İçin Yaratıldı?

- `Göz -> Sinaps -> ML` kanalından gelen ham ekran sinyali (`[X, Y, R, G, B]`) ile `El -> Sinaps -> ML` kanalından gelen ham hareket sinyalini (`MOVE_ABS`, `MOVE_REL`, `BTN_DOWN`, `BTN_UP`, `KEY_DOWN`, `KEY_UP`) yolda birleştirmeden ayrı ayrı alır ve yalnızca `ML` içinde değerlendirir.
- İleride standart akışın yanında her parçanın kendi başına akış olabildiği **serbest mod** (`--akis serbest`) için açık uçlu kanal yapısını korur.
- Ürettiği ham yapısal algı paketleri sonraki katmanlara (deneyim kaydı ve karar çekirdeği) doğrudan beslenir.

## Yaptığı 5 İşlem

1. **Ham piksel farkı:** Önceki tam kare ile şimdiki tam kareyi (`1920x1200` gerçek çözünürlükte) piksel piksel karşılaştırır; değişim yoksa durgunluğu korur.
2. **Ayrı değişen bölgeleri ayırma:** Eşzamanlı değişimleri tek kutuda birleştirmez; birbirinden ayrı değişimleri ve düz arka plan kayması içindeki odak noktalarını ayrı ayrı `Değişen parçalar` olarak ayırır.
3. **Gerçek çözünürlüklü yapısal içerik çıkarımı:** Hem `Genel sahne içeriği` hem her değişen parçanın `Değişmeden önceki içerik` ve `Değiştikten sonraki içerik` yapısını (kenarlar, köşeler, kontrast geçişleri, yerel şekil anahtar noktaları) görüntüyü küçültmeden çıkarır ve farklı boyutları doğrudan içerikleri üzerinden karşılaştırır.
4. **Eylem sonrası geriye dönük karşılaştırma:** `El` hareket sinyali geldiğinde eylemden önceki ilk referans sahneyi kilitler ve sonraki sahneleri bu ilk sahneyle doğrudan karşılaştırarak `Eylem öncesiyle karşılaştırma` alanını üretir.
5. **Opsiyonel ortam katmanı yuvası:** Saf görsel omurganın yanında ek duyu/ortam katmanlarının takılabileceği ayrı yuva sunar.

## Derleme ve Test

```bash
# Kök dizinden veya bu dizinden:
make          # echo-parca1 ikili dosyasını derler
make asan     # AddressSanitizer + UBSan derlemesi (echo-parca1-asan)
make test     # Tüm ASan/UBSan doğrulama testlerini çalıştırır
make clean    # Derleme çıktılarını temizler
```

## Kullanım

### 1. Canlı Bölge Doğrulama Kipi (`--test-bolge`)

```bash
# Rastgele kare gözlem bölgesi ile canlı etkileşimli doğrulama:
./echo-parca1 --test-bolge

# Belirli konum ve kenar boyutuyla (ör. x=400, y=300, 320x320):
./echo-parca1 --test-bolge --bolge 400,300,320 --video test_kaydi.mp4

# Gerçek El -> Sinaps -> ML kanalı bağlı canlı doğrulama:
./echo-parca1 --test-bolge --el-kanal /yol/el_fifo
```

Canlı pencere kısayolları:
- `R` — Ekranda yeni rastgele kare gözlem bölgesi seçer.
- `Space` — İlk sahne referansını o anki kareye yeniler.
- `Q` / `Esc` / `Ctrl+C` — Oturumu bitirir ve zaman damgalı Türkçe bölüm işaretleriyle MP4 videosunu kaydeder.

### 2. Akış Kipi (`Göz -> Sinaps -> ML` ve `El -> Sinaps -> ML`)

```bash
./echo-parca1 --ekran 1920x1200 --goz-kanal /yol/goz_fifo --el-kanal /yol/el_fifo --akis standart
```

İsteğe bağlı olarak `--akis serbest` ile açık uçlu serbest akış kipi seçilebilir.
