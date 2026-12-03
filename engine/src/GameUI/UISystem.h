#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Entity.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace Catalyst {
	class Scene;
	struct Canvas;

	// Bir canvas'ın yerleşimi.
	struct UICanvasLayout {
		Entity entity;
		bool worldSpace = false;
		float scale = 1.0f;				// ekran canvas'ı: bir UI pikseli kaç ekran pikseli
		glm::vec2 size{ 0.0f };			// canvas'ın UI uzayındaki boyutu
		glm::mat3 toScreen{ 1.0f };		// ekran canvas'ı: canvas UI uzayı -> ekran pikseli
		glm::mat4 toWorld{ 1.0f };		// dünya canvas'ı: canvas UI uzayı -> dünya (birim)
		int32_t sortOrder = 0;
		uint32_t firstElement = 0;
		uint32_t elementCount = 0;
	};

	// Bir arayüz öğesinin yerleşimi: kendi dikdörtgeni (sol üst köşe orijin, UI pikseli) ve canvas'a dönüşümü.
	struct UIElementLayout {
		Entity entity;
		uint32_t canvas = 0;
		glm::mat3 toCanvas{ 1.0f };		// öğenin yerel noktası -> canvas UI uzayı (2D afin, homojen)
		glm::vec2 size{ 0.0f };
		uint32_t depth = 0;				// canvas'ın altındaki derinlik (canvas'ın kendisi 0)
	};

	struct UILayout {
		glm::vec2 screenSize{ 0.0f };
		std::vector<UICanvasLayout> canvases;	// çizim sırasıyla: sortOrder küçükten büyüğe
		std::vector<UIElementLayout> elements;	// canvas canvas; her canvas'ta hiyerarşi sırasıyla (parent önce)

		CATALYST_API const UIElementLayout* find(Entity entity) const;
	};

	// Oyun arayüzünün (Catalyst/Scene/UI.h) motor tarafı: yerleşim, buton girdisi, tıklama testi. Çizim UIRenderer'da.
	class CATALYST_API UISystem {
	public:
		enum class PickMode : uint8_t {
			Raycast,		// oyundaki gibi: yalnızca fareyi yakalayanlar (raycastTarget, butonlar)
			AnyGraphic,		// editör: görünen her öğe (resim, yazı, buton)
		};

		// Bir UI pikseli kaç ekran pikseli (ekran canvas'ları).
		static float computeCanvasScale(const Canvas& canvas, glm::vec2 screenSize);

		// Sahnedeki aktif kök canvas'ların (üstünde başka Canvas olmayan) ve altlarındaki RectTransform'lu öğelerin
		// yerleşimi. screenSize: oyun görüntüsünün boyutu (piksel).
		static void computeLayout(Scene& scene, glm::vec2 screenSize, UILayout& out);

		// Play'de, script'lerden önce: yerleşimi RectTransform'lara yazar (getRectSize, containsScreenPoint), butonların
		// durumunu fareye, klavyeye ve gamepad'e göre günceller (wasClicked bu frame'in script'lerinde görünür).
		static void update(Scene& scene, glm::vec2 screenSize);

		// Ekrandaki noktanın altındaki en üstteki öğe. viewProjection verilirse dünya canvas'ları da (kameradan ışınla)
		// denenir; ekran canvas'ları her zaman öndedir. Yoksa geçersiz entity.
		static Entity hitTest(const UILayout& layout, glm::vec2 screenPoint, PickMode mode, const glm::mat4* viewProjection = nullptr);

		// Öğenin dört köşesi (sol üst, sağ üst, sağ alt, sol alt) ekran pikselinde (ekran canvas'ları).
		static std::optional<std::array<glm::vec2, 4>> getScreenCorners(const UILayout& layout, const UIElementLayout& element);

		// Yardımcılar
		static glm::vec2 transformPoint(const glm::mat3& matrix, glm::vec2 point) { return glm::vec2(matrix * glm::vec3(point, 1.0f)); }
	};
}
