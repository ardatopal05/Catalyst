#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Export.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Vector2.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>
#include <string>

// Oyun arayüzü (UI): menüler, skor, can barı, butonlar. Kameradan bağımsız, ekranın üstüne çizilen 2D öğeler.
//
//   Canvas        : arayüzün kökü. Altındaki (çocuk) nesneler onun öğeleridir.
//   RectTransform : bir öğenin dikdörtgeni: parent'ının neresine yapışık, ne büyüklükte.
//   UIImage       : düz renkli ya da resimli dikdörtgen (panel, ikon, bar).
//   UIText        : yazı.
//   UIButton      : tıklanabilir öğe; aynı nesnedeki UIImage'ın rengini fareye göre değiştirir.
//
// Koordinatlar ekrandaki gibi: sol üst köşe (0, 0), +X sağa, +Y aşağı. Birim "UI pikseli": Canvas'ın referans
// çözünürlüğünde (varsayılan 1920x1080) bir ekran pikseli. Ekran büyüyüp küçülünce arayüz onunla birlikte ölçeklenir.
// Öğeler hiyerarşideki sırayla çizilir: alttaki (sonraki) öğe üsttedir, çocuklar parent'ın üstündedir.
//
//   // Skoru yazdır, butona basılınca oyunu başlat:
//   Entity scoreLabel;    // Inspector'dan atanır
//   Entity startButton;
//   void onUpdate(Timestep) override {
//       scoreLabel.getComponent<UIText>()->text = std::format("Skor: {}", score);
//       if (startButton.getComponent<UIButton>()->wasClicked())
//           startGame();
//   }

namespace Catalyst {
	class UISystem;

	enum class CanvasRenderMode : uint8_t {
		ScreenSpace,	// ekranın üstünde (menü, skor, can barı)
		WorldSpace,		// sahnede bir yüzey gibi, nesnenin konumunda ve dönüşüyle (tabela, karakterin üstündeki isim)
	};

	enum class CanvasScaleMode : uint8_t {
		ScaleWithScreenSize,	// referenceResolution'a göre ölçeklenir: her ekran boyutunda aynı yerleşim
		ConstantPixelSize,		// bir UI pikseli = scaleFactor ekran pikseli (ekran büyüyünce arayüz büyümez)
	};

	// Arayüzün kökü. Altındaki nesnelerin RectTransform'ları bu canvas'a göre yerleşir. Sahnede birden fazla olabilir
	// (sortOrder'ı büyük olan üstte).
	struct Canvas {
		CanvasRenderMode renderMode = CanvasRenderMode::ScreenSpace;
		CanvasScaleMode scaleMode = CanvasScaleMode::ScaleWithScreenSize;
		Vector2 referenceResolution{ 1920.0f, 1080.0f };	// arayüzün tasarlandığı ekran boyutu
		float matchWidthOrHeight = 0.5f;	// ScaleWithScreenSize: 0 genişliğe, 1 yüksekliğe uyar (arası karışık)
		float scaleFactor = 1.0f;			// ConstantPixelSize: bir UI pikseli kaç ekran pikseli
		int32_t sortOrder = 0;				// büyük olan üstte çizilir ve tıklamayı önce alır
		float pixelsPerUnit = 100.0f;		// WorldSpace: bir dünya birimi kaç UI pikseli (canvas'ın boyutu RectTransform'unda)

		// Şu anki ölçek: bir UI pikseli kaç ekran pikseli (son yerleşimde; WorldSpace'te 1).
		float getScale() const { return m_scale; }
	private:
		friend class UISystem;
		float m_scale = 1.0f;
	};

	namespace Detail {
		// RectTransform'un son yerleşimde hesaplanan hali (motor yazar).
		struct UIRectState {
			float matrix[6] = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };	// öğenin yerel noktası -> ekran pikseli (2x3, sütunlar)
			float width = 0.0f, height = 0.0f;
			bool valid = false;		// yerleşimde yer aldı (aktif ve bir ekran canvas'ının altında)
		};

