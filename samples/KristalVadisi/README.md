# Kristal Vadisi

Catalyst ile yapılmış küçük bir örnek oyun. Gökyüzündeki adalarda bir tilkiyi yönetip süre dolmadan 10 kristali
toplarsınız: taşlardan atlayın, hareketli platforma binin, dönen kütükten kaçın, zıplatan mantarla yaylaya çıkın.

## Açmak ve oynamak

1. `CatalystEditor.exe`'yi açın, Hub'da **Proje Aç...**'a basın ve bu klasördeki `KristalVadisi.cproject`'i seçin.
   Script'ler ilk açılışta derlenir (Visual Studio 2022 gerekir).
2. Araç çubuğundaki **Oynat** düğmesine basın (Ctrl+P).

| Tuş | Ne yapar |
|---|---|
| W A S D | Yürü |
| Boşluk | Zıpla |
| Shift | Koş |
| Sağ fare + sürükle, tekerlek | Kamerayı döndür, yakınlaştır |
| Esc | Duraklat |
| F3 | Geliştirici bilgisi |

Gamepad: sol çubuk, A, sol çubuğa basma, sağ çubuk, Start.

Asıl halini bozmamak için denemeleri bu klasörün bir kopyasında yapın.

## İçindekiler

- `Assets/Scenes/Main.cscene`: bütün oyun tek sahnede; ana menü, göstergeler, duraklatma ve sonuç ekranı aynı
  canvas'ın altında açılıp kapanır.
- `Assets/Scripts`: oyunun mantığı (her script'in başında ne yaptığı yazar). Oyunun akışı `GameManager`'da,
  karakter `PlayerController`'da, kamera `CameraRig`'de.
- `Assets/Prefabs`: kristal ve toplama efektleri.
- `Assets/Models`, `Textures`, `UI`, `Sounds`, `Music`: Fox ve Lantern dışındakiler Catalyst deposundaki
  `tools/SampleAssets` betikleriyle koddan üretildi.

Hangi özelliğin hangi script'te kullanıldığı kullanım kılavuzunun "Daha büyük bir örnek: Kristal Vadisi" bölümündedir.

## Lisanslar

- **Fox** (`Assets/Models/Fox.glb`), Khronos glTF örneklerinden:
  - Model: PixelMannen, [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/legalcode)
  - Rigging ve animasyon: tomkranis, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode)
  - glTF'e dönüştürme: @AsoboStudio ve @scurest, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode)
- **Lantern** (`Assets/Models/Lantern.glb`), Khronos glTF örneklerinden: [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/legalcode)
  (`Licenses/Lantern-LICENSE.md`)
- **Inter** yazı tipi (`Assets/Fonts/Baslik.ttf`): The Inter Project Authors, SIL Open Font License 1.1
  (`Licenses/Inter-LICENSE.txt`).
- Diğer bütün modeller, texture'lar, arayüz resimleri, sesler ve müzik bu örnek için koddan üretildi
  (`tools/SampleAssets`).
