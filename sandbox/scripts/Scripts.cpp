// Sandbox'ın oyun kodu (Behaviour'lar). Bu dosya sandbox.vcxproj'da oyun kodunun ortamıyla derlenir: include
// yolunda yalnızca motorun kullanıcı başlıkları (engine/include) var. Buradaki bir script motorun iç başlığına,
// GLM'e, EnTT'ye ya da bir grafik API'sine ihtiyaç duyarsa sandbox derlenmez (roadmap 5 bitti kriteri, ilke 12).
#include "Bobber.h"
#include "LightPulse.h"
#include "Rotator.h"

#if defined(GLM_VERSION) || defined(ENTT_VERSION_MAJOR) || defined(SPDLOG_VERSION) || defined(IMGUI_VERSION) || defined(VK_HEADER_VERSION)
	#error "Oyun kodu üçüncü parti bir kütüphaneyi görüyor."
#endif
