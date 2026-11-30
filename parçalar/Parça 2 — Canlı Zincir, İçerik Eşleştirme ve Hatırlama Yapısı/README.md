# Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı

**echo** makine öğrenimi modelinin ikinci katmanıdır. Doğrudan **Parça 1**'in gerçek çözünürlüklü ham görsel algı paketleri üzerine oturur; sabit eşik, sabit süre penceresi, silme, budama, eleme, unutma, ödül-ceza puanı veya görüntü küçültme varsayımlarının hiçbirini kullanmadan canlı deneyim zincirleri örer ve içerik/bağlam örtüşmesi üzerinden hatırlama yapar.

## Akış Kuralı ve Açık Uçlu Serbest Mod

- **Standart akış (`--akis standart`):**
  - `Göz -> Sinaps -> Parça 1 -> Parça 2`
  - `El -> Sinaps -> Parça 2` (yolda birleştirilmeden ayrı ham sinyal olarak gelir)
- **Serbest mod (`--akis serbest`):**
  - İleride standart akışın yanında her parçanın kendi başına akış olabildiği serbest mod için akış düzeni, kaynak kanal kimliği ve açık uçlu olay dinleyici kancası (`echo_parca2_olay_kancasi_tak`) açık uçlu bırakılmıştır.

## Yaptığı 5 İşlem

1. **İki ayrı ham akışı zaman çizgisinde hizalama:** Parça 1'den gelen gözlem paketleri ile `El`'den ayrı gelen ham hareketleri kendi `Makine zamanı` değerleriyle aynı kronolojik zaman çizgisine yerleştirir; hareket ile sonraki gözlemler arasındaki gerçek geçen süreyi sabit pencere varsayımı olmadan halkanın üstüne yazar.
2. **Sabit eşiksiz içerik eşleştirme:** Yeni gelen `Genel sahne içeriği` ve `Değişen parçalar`ı geçmiş zincirlerdeki içeriklerle Parça 1'in `echo_icerik_karsilastir` mekanizması üzerinden doğrudan kıyaslar; yapay kesme çizgisi koymadan her geçmiş halkayla arasındaki gerçek yakınlık derecesini ham olarak tutar.
3. **Çok adımlı deneyim zinciri örme:** Yalnızca tek bir kutunun öncesi-sonrası yerine arka arkaya akan tüm sahne ve hareketleri (ör. sağ üst köşede tıklayıp ekranın ortasında bir değişimin belirmesi ve ardından kaybolması) tek bir canlı deneyim zincirinde bütün olarak bağlar; aynı başlangıç sahnesine dönülüp farklı bir hareket yapıldığında eski zinciri bozmadan yeni zincir dalı açar.
4. **Geriye dönük zenginleştirme:** Parça 1'den `Eylem öncesiyle karşılaştırma` verisi ulaştığında ilgili geçmiş halkaya geri dönüp ilk sahneye göre neyin yeni belirdiğini, neyin kaybolduğunu ve neyin sabit kaldığını silmeden o halkaya işleyerek zinciri zenginleştirir.
5. **Silmesiz ve unutmasız hatırlama / hatırlamama:** Şimdiki sahne ve son hareketler geçmiş zincirlerle içerik/bağlam üzerinden örtüştüğünde ilgili zincirleri yakınlık sırasıyla `Şu an uyanan zincirler` olarak çıkarır; bağlam farklıysa zorla eşleştirme yapmaz (hatırlamama). Hiçbir zinciri ve hiçbir halkayı silmez.

## Derleme ve Test

```bash
# Kök dizinden veya bu dizinden:
make              # echo-parca2 ikili dosyasını derler
make asan         # AddressSanitizer + UBSan derlemesi (echo-parca2-asan)
make test         # ASan/UBSan otomatik doğrulama testlerini çalıştırır
make test-zincir  # Gerçek ekranda canlı --test-zincir penceresini açar
make clean        # Derleme çıktılarını temizler
```

## Kullanım

### 1. Gerçek Ekranda Canlı Doğrulama Kipi (`--test-zincir`)

```bash
# Gerçek 1920x1200 X11 ekranında her zaman üstte canlı Parça 2 penceresi + MP4 video kaydı:
./echo-parca2 --test-zincir

# Ekranda gerçek X11 etkileşim tahtasıyla canlı senaryoları gözle görülür biçimde oynatmak için:
./echo-parca2 --test-zincir --canli-senaryo --video parca2_test_zincir.mp4

# Gerçek El -> Sinaps -> Parça 2 FIFO kanalı bağlı canlı doğrulama:
./echo-parca2 --test-zincir --el-kanal /yol/el_fifo
```

Canlı pencere kısayolları:
- `N` — Yeni deneyim zinciri başlatır (önceki hiçbir zincir silinmez).
- `C` — Anlık sahneyi canlı zincire kaydeder.
- `Q` / `Esc` / `Ctrl+C` — Oturumu bitirir ve zaman damgalı Türkçe bölüm işaretleriyle MP4 videosunu kaydeder.

### 2. Canlı Akış Kipi

```bash
./echo-parca2 --ekran 1920x1200 --goz-kanal /yol/goz_fifo --el-kanal /yol/el_fifo --akis standart
```
