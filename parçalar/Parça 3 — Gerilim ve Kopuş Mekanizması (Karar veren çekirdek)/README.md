# Parça 3 — Gerilim, Kopuş ve Sınırsız (N-Yönlü) Dallanma Çekirdeği

**echo** (`ML`) makine öğrenimi modelinin üçüncü katmanıdır. Mevcut **Parça 1** ve **Parça 2**'nin doğrudan üzerine oturur; PRNG zar atma, sayaç tablosuyla kura çekme, genelleme varsayımı, sabit eşik, sabit katsayı, sabit süre penceresi, silme, budama, unutma, hazır ML/RL kütüphanesi veya yapay anlık görüntü kimliği bürokrasisi olmadan karar verir, kilitlenmeden kopar ve sınırsız (N-yönlü) dallanma / çoklu dal karıştırma yürütür.

## Akış Kuralı ve Açık Uçlu Serbest Mod

- **Standart akış (`--akis standart`):**
  - `Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> Sinaps -> El`
  - `El -> Sinaps -> Parça 2` (yolda birleştirilmeden ayrı ham sinyal olarak gelir)
- **Serbest mod (`--akis serbest`):**
  - İleride standart sıralı akışın yanında her parçanın kendi başına akış olabildiği serbest mod için akış düzeni, tepki yayın kancası (`echo_parca3_tepki_kancasi_tak`) ve karar dinleyici kancası (`echo_parca3_karar_kancasi_tak`) açık uçlu bırakılmıştır.

## 5 Mekanizma

1. **Uyanan zincirlerden yol okuma:** Parça 2'den gelen `Şu an uyanan zincirler` içindeki devam halkalarına (`SONRASINDA NE OLMUŞTU?`) bakarak şimdiki sahnede daha önce gerçek ekran değişimi üretmiş hareketleri doğrudan yaşayan zincirden aday havuzuna alır (küresel sayaç tablosu ve genelleme varsayımı yok).
2. **PRNG'siz görsel-yapısal keşif ve doygunluk çekişi:** Koordinat, bağıl yönelim, düğme ve tuş seçimi PRNG ile değil, doğrudan Parça 1'in değişen bölgeleri, yapısal köşe noktaları ve sahne-içi doygunluk yorgunluğuyla yapılır; doygunluk nedeniyle tek sabit cevaba kilitlenmez ve hiçbir adayın çekiş payı sıfıra inmez.
3. **Kilitlenme ve boş hareketten kopuş (Sabit eşiksiz, zar atmasız):** Karşılıksız hareket serisi veya durgun süre, dalın kendi geçmiş çözüm ritminin ortalamasını aştığında zar atmadan ve sabit eşik kullanmadan doğrudan `Kopuş` (farklı hareket türüne sıçrama) ya da `Enkazdan deneme` (başka bir geçmiş zincirde gerçek değişim üretmiş hareketi deneme) havuzuna geçer.
4. **Sınırsız (N-yönlü) dallanma ve çoklu dal karıştırma:** Çalışma sırasında herhangi bir andan doğrudan canlı durum/zincir yapısından yeni dallar açar (`Yeni dal`); 2 dal sınırı olmadan 3, 10 veya N dalın Parça 2 zincirlerini ve ritim geçmişini tek yeni dalda harmanlar (`Çoklu dal karıştırma`). Hiçbir dal, deneyim veya zincir silinmez.
5. **Canlı görsel doğrulama (`--test-karar` + `./canli-test.sh`):** Gerçek masaüstü `goz` akışıyla sol tarafta canlı ekran ve yapılan/seçilen hareketi, sağ tarafta `Karar durumu`, `Seçilen hareket`, `Aktif dal`, kaynak uyanan zincir / enkaz ve aday çekiş dağılımını, alt şeritte canlı `Dal ağacı`nı gösterir.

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
