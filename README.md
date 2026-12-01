# echo

Varsayımsız, statik olmayan biyolojik öğrenme motoru **echo**.

## Tek Motor Kurulum ve Çalıştırma

```bash
make                # Tüm parçaları ve kök ./echo motorunu derler
make calistir       # Göz -> Sinaps -> Parça 1 -> Parça 2 -> Parça 3 -> El canlı akışı
./baslat.sh --el-aktif      # El donanım çıkışıyla hemen başlar (görev çubuğu/pencere korumalı)
./baslat.sh --salt-gozlem   # El sürücüsü kapalı salt gözlem modu
make asan test      # Tüm 4 parçada ASan + UBSan doğrulaması
```

## Parçalar

- [Parça 1 — Ham Görsel Algı, Değişim Çıkarıcı ve Eylem Sonrası Karşılaştırıcı](par%C3%A7alar/Par%C3%A7a%201%20%E2%80%94%20Ham%20G%C3%B6rsel%20Alg%C4%B1,%20De%C4%9Fi%C5%9Fim%20%C3%87%C4%B1kar%C4%B1c%C4%B1%20ve%20Eylem%20Sonras%C4%B1%20Kar%C5%9F%C4%B1la%C5%9Ft%C4%B1r%C4%B1c%C4%B1/README.md)
- [Parça 2 — Canlı Zincir, İçerik Eşleştirme ve Hatırlama Yapısı](par%C3%A7alar/Par%C3%A7a%202%20%E2%80%94%20Canl%C4%B1%20Zincir,%20%C4%B0%C3%A7erik%20E%C5%9Fle%C5%9Ftirme%20ve%20Hat%C4%B1rlama%20Yap%C4%B1s%C4%B1/README.md)
- [Parça 3 — Karar, Kopuş ve Sınırsız (N-Yönlü) Dallanma Çekirdeği](par%C3%A7alar/Par%C3%A7a%203%20%E2%80%94%20Gerilim%20ve%20Kopu%C5%9F%20Mekanizmas%C4%B1%20(Karar%20veren%20%C3%A7ekirdek)/README.md)
- [Parça 4 — İnsan Gözüyle Okunabilir / Etkileşime Geçilebilir Native İzleyici](par%C3%A7alar/Par%C3%A7a%204%20%E2%80%94%20%C4%B0nsan%20G%C3%B6z%C3%BCyle%20Okunabilir%E2%81%84Etkile%C5%9Fime%20Ge%C3%A7ilebilir%20Meret/README.md)

## Lisans

Bu proje [uac lisansı (0x14 Ekosistemi)](LICENSE) ile lisanslanmıştır.