		// Butonun oyundaki durumu (motor tutar). Kopyalanmaz: kopya (Play, instantiate) baştan başlar.
		struct UIButtonState {
			bool hovered = false;	// fare üstünde
			bool selected = false;	// klavye / gamepad ile seçili
			bool pressed = false;
			bool clicked = false;	// bu frame

			UIButtonState() = default;
			UIButtonState(const UIButtonState&) {}
			UIButtonState& operator=(const UIButtonState&) { return *this; }
		};
	}

	// Bir arayüz öğesinin dikdörtgeni, parent'ının dikdörtgenine göre (parent'ı yoksa canvas'a göre).
	//
	// anchorMin / anchorMax: öğenin parent'ın hangi noktasına yapışık olduğu (0..1; (0, 0) sol üst, (1, 1) sağ alt).
	//   İkisi aynıysa öğe o noktaya yapışır ve boyutu size'dır:
	//     anchor (0.5, 0.5), position (0, 0), size (300, 80)       -> ortada 300x80
	//     anchor (1, 0), pivot (1, 0), position (-20, 20)          -> sağ üst köşeden 20 piksel içeride
	//   Farklıysa öğe o eksende parent'la birlikte esner; size esneyen alana eklenir:
	//     anchorMin (0, 0), anchorMax (1, 1), size (0, 0)          -> parent'ı tamamen kaplar
	//     anchorMin (0, 1), anchorMax (1, 1), pivot (0.5, 1), size (-40, 100)
	//                                                              -> altta, kenarlardan 20 boşluklu, 100 yüksekliğinde şerit
	// pivot: öğenin kendi dayanak noktası (0..1); position bu noktanın anchor'dan uzaklığıdır, döndürme ve ölçek de
	// bu noktanın etrafında olur.
	struct RectTransform {
		Vector2 anchorMin{ 0.5f, 0.5f };
		Vector2 anchorMax{ 0.5f, 0.5f };
		Vector2 pivot{ 0.5f, 0.5f };
		Vector2 position{ 0.0f, 0.0f };		// UI pikseli, +Y aşağı
		Vector2 size{ 100.0f, 100.0f };		// UI pikseli
		float rotation = 0.0f;				// derece, saat yönünde
		Vector2 scale{ 1.0f, 1.0f };

		// Öğenin gerçek boyutu (UI pikseli): esneyen öğelerde parent'a göre hesaplanan. Son yerleşimden (bir önceki frame).
		CATALYST_API Vector2 getRectSize() const;
		// Ekrandaki bir nokta (ekran pikseli, Input::getMousePosition gibi) öğenin içinde mi. Ekran canvas'larında.
		CATALYST_API bool containsScreenPoint(const Vector2& point) const;
		// Öğenin merkezinin ekrandaki yeri (ekran pikseli).
		CATALYST_API Vector2 getScreenCenter() const;
		// Öğe yerleşimde mi (aktif ve bir ekran canvas'ının altında, en az bir kez çizildi).
		bool isLaidOut() const { return m_state.valid; }

		// Hazır yerleşimler: anchor ve pivot'u ayarlar (konum ve boyut aynı kalır).
		//   setAnchors({ 0.0f, 1.0f })                 -> sol alt köşeye yapışık
		//   setAnchors({ 0.0f, 0.0f }, { 1.0f, 1.0f })  -> parent'ı kaplar (stretch)
		void setAnchors(const Vector2& anchor) { anchorMin = anchorMax = pivot = anchor; }
		void setAnchors(const Vector2& min, const Vector2& max) {
			anchorMin = min;
			anchorMax = max;
			pivot = { (min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f };
		}
	private:
		friend class UISystem;
		Detail::UIRectState m_state;
	};

	// Düz renkli ya da resimli dikdörtgen: panel, arka plan, ikon, can barı.
	//
	//   UIImage* bar = healthBar.getComponent<UIImage>();
	//   bar->fillAmount = health / maxHealth;   // soldan sağa doluluk
	//   bar->color = health < 30.0f ? Color::red : Color::green;
	struct UIImage {
		Color color = Color::white;		// resim varsa onunla çarpılır
		Texture texture;				// boşsa düz renk
		bool preserveAspect = false;	// resim oranı bozulmadan dikdörtgene sığdırılır
		float cornerRadius = 0.0f;		// yuvarlak köşeler (UI pikseli)
		float fillAmount = 1.0f;		// 0..1: soldan sağa ne kadarı çizilir
		bool raycastTarget = true;		// fareyi yakalar: arkasındaki butonlara tıklanmaz
	};

	enum class TextAlignment : uint8_t { Left, Center, Right };
	enum class TextVerticalAlignment : uint8_t { Top, Middle, Bottom };

	// Yazı. Dikdörtgenin (RectTransform) içine yerleşir; wrap açıksa uzun satırlar kelime kelime alta kayar.
	//
	//   getComponent<UIText>()->text = std::format("Can: {}", health);
	struct UIText {
		std::string text;
		Font font;						// boşsa hazır yazı tipi (Font::defaultFont())
		float fontSize = 36.0f;			// UI pikseli
		Color color = Color::white;
		TextAlignment alignment = TextAlignment::Left;
		TextVerticalAlignment verticalAlignment = TextVerticalAlignment::Top;
		bool wrap = true;				// genişliğe sığmayan satırlar alta kayar
		float lineSpacing = 1.0f;		// satır aralığı çarpanı
		float outlineWidth = 0.0f;		// dış çizgi kalınlığı (UI pikseli; en fazla yazı boyunun ~%8'i)
		Color outlineColor = Color::black;
		bool raycastTarget = false;		// fareyi yakalar
	};

	// Tıklanabilir öğe. Aynı nesnedeki UIImage'ın rengi duruma göre bu renklerle çarpılır. Fareyle tıklanır; klavye ve
	// gamepad ile de kullanılır: ok tuşları / D-pad / sol çubuk butonlar arasında gezer, Enter / Boşluk / gamepad A tıklar.
	//
	//   if (getComponent<UIButton>()->wasClicked()) ...
	struct UIButton {
		bool interactable = true;		// false: tıklanmaz, disabledColor ile çizilir
		Color normalColor = Color::white;
		Color hoverColor{ 0.85f, 0.85f, 0.85f, 1.0f };		// fare üstünde ya da seçili
		Color pressedColor{ 0.65f, 0.65f, 0.65f, 1.0f };
		Color disabledColor{ 0.55f, 0.55f, 0.55f, 0.6f };

		// Bu frame tıklandı mı (fare butonun üstünde bırakıldı ya da seçiliyken Enter / Boşluk / gamepad A).
		bool wasClicked() const { return m_state.clicked; }
		// Fare üstünde ya da klavye / gamepad ile seçili.
		bool isHovered() const { return m_state.hovered || m_state.selected; }
		// Basılı tutuluyor.
		bool isPressed() const { return m_state.pressed; }
		// O anki durumun rengi (UIImage'ın rengiyle çarpılan).
		CATALYST_API Color getCurrentColor() const;
	private:
		friend class UISystem;
		Detail::UIButtonState m_state;
	};

	template<>
	struct Detail::ComponentIdOf<Canvas> {
		static constexpr ComponentId value = ComponentId::Canvas;
	};

	template<>
	struct Detail::ComponentIdOf<RectTransform> {
		static constexpr ComponentId value = ComponentId::RectTransform;
	};

	template<>
	struct Detail::ComponentIdOf<UIImage> {
		static constexpr ComponentId value = ComponentId::UIImage;
	};

	template<>
	struct Detail::ComponentIdOf<UIText> {
		static constexpr ComponentId value = ComponentId::UIText;
	};

	template<>
	struct Detail::ComponentIdOf<UIButton> {
		static constexpr ComponentId value = ComponentId::UIButton;
	};
}
