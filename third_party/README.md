## Klasör düzeni

```
third_party/
├── include/<lib>/        header-only kütüphaneler ve derlenmiş kütüphanelerin başlıkları (ExternalIncludePath)
├── src/<lib>/            engine projesine kaynak olarak eklenen dosyalar (.c / .cpp)
└── lib/
    ├── <lib>.lib         Debug/Release ayrımı gerektirmeyen saf C kütüphaneleri
    ├── Debug/            C++ kütüphanelerinin Debug (/MDd) derlemeleri
    └── Release/          C++ kütüphanelerinin Release (/MD) derlemeleri (Dist de bunları kullanır)
```

Yollar `build/Catalyst.Common.props`'ta tanımlı; `.vcxproj`'lara elle yol yazılmaz.

## Entegrasyon türleri

| Tür | Nasıl eklenir |
|---|---|
| Header-only | `include/<lib>/` altına koy, include et. |
| Az sayıda kaynak dosya | `src/<lib>/` altına koy, `.c/.cpp`'yi `engine/Catalyst.vcxproj`'a ekle (uyarı seviyesini kapat). |
| Hazır binary | Resmi sürümün `.lib`'ini `lib/` altına koy. |
| Hazır binary'si olmayan büyük kütüphane | Kendi build sistemiyle **bir kez** derle; Debug ve Release `.lib`'lerini `lib/Debug/` ve `lib/Release/` altına koy. |

Dikkat:
- **C++ kütüphaneleri Debug ve Release için ayrı derlenmeli** (`_ITERATOR_DEBUG_LEVEL` ve CRT farkı → `LNK2038`).
- Saf C kütüphaneleri tek `.lib` ile iki konfigürasyonda çalışır. Release CRT'si ile derlendikleri için Debug'da `msvcrt.lib` yok sayılır (Common.props), böylece süreçte tek CRT kalır.
- Önceden derlenmiş bir kütüphaneyi derlerken kullanılan define'lar, onu kullanırken de aynı olmalı (ör. Jolt'un `JPH_*` ayarları).

## Kütüphaneler

| Kütüphane | Sürüm | Tür | Konum | Kaynak | Lisans |
|---|---|---|---|---|---|
| GLFW | 3.4.0 | Hazır binary (statik, `/MD`) | `include/GLFW/`, `lib/glfw3.lib` | https://www.glfw.org/download (glfw-3.4.bin.WIN64, `lib-vc2022`) | zlib/libpng |
| glad | 0.1.36 (GL 4.6 core, eklentisiz) | Üretilmiş kaynak | `include/glad/`, `include/KHR/`, `src/glad/glad.c` | https://glad.dav1d.de — `--profile="core" --api="gl=4.6" --generator="c" --spec="gl"` | glad üreticisi MIT; üretilen kod Khronos spesifikasyonundan (bkz. glad deposu); `khrplatform.h` Khronos/MIT |
| GLM | 1.0.2 | Header-only | `include/glm/` | https://github.com/g-truc/glm | MIT |
| spdlog | 1.17.0 (fmt gömülü) | Header-only | `include/spdlog/` | https://github.com/gabime/spdlog | MIT (fmt: `spdlog/fmt/bundled/fmt.license.rst`) |
| stb_image | 2.30 | Header-only | `include/stb/` | https://github.com/nothings/stb | Public domain / MIT |
| doctest | 2.4.12 | Header-only (yalnızca `tests/`) | `include/doctest/` | https://github.com/doctest/doctest/releases/tag/v2.4.12 | MIT (`include/doctest/LICENSE.txt`) |
| Tracy (istemci) | 0.15.0 | Kaynak (`TracyClient.cpp` engine projesinde) | `src/tracy/` (orijinal `public/` klasörü; include: `<tracy/Tracy.hpp>`) | https://github.com/wolfpld/tracy/releases/tag/v0.15.0 — define'lar `Catalyst.Common.props`'ta: `TRACY_ENABLE` (Debug/Release), `TRACY_ON_DEMAND`, `TRACY_ONLY_LOCALHOST`. Profiler GUI aynı sürümün `windows-0.15.0.zip` paketinden kullanılmalı | BSD-3 (`src/tracy/LICENSE`) |
| FastNoiseLite | 1.1.1 | Header-only | `include/FastNoiseLite/` | https://github.com/Auburn/FastNoiseLite | MIT (dosya başlığında) |
| DirectX 12 başlıkları | `D3D12_SDK_VERSION` 620 | Header-only | `include/d3dx12/` | Bkz. not | Bkz. not |
