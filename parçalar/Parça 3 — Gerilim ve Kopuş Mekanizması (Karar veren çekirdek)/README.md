# Parça 3 — Karar, Kopuş ve Sınırsız (N-Yönlü) Dallanma Çekirdeği

**echo** (`ML`) makine öğrenimi modelinin üçüncü katmanıdır. Mevcut **Parça 1** ve **Parça 2**'nin doğrudan üzerine oturur; sabit eşik, sabit katsayı, sabit süre penceresi, silme, budama, unutma, hazır ML/RL kütüphanesi veya yapay anlık görüntü kimliği bürokrasisi olmadan karar verir, kilitlenmeden kopar ve sınırsız (N-yönlü) dallanma / çoklu dal karıştırma yürütür.

## Akış Kuralı ve Açık Uçlu Serbest Mod

- **Standart akış (`--akis standart`):**
  - `Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> Sinaps -> El`
  - `El -> Sinaps -> Parça 2` (yolda birleştirilmeden ayrı ham sinyal olarak gelir)
- **Serbest mod (`--akis serbest`):**
  - İleride standart sıralı akışın yanında her parçanın kendi başına akış olabildiği serbest mod için akış düzeni, tepki yayın kancası (`echo_parca3_tepki_kancasi_tak`) ve karar dinleyici kancası (`echo_parca3_karar_kancasi_tak`) açık uçlu bırakılmıştır.

## 5 Mekanizma

1. **Uyanan zincirlerden yol okuma:** Parça 2'den gelen `Şu an uyanan zincirler` içindeki devam halkalarına (`SONRASINDA NE OLMUŞTU?`) bakarak şimdiki sahnede daha önce gerçek ekran değişimi üretmiş hareketleri aday havuzuna alır.
2. **Determinizmi kıran olasılıksal seçim:** Sabit `en büyüğü seç` kilidine düşmeden, aday hareketler arasında geçmişteki değişim ve tekrar dağılımına göre göreli olasılıksal seçim yapar; hiçbir adayın ihtimalini sıfıra kilitlemez.
3. **Kilitlenme ve boş hareketten kopuş (Sabit eşiksiz):** Ekranda yeni değişim üretmeyen karşılıksız hareketler sürdüğünde sabit eşik veya sabit süre penceresi olmadan sistemin kendi geçmiş akışındaki ortalama değişim/durgunluk ritmine göre göreli olarak aynı harekete kafa atmayı keser ve `Kopuş` (farklı hareket türüne sıçrama) ya da `Enkazdan deneme` (başka bir geçmiş sahnede gerçek değişim üretmiş hareketi deneme) üretir.
4. **Sınırsız (N-yönlü) dallanma ve çoklu dal karıştırma:** Çalışma sırasında herhangi bir andan doğrudan canlı durum/zincir yapısından yeni dallar açar (`Yeni dal`); 2 dal sınırı olmadan 3, 10 veya N dalın Parça 2 zincirlerini ve karar eğilimlerini tek yeni dalda harmanlar (`Çoklu dal karıştırma`). Hiçbir dal, deneyim veya zincir silinmez.
5. **Canlı görsel doğrulama (`--test-karar` + `./canli-test.sh`):** Sol tarafta canlı ekran ve yapılan/seçilen hareketi, sağ tarafta `Karar durumu`, `Seçilen hareket`, `Aktif dal`, kaynak uyanan zincir / enkaz ve olasılık dağılımını, alt şeritte canlı `Dal ağacı` ve son kararları gösteren pencere + MP4 kayıt modu.

## Derleme ve Test

```bash
make          # echo-parca3 ikili dosyasını derler
make asan     # ASan + UBSan derlemesi (echo-parca3-asan)
make test     # ASan + UBSan otomatik doğrulama testlerini çalıştırır
make canli    # Gerçek goz akışıyla canlı karar penceresi + MP4 kaydı
make clean    # Derleme çıktılarını temizler
```

## Canlı Pencere Kısayolları (`--test-karar`)

- `D` — Sayısal/teknik ritim ayrıntılarını aç/kapat
- `B` — Aktif dalın canlı durumundan yeni dal aç (`Yeni dal`)
- `M` — Mevcut tüm dalları tek yeni dalda harmanla (`Çoklu dal karıştırma`)
- `Tab` — Canlı dallar arasında geçiş yap (hiçbir dal silinmez)
- `K` — Anlık karar adımı tetikle
- `Q` / `Esc` / `Ctrl+C` — Zaman damgalı Türkçe bölüm işaretleriyle MP4 videosunu kaydet ve çık
