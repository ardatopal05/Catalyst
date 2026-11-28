## Klasör düzeni

```
third_party/
├── include/<lib>/        header-only kütüphaneler ve derlenmiş kütüphanelerin başlıkları (ExternalIncludePath)
├── src/<lib>/            engine projesine kaynak olarak eklenen dosyalar (.c / .cpp)
├── bin/                  çalışma zamanı DLL'leri; derlemede her uygulamanın çıktı klasörüne kopyalanır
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
| Çalışma zamanı DLL'i | `bin/` altına koy; `Catalyst.Common.props` derlemede exe'lerin yanına kopyalar. Mümkünse `LoadLibrary` ile yükle (DLL yoksa program açılmazlık etmez, hata log'a düşer). |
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
| DXC | 1.9.2609 (2026-09-29) | Çalışma zamanı DLL'i (x64), `LoadLibrary` ile | `include/dxc/` (`dxcapi.h`, `d3d12shader.h`, `dxcerrors.h`), `bin/dxcompiler.dll`, `bin/dxil.dll` | https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.9.2609 (`dxc_2026_09_29.zip`). Windows SDK'daki DXC'de SPIR-V üretimi yok; GitHub sürümü şart | LLVM/NCSA (`include/dxc/LICENSE.TXT`, `ThirdPartyNotices.txt`) |
| SPIRV-Cross | `vulkan-sdk-1.4.363.0` | Kaynak (yalnızca GLSL + reflection için gereken 6 `.cpp`) | `src/spirv_cross/` (include: `<spirv_cross/spirv_glsl.hpp>`) | https://github.com/KhronosGroup/SPIRV-Cross/releases/tag/vulkan-sdk-1.4.363.0 — **yamalı**, bkz. "Yamalar" | Apache-2.0 (`src/spirv_cross/LICENSE`) |
| FastNoiseLite | 1.1.1 | Header-only | `include/FastNoiseLite/` | https://github.com/Auburn/FastNoiseLite | MIT (dosya başlığında) |
| Dear ImGui | 1.93.1 (docking) | Kaynak (çekirdek 5 `.cpp`; resmi backend'ler kullanılmıyor, renderer RHI üzerinde: `engine/src/UI`) | `src/imgui/` (include: `<imgui/imgui.h>`) | https://github.com/ocornut/imgui/releases/tag/v1.93.1-docking — `IMGUI_DISABLE_OBSOLETE_FUNCTIONS` `Catalyst.Common.props`'ta | MIT (`src/imgui/LICENSE.txt`) |
| cgltf | 1.15 | Header-only (`CGLTF_IMPLEMENTATION`: `Renderer/ModelLoader.cpp`) | `include/cgltf/` | https://github.com/jkuhlmann/cgltf/releases/tag/v1.15 | MIT (`include/cgltf/LICENSE`) |
| MikkTSpace | `3e895b4` (master) | Kaynak (`mikktspace.c`) | `src/mikktspace/` (include: `<mikktspace/mikktspace.h>`) | https://github.com/mmikk/MikkTSpace | zlib (dosya başlığında) |

Örnek modeller `third_party/` altında değil, kullanıldıkları projede durur: `sandbox/assets/models/<Model>/` (lisansı ve
kaynağı yanındaki `LICENSE.md`/`README.md`'de). Depoya yalnızca serbest lisanslı (CC0/CC-BY) modeller girer;
örneğin Khronos'un DamagedHelmet'i ticari kullanımı yasaklayan CC-BY-NC içerdiği için `.gitignore`'dadır.
| DirectX 12 başlıkları | `D3D12_SDK_VERSION` 620 | Header-only | `include/d3dx12/` | Bkz. not | Bkz. not |

## Yamalar

Üçüncü parti koda yapılan her değişiklik burada listelenir ve kodda `CATALYST PATCH` yorumuyla işaretlenir.
Kütüphane güncellenirken yamanın hâlâ gerekip gerekmediği kontrol edilmeli (`tests/RHI/ShaderMatrixLayoutTests.cpp` bunu yakalar).

| Kütüphane | Dosya | Sorun | Yama |
|---|---|---|---|
| SPIRV-Cross | `src/spirv_cross/spirv_glsl.cpp` (`access_chain_internal`) | `emit_push_constant_as_uniform_buffer` açıkken push constant bloğu gerçek bir UBO olarak `layout(row_major)` ile yazılıyor, ama erişim kodu bloğu "layout'u kapalı düz struct" sanıp row-major matrisleri bir kez daha transpoze ediyordu. Sonuç: push constant'taki matrisler GLSL'de ters (transpoze) kullanılıyordu. | `is_push_constant_emulated` koşuluna `!options.emit_push_constant_as_uniform_buffer` eklendi. |
