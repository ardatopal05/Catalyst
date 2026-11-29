// Editöre geçici olarak gömülü script'ler (Faz 8'de GameModule ile kalkar). Oyun kodunun ortamında derlenir: include
// yolunda yalnızca motorun kullanıcı başlıkları (engine/include).
#include "Rotator.h"

#if defined(GLM_VERSION) || defined(ENTT_VERSION_MAJOR) || defined(SPDLOG_VERSION) || defined(IMGUI_VERSION) || defined(VK_HEADER_VERSION)
	#error "Oyun kodu üçüncü parti bir kütüphaneyi görüyor."
#endif
