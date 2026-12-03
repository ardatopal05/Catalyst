## Klasör düzeni

```
third_party/
├── include/<lib>/        header-only kütüphaneler ve derlenmiş kütüphanelerin başlıkları (ExternalIncludePath)
├── src/<lib>/            engine projesine kaynak olarak eklenen dosyalar (.c / .cpp) ya da kendi projesiyle derlenen kaynaklar
├── projects/<lib>/       büyük kaynak kütüphanelerin kendi statik kütüphane projeleri (.vcxproj, çözümde "third_party" klasörü)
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
| Büyük kaynak kütüphane, kendi projesiyle | Kaynakları `src/<lib>/` altına koy; `projects/<lib>/<lib>.vcxproj` statik kütüphane projesi (`Catalyst.Common.props`'u içeri alır, uyarılar kapalı) çözümde derlenir ve motor ona `ProjectReference` ile bağlanır. Konfigürasyonlar ve define'lar motorla kendiliğinden aynı kalır (Debug/Release/Dist ayrı `.lib` gerekmez). |

Dikkat:
- **C++ kütüphaneleri Debug ve Release için ayrı derlenmeli** (`_ITERATOR_DEBUG_LEVEL` ve CRT farkı → `LNK2038`).
- Saf C kütüphaneleri tek `.lib` ile iki konfigürasyonda çalışır. Release CRT'si ile derlendikleri için Debug'da `msvcrt.lib` yok sayılır (Common.props), böylece süreçte tek CRT kalır.
- Önceden derlenmiş bir kütüphaneyi derlerken kullanılan define'lar, onu kullanırken de aynı olmalı (ör. Jolt'un `JPH_*` ayarları). Jolt'unkiler `Catalyst.Common.props`'ta tek yerde (`CatalystJoltDefines`), hem Jolt projesi hem motor oradan alır; motor başlangıçta `JPH::VerifyJoltVersionID()` ile denetler.

## Kütüphaneler

| Kütüphane | Sürüm | Tür | Konum | Kaynak | Lisans |
|---|---|---|---|---|---|
| GLFW | 3.4.0 | Hazır binary (statik, `/MD`) | `include/GLFW/`, `lib/glfw3.lib` | https://www.glfw.org/download (glfw-3.4.bin.WIN64, `lib-vc2022`) | zlib/libpng |
| glad | 0.1.36 (GL 4.6 core, eklentisiz) | Üretilmiş kaynak | `include/glad/`, `include/KHR/`, `src/glad/glad.c` | https://glad.dav1d.de — `--profile="core" --api="gl=4.6" --generator="c" --spec="gl"` | glad üreticisi MIT; üretilen kod Khronos spesifikasyonundan (bkz. glad deposu); `khrplatform.h` Khronos/MIT |
| GLM | 1.0.2 | Header-only | `include/glm/` | https://github.com/g-truc/glm | MIT |
| spdlog | 1.17.0 (fmt gömülü) | Header-only | `include/spdlog/` | https://github.com/gabime/spdlog | MIT (fmt: `spdlog/fmt/bundled/fmt.license.rst`) |
| stb_image | 2.30 | Header-only | `include/stb/` | https://github.com/nothings/stb | Public domain / MIT |
| doctest | 2.4.12 | Header-only (yalnızca `tests/`) | `include/doctest/` | https://github.com/doctest/doctest/releases/tag/v2.4.12 | MIT (`include/doctest/LICENSE.txt`) |
| Tracy (istemci) | 0.15.0 | Kaynak (`TracyClient.cpp` engine projesinde; motor DLL'i dışa açar (`TRACY_EXPORTS`), diğer projeler içeri alır (`TRACY_IMPORTS`)) | `src/tracy/` (orijinal `public/` klasörü; include: `<tracy/Tracy.hpp>`) | https://github.com/wolfpld/tracy/releases/tag/v0.15.0 — define'lar `Catalyst.Common.props`'ta: `TRACY_ENABLE` (Debug/Release), `TRACY_ON_DEMAND`, `TRACY_ONLY_LOCALHOST`. Profiler GUI aynı sürümün `windows-0.15.0.zip` paketinden kullanılmalı | BSD-3 (`src/tracy/LICENSE`) |
| DXC | 1.9.2609 (2026-09-29) | Çalışma zamanı DLL'i (x64), `LoadLibrary` ile | `include/dxc/` (`dxcapi.h`, `d3d12shader.h`, `dxcerrors.h`), `bin/dxcompiler.dll`, `bin/dxil.dll` | https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.9.2609 (`dxc_2026_09_29.zip`). Windows SDK'daki DXC'de SPIR-V üretimi yok; GitHub sürümü şart | LLVM/NCSA (`include/dxc/LICENSE.TXT`, `ThirdPartyNotices.txt`) |
| SPIRV-Cross | `vulkan-sdk-1.4.363.0` | Kaynak (yalnızca GLSL + reflection için gereken 6 `.cpp`) | `src/spirv_cross/` (include: `<spirv_cross/spirv_glsl.hpp>`) | https://github.com/KhronosGroup/SPIRV-Cross/releases/tag/vulkan-sdk-1.4.363.0 — **yamalı**, bkz. "Yamalar" | Apache-2.0 (`src/spirv_cross/LICENSE`) |
| FastNoiseLite | 1.1.1 | Header-only | `include/FastNoiseLite/` | https://github.com/Auburn/FastNoiseLite | MIT (dosya başlığında) |
| Dear ImGui | 1.93.1 (docking) | Kaynak (çekirdek 5 `.cpp` engine projesinde; motor DLL'i `IMGUI_API` ile dışa açar, diğer projeler içeri alır; resmi backend'ler kullanılmıyor, renderer RHI üzerinde: `engine/src/UI`) | `src/imgui/` (include: `<imgui/imgui.h>`) | https://github.com/ocornut/imgui/releases/tag/v1.93.1-docking — `IMGUI_DISABLE_OBSOLETE_FUNCTIONS` `Catalyst.Common.props`'ta | MIT (`src/imgui/LICENSE.txt`) |
| cgltf | 1.15 | Header-only (`CGLTF_IMPLEMENTATION`: `Renderer/ModelLoader.cpp`) | `include/cgltf/` | https://github.com/jkuhlmann/cgltf/releases/tag/v1.15 | MIT (`include/cgltf/LICENSE`) |
| MikkTSpace | `3e895b4` (master) | Kaynak (`mikktspace.c`) | `src/mikktspace/` (include: `<mikktspace/mikktspace.h>`) | https://github.com/mmikk/MikkTSpace | zlib (dosya başlığında) |
| Vulkan-Headers | `vulkan-sdk-1.4.363.0` | Header-only (yalnızca C başlıkları; `.hpp`/`.cppm` alınmadı) | `include/vulkan/`, `include/vk_video/` | https://github.com/KhronosGroup/Vulkan-Headers/releases/tag/vulkan-sdk-1.4.363.0 | Apache-2.0 veya MIT (`include/vulkan/LICENSE.md`, `Apache-2.0.txt`, `MIT.txt`) |
| volk | `vulkan-sdk-1.4.363.0` | Kaynak (`volk.c`, engine projesinde) — Vulkan fonksiyonlarını çalışma zamanında yükler; `VK_NO_PROTOTYPES` ve `VK_USE_PLATFORM_WIN32_KHR` engine projesinde tanımlı | `src/volk/` (include: `<volk/volk.h>`) | https://github.com/zeux/volk/releases/tag/vulkan-sdk-1.4.363.0 | MIT (`src/volk/LICENSE.md`) |
| Vulkan Memory Allocator | 3.5.0 | Header-only (`VMA_IMPLEMENTATION`: `RHI/Vulkan/VKMemoryAllocator.cpp`; ayarlar `RHI/Vulkan/VKCommon.h`'ta) | `include/vma/` | https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/releases/tag/v3.5.0 | MIT (`include/vma/LICENSE.txt`) |
| stb_image_write | 1.19 (master `6b5799b`) | Header-only (`STB_IMAGE_WRITE_IMPLEMENTATION`: `sandbox/RenderTests.cpp`) | `include/stb/` | https://github.com/nothings/stb | Public domain / MIT (dosya sonunda) |
| EnTT | 3.16.0 | Header-only, tek başlık (yalnızca motorun içinde: `engine/src/Scene/SceneData.h`; kullanıcı başlıkları görmez) | `include/entt/entt.hpp` | https://github.com/skypjack/entt/releases/tag/v3.16.0 (`single_include/entt/entt.hpp`) | MIT (`include/entt/LICENSE`) |
| yaml-cpp | 0.9.0 | Kaynak (`src/` altındaki bütün `.cpp`'ler engine projesinde; motor DLL'i dışa açar (`yaml_cpp_EXPORTS`), diğer projeler içeri alır; yalnızca motorun içinde kullanılır: `engine/src/Serialization`, `Asset`; kullanıcı başlıkları görmez) | `include/yaml-cpp/`, `src/yaml-cpp/` | https://github.com/jbeder/yaml-cpp/releases/tag/yaml-cpp-0.9.0 | MIT (`src/yaml-cpp/LICENSE`) |
| ImGuizmo | `105e4fde45` (master, 2026-10-10) | Kaynak (`ImGuizmo.cpp` engine projesinde, ImGui ile aynı DLL'de ve aynı `IMGUI_API` ile; ImGui 1.93 ile uyumlu ilk commit) | `src/imguizmo/` (include: `<imguizmo/ImGuizmo.h>`) | https://github.com/CedricGuillemet/ImGuizmo (`src/ImGuizmo.h`, `src/ImGuizmo.cpp`) | MIT (`src/imguizmo/LICENSE`) |
| DirectX 12 başlıkları | `D3D12_SDK_VERSION` 620 | Header-only | `include/d3dx12/` | Bkz. not | Bkz. not |
| Jolt Physics | 5.7.0 | Kaynak, kendi statik kütüphane projesiyle (`projects/Jolt/Jolt.vcxproj`: `Jolt.cmake`'in temel `JOLT_PHYSICS_SRC_FILES` listesindeki 130 `.cpp`; ObjectStream ve GPU compute derlenmez). Statik `.lib` motor DLL'ine linklenir; yalnızca motorun içinde kullanılır (`engine/src/Physics/PhysicsWorld.cpp`; kullanıcı başlıkları görmez). Define'lar `Catalyst.Common.props`'ta: Debug'da `JPH_DEBUG;JPH_ENABLE_ASSERTS`, Release/Dist'te yok (`JPH_DEBUG_RENDERER`, `JPH_PROFILE_ENABLED`, `JPH_DOUBLE_PRECISION` kapalı) | `src/Jolt/` (orijinal `Jolt/` klasörünün tamamı; `Hair` kodu `Shaders/` başlıklarını include ettiği için o da var; include: `<Jolt/Jolt.h>`) | https://github.com/jrouwe/JoltPhysics/releases/tag/v5.7.0 | MIT (`src/Jolt/LICENSE`) |
| miniaudio | 0.11.26 | Header-only (`MINIAUDIO_IMPLEMENTATION` ve stb_vorbis'in derlendiği tek dosya: `engine/src/Audio/MiniaudioImpl.cpp`, uyarılar kapalı; ayar define'ları `engine/src/Audio/Miniaudio.h`'ta: `MA_NO_RESOURCE_MANAGER`, `MA_NO_ENCODING`, `MA_NO_GENERATION`, miniaudio her yerde bu başlıktan include edilir; yalnızca motorun içinde, kullanıcı başlıkları görmez) | `include/miniaudio/miniaudio.h`, `include/miniaudio/extras/stb_vorbis.c` (Ogg Vorbis çözücüsü, stb_vorbis 1.22, miniaudio'nun extras klasöründen) | https://github.com/mackron/miniaudio/tree/0.11.26 (`miniaudio.h`, `extras/stb_vorbis.c`) | Public domain (Unlicense) ya da MIT-0 (`include/miniaudio/LICENSE`); stb_vorbis public domain / MIT (dosya sonunda) |
| msdf-atlas-gen | 1.4 | Kaynak, `msdf` statik kütüphane projesinde (`projects/msdf/msdf.vcxproj`, msdfgen ve FreeType ile birlikte; `main.cpp` alınmadı, JSON/CSV/Artery/Shadron/PNG dışa aktarımı derlenmez). Yazı tipinden MSDF atlası üretir; yalnızca motorun içinde kullanılır (`engine/src/GameUI/FontAtlas.cpp`; kullanıcı başlıkları görmez). Define'lar `Catalyst.Common.props`'ta (`CatalystMsdfDefines`); kütüphane Debug'da da optimize derlenir | `src/msdf-atlas-gen/` (include: `<msdf-atlas-gen/msdf-atlas-gen.h>`) | https://github.com/Chlumsky/msdf-atlas-gen/releases/tag/v1.4 | MIT (`src/msdf-atlas-gen/LICENSE.txt`) |
| msdfgen | 1.13 | Kaynak, `msdf` projesinde (`core/*.cpp`, `ext/import-font.cpp`, `ext/resolve-shape-geometry.cpp`; SVG/PNG/Skia yok: `MSDFGEN_DISABLE_SVG`, `MSDFGEN_DISABLE_PNG`) | `src/msdfgen/` (yalnızca `core/`, `ext/`, `msdfgen.h`, `msdfgen-ext.h`; include: `<msdfgen.h>`) | https://github.com/Chlumsky/msdfgen/releases/tag/v1.13 | MIT (`src/msdfgen/LICENSE.txt`) |
| FreeType | 2.15.0 | Kaynak, `msdf` projesinde (FreeType'ın kendi `builds/windows/vc2010` projesindeki kaynak listesi, `FT2_BUILD_LIBRARY`; varsayılan `ftoption.h`/`ftmodule.h`). Yalnızca msdfgen yazı tipi dosyalarını okumak için kullanır | `src/freetype/` (`include/`, `src/` (araçlar, derleme betikleri, `bzip2`/`gxvalid`/`otvalid` modülleri alınmadı), `builds/windows/ftdebug.c`, `ftsystem.c`) | https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.xz | FreeType License (FTL) ya da GPLv2, FTL seçildi (`src/freetype/LICENSE.TXT`, `docs/FTL.TXT`) |

Editörün yazı tipleri `third_party/` altında değil, editörün kendi kaynaklarında durur (`editor/resources/fonts/`, lisansları yanında):
Inter 4.1 (`InterVariable.ttf`, SIL OFL 1.1, https://github.com/rsms/inter/releases/tag/v4.1) ve Font Awesome 6.7.2 Free Solid
(`fa-solid-900.ttf`, font lisansı SIL OFL 1.1, https://github.com/FortAwesome/Font-Awesome/releases/tag/6.7.2). İkon kodları
(`editor/src/UI/IconsFontAwesome6.h`) fontun kendisinden `tools/GenerateIconHeader.py` ile üretilir. Oyun arayüzünün
varsayılan yazı tipi de aynı Inter 4.1'dir: motorun kendi varlıklarında durur (`engine/assets/fonts/Inter.ttf`, lisansı yanında).

Vulkan SDK (LunarG) derleme için **gerekmez**: başlıklar yukarıda, yükleyici (`vulkan-1.dll`) GPU sürücüsüyle gelir.
SDK yalnızca geliştirme makinesinde validation katmanı (`VK_LAYER_KHRONOS_validation`), vkconfig ve vulkaninfo için
kurulur (Faz 4'te 1.4.363.1 kullanıldı). Kurulu değilse motor uyarı verip validation'sız çalışır.

Örnek modeller `third_party/` altında değil, kullanıldıkları projede durur: `sandbox/assets/models/<Model>/` (lisansı ve
kaynağı yanındaki `LICENSE.md`/`README.md`'de). Depoya yalnızca serbest lisanslı (CC0/CC-BY) modeller girer;
örneğin Khronos'un DamagedHelmet'i ticari kullanımı yasaklayan CC-BY-NC içerdiği için `.gitignore`'dadır.

## Yamalar

Üçüncü parti koda yapılan her değişiklik burada listelenir ve kodda `CATALYST PATCH` yorumuyla işaretlenir.
Kütüphane güncellenirken yamanın hâlâ gerekip gerekmediği kontrol edilmeli (`tests/RHI/ShaderMatrixLayoutTests.cpp` bunu yakalar).

| Kütüphane | Dosya | Sorun | Yama |
|---|---|---|---|
| SPIRV-Cross | `src/spirv_cross/spirv_glsl.cpp` (`access_chain_internal`) | `emit_push_constant_as_uniform_buffer` açıkken push constant bloğu gerçek bir UBO olarak `layout(row_major)` ile yazılıyor, ama erişim kodu bloğu "layout'u kapalı düz struct" sanıp row-major matrisleri bir kez daha transpoze ediyordu. Sonuç: push constant'taki matrisler GLSL'de ters (transpoze) kullanılıyordu. | `is_push_constant_emulated` koşuluna `!options.emit_push_constant_as_uniform_buffer` eklendi. |
