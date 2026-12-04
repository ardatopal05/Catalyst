#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Core/Input/GameInput.h"
#include "Core/Input/InputState.h"
#include "GameUI/FontAtlas.h"
#include "GameUI/TextLayout.h"
#include "GameUI/UISystem.h"
#include "Serialization/SceneSerializer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using namespace Catalyst;

// Oyun arayüzü (roadmap 9.6): yazı tipi atlası, yazı yerleşimi, RectTransform yerleşimi, isabet testi, butonların girdisi.

namespace {
	std::vector<uint8_t> readInter() {
		std::ifstream file(std::filesystem::path(CATALYST_TEST_REPO_DIR) / "engine/assets/fonts/Inter.ttf", std::ios::binary);
		return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
	}

	// Testlerin yazı tipi: az harfle (Debug'da da hızlı) bir kez üretilir. 'x' bilerek yok ('?' ile çizilmeli).
	const FontData& testFont() {
		static const std::shared_ptr<FontData> font = [] {
			const std::vector<uint8_t> bytes = readInter();
			std::vector<uint32_t> codepoints;
			for (const char c : std::string_view("AVTabcdeilmnorstuy?.,0123456789 "))
				codepoints.push_back(static_cast<unsigned char>(c));
			for (const uint32_t extra : { 0x15Fu, 0x11Fu, 0x131u, 0xA0u })	// ş ğ ı, bölünmez boşluk
				codepoints.push_back(extra);
			std::string error;
			std::shared_ptr<FontData> generated = FontAtlas::generate(bytes, &error, codepoints);
			if (!generated)
				FAIL("yazı tipi üretilemedi: " << error);
			return generated;
		}();
		return *font;
	}

	TextLayoutResult layout(std::string_view text, TextLayoutSettings settings) {
		TextLayoutResult result;
		layoutText(testFont(), text, settings, result);
		return result;
	}

	// Ekran canvas'ı ve altında bir öğe.
	Entity addElement(Scene& scene, Entity parent, const char* name, Vector2 anchorMin, Vector2 anchorMax, Vector2 pivot, Vector2 position, Vector2 size) {
		const Entity entity = scene.createEntity(name, parent);
		RectTransform& rect = entity.addComponent<RectTransform>();
		rect.anchorMin = anchorMin;
		rect.anchorMax = anchorMax;
		rect.pivot = pivot;
		rect.position = position;
		rect.size = size;
		return entity;
	}

	Entity addCanvas(Scene& scene, const char* name, Vector2 reference = { 800.0f, 600.0f }) {
		const Entity entity = scene.createEntity(name);
		Canvas& canvas = entity.addComponent<Canvas>();
		canvas.referenceResolution = reference;
		entity.addComponent<RectTransform>();
		return entity;
	}

	// Testin sonunda girdi ve yönlendirme varsayılana döner.
	struct InputScope {
		InputScope() {
			GameInput::setRouting(true);
			InputState::getGlobal().releaseAll();
			InputState::getGlobal().beginFrame();
		}
		~InputScope() {
			InputState::getGlobal().releaseAll();
			InputState::getGlobal().beginFrame();
			InputState::getGlobal().setGamepad(0, false);
			InputState::getGlobal().setGamepadSimulated(0, false);
			GameInput::setRouting(true);
		}
		// Yeni frame: önceki frame'in "basıldı/bırakıldı" bayrakları sıfırlanır.
		static void nextFrame() { InputState::getGlobal().beginFrame(); }
	};

	bool near(Vector2 a, Vector2 b, float epsilon = 0.01f) {
		return std::abs(a.x - b.x) < epsilon && std::abs(a.y - b.y) < epsilon;
	}
}

TEST_SUITE("GameUI") {
	TEST_CASE("UTF-8: Türkçe harfler, 3 ve 4 baytlık karakterler, bozuk baytlar") {
		std::vector<uint32_t> out;
		decodeUtf8("aĞş€\xF0\x9F\x98\x80", out);
		CHECK(out == std::vector<uint32_t>{ 'a', 0x11E, 0x15F, 0x20AC, 0x1F600 });
		decodeUtf8("a\xFF" "b", out);
		CHECK(out == std::vector<uint32_t>{ 'a', 0xFFFD, 'b' });
		decodeUtf8("a\xC3", out);	// yarım kalan karakter
		CHECK(out == std::vector<uint32_t>{ 'a', 0xFFFD });
		decodeUtf8("\xC3(", out);	// devam baytı değil
		CHECK(out == std::vector<uint32_t>{ 0xFFFD, '(' });
		decodeUtf8("", out);
		CHECK(out.empty());
	}

	TEST_CASE("yazı tipi atlası: harfler, ölçüler, UV'ler") {
		const FontData& font = testFont();
		CHECK(font.glyphs.size() == 36);
		CHECK(font.atlasWidth > 0);
		CHECK(font.atlasHeight > 0);
		CHECK(font.pixels.size() == static_cast<size_t>(font.atlasWidth) * font.atlasHeight * 4);
		CHECK(font.ascender > 0.5f);
		CHECK(font.descender < 0.0f);
		CHECK(font.lineHeight >= font.ascender - font.descender - 0.01f);
		CHECK(std::is_sorted(font.glyphs.begin(), font.glyphs.end(), [](const FontGlyph& a, const FontGlyph& b) { return a.codepoint < b.codepoint; }));
		CHECK(std::is_sorted(font.kerning.begin(), font.kerning.end(), [](const FontKerningPair& a, const FontKerningPair& b) { return a.key < b.key; }));

		const FontGlyph* a = font.findGlyph('A');
		REQUIRE(a != nullptr);
		CHECK(a->hasShape());
		CHECK(a->advance > 0.3f);
		CHECK(a->top > 0.5f);
		CHECK((a->u0 >= 0.0f && a->u1 <= 1.0f && a->u0 < a->u1));
		CHECK((a->v0 >= 0.0f && a->v1 <= 1.0f && a->v0 < a->v1));
		const FontGlyph* space = font.findGlyph(' ');
		REQUIRE(space != nullptr);
		CHECK_FALSE(space->hasShape());
		CHECK(space->advance > 0.1f);
		CHECK(font.findGlyph(0x15F) != nullptr);	// ş
		CHECK(font.findGlyph('x') == nullptr);
		CHECK(font.getKerning('x', 'y') == 0.0f);

		// Atlas boş değil: harflerin içi (alfa 0.5 üstü: kenarın içi) ve dışı var.
		size_t inside = 0, outside = 0;
		for (size_t i = 3; i < font.pixels.size(); i += 4) {
			inside += font.pixels[i] > 128 ? 1 : 0;
			outside += font.pixels[i] < 128 ? 1 : 0;
		}
		CHECK(inside > 100);
		CHECK(outside > 100);
	}

	TEST_CASE("değişken yazı tipi: kalınlık ekseni ve aralığı; kalın harfler daha geniş") {
		const std::vector<uint8_t> bytes = readInter();
		const std::vector<uint32_t> codepoints = { 'H', 'm', 'o' };
		const std::shared_ptr<FontData> regular = FontAtlas::generate(bytes, nullptr, codepoints);
		const std::shared_ptr<FontData> bold = FontAtlas::generate(bytes, nullptr, codepoints, 800.0f);
		const std::shared_ptr<FontData> clamped = FontAtlas::generate(bytes, nullptr, codepoints, 5000.0f);
		REQUIRE(regular);
		REQUIRE(bold);
		REQUIRE(clamped);
		CHECK(regular->weightMin == 100.0f);
		CHECK(regular->weightMax == 900.0f);
		CHECK(regular->weight == regular->weightDefault);
		CHECK(bold->weight == 800.0f);
		CHECK(clamped->weight == 900.0f);
		CHECK(bold->findGlyph('m')->advance > regular->findGlyph('m')->advance + 0.02f);
		CHECK(clamped->findGlyph('o')->advance > bold->findGlyph('o')->advance);
	}

	TEST_CASE("yazı tipi: bozuk ya da bulunamayan dosya hata verir") {
		std::string error;
		const std::vector<uint8_t> garbage(64, 0x5A);
		CHECK(FontAtlas::generate(garbage, &error) == nullptr);
		CHECK_FALSE(error.empty());

		error.clear();
		CHECK(FontAtlas::import(std::filesystem::temp_directory_path() / "CatalystUITests-yok.ttf", {}, &error) == nullptr);
		CHECK_FALSE(error.empty());
	}

	TEST_CASE("yazı yerleşimi: tek satır, satır sonu, sekme") {
		TextLayoutSettings settings;
		settings.fontSize = 40.0f;
		settings.boxSize = { 1000.0f, 200.0f };
		const FontData& font = testFont();

		const TextLayoutResult single = layout("AV To", settings);
		CHECK(single.lineCount == 1);
		CHECK(single.quads.size() == 4);	// boşluğun dörtgeni yok
		CHECK(single.size.y == doctest::Approx((font.ascender - font.descender) * 40.0f));
		CHECK(single.size.x > 40.0f);
		// Harfler satır tabanına göre: üst kenarlar yazının üstünden aşağıda, alt kenarlar yaklaşık satır tabanında.
		const float baseline = font.ascender * 40.0f;
		for (const TextGlyphQuad& quad : single.quads) {
			CHECK(quad.min.y >= -1.0f);
			CHECK(quad.max.y <= baseline + font.distanceRange / font.atlasEmSize * 40.0f + 0.5f);
			CHECK(quad.min.x < quad.max.x);
		}
		CHECK(single.quads[0].min.x < single.quads[1].min.x);

		const TextLayoutResult lines = layout("ab\ncd\r\ne", settings);
		CHECK(lines.lineCount == 3);
		CHECK(lines.quads.size() == 5);
		const float lineHeight = font.lineHeight * 40.0f;
		CHECK(lines.quads[2].min.y - lines.quads[0].min.y == doctest::Approx(lineHeight).epsilon(0.05));

		// Sekme dört boşluk.
		const TextLayoutResult tab = layout("a\tb", settings);
		const TextLayoutResult spaces = layout("a    b", settings);
		REQUIRE(tab.quads.size() == 2);
		REQUIRE(spaces.quads.size() == 2);
		CHECK(tab.quads[1].min.x == doctest::Approx(spaces.quads[1].min.x));

		// Atlasta olmayan harf '?' ile.
		const TextLayoutResult missing = layout("x", settings);
		const TextLayoutResult question = layout("?", settings);
		REQUIRE(missing.quads.size() == 1);
		REQUIRE(question.quads.size() == 1);
		CHECK(missing.quads[0].uvMin.x == question.quads[0].uvMin.x);

		CHECK(layout("", settings).quads.empty());
		settings.fontSize = 0.0f;
		CHECK(layout("abc", settings).quads.empty());
	}

	TEST_CASE("yazı yerleşimi: kelime kaydırma ve sığmayan kelime") {
		TextLayoutSettings settings;
		settings.fontSize = 30.0f;
		const float wordWidth = layout("bebek", settings).size.x;
		settings.boxSize = { wordWidth * 1.5f, 400.0f };
		const TextLayoutResult wrapped = layout("bebek bebek bebek", settings);
		CHECK(wrapped.lineCount == 3);
		for (const TextGlyphQuad& quad : wrapped.quads)
			CHECK(quad.max.x <= settings.boxSize.x + 2.0f);
		CHECK(wrapped.size.x <= settings.boxSize.x + 0.01f);

		settings.wrap = false;
		CHECK(layout("bebek bebek bebek", settings).lineCount == 1);

		// Tek başına sığmayan kelime harf harf bölünür.
		settings.wrap = true;
		settings.boxSize = { wordWidth * 0.5f, 400.0f };
		const TextLayoutResult split = layout("bebek", settings);
		CHECK(split.lineCount >= 2);
		CHECK(split.quads.size() == 5);
	}

	TEST_CASE("yazı yerleşimi: yatay ve dikey hizalama") {
		TextLayoutSettings settings;
		settings.fontSize = 30.0f;
		settings.boxSize = { 600.0f, 300.0f };
		const float width = layout("ab", settings).size.x;
		const TextLayoutResult left = layout("ab", settings);
		settings.alignment = TextAlignment::Center;
		const TextLayoutResult center = layout("ab", settings);
		settings.alignment = TextAlignment::Right;
		const TextLayoutResult right = layout("ab", settings);
		REQUIRE((left.quads.size() == 2 && center.quads.size() == 2 && right.quads.size() == 2));
		CHECK(center.quads[0].min.x - left.quads[0].min.x == doctest::Approx((600.0f - width) * 0.5f));
		CHECK(right.quads[0].min.x - left.quads[0].min.x == doctest::Approx(600.0f - width));

		settings.alignment = TextAlignment::Left;
		const float height = left.size.y;
		settings.verticalAlignment = TextVerticalAlignment::Middle;
		const TextLayoutResult middle = layout("ab", settings);
		settings.verticalAlignment = TextVerticalAlignment::Bottom;
		const TextLayoutResult bottom = layout("ab", settings);
		CHECK(middle.quads[0].min.y - left.quads[0].min.y == doctest::Approx((300.0f - height) * 0.5f));
		CHECK(bottom.quads[0].min.y - left.quads[0].min.y == doctest::Approx(300.0f - height));
	}

	TEST_CASE("canvas ölçeği: ekran boyutuna göre (logaritmik karışım) ve sabit") {
		Canvas canvas;
		canvas.referenceResolution = { 1920.0f, 1080.0f };
		canvas.matchWidthOrHeight = 0.5f;
		CHECK(UISystem::computeCanvasScale(canvas, { 1920.0f, 1080.0f }) == doctest::Approx(1.0f));
		CHECK(UISystem::computeCanvasScale(canvas, { 960.0f, 540.0f }) == doctest::Approx(0.5f));
		CHECK(UISystem::computeCanvasScale(canvas, { 1920.0f, 540.0f }) == doctest::Approx(std::sqrt(0.5f)));
		canvas.matchWidthOrHeight = 0.0f;
		CHECK(UISystem::computeCanvasScale(canvas, { 1920.0f, 540.0f }) == doctest::Approx(1.0f));
		canvas.matchWidthOrHeight = 1.0f;
		CHECK(UISystem::computeCanvasScale(canvas, { 1920.0f, 540.0f }) == doctest::Approx(0.5f));
		canvas.scaleMode = CanvasScaleMode::ConstantPixelSize;
		canvas.scaleFactor = 2.0f;
		CHECK(UISystem::computeCanvasScale(canvas, { 640.0f, 480.0f }) == doctest::Approx(2.0f));
	}

	TEST_CASE("RectTransform: çapalar, pivot, esneyen kenarlar, iç içe öğeler, döndürme") {
		Scene scene("UI");
		const Entity canvasEntity = addCanvas(scene, "Canvas");
		// Sol üst köşeye yapışık, pivot sol üst.
		const Entity topLeft = addElement(scene, canvasEntity, "SolÜst", { 0, 0 }, { 0, 0 }, { 0, 0 }, { 10, 20 }, { 100, 50 });
		// Sağ alt köşeye yapışık, pivot sağ alt, köşeden içeri.
		const Entity bottomRight = addElement(scene, canvasEntity, "SağAlt", { 1, 1 }, { 1, 1 }, { 1, 1 }, { -10, -10 }, { 80, 40 });
		// Bütün canvas'ı kaplar, kenarlardan 20 içeride.
		const Entity stretch = addElement(scene, canvasEntity, "Kaplayan", { 0, 0 }, { 1, 1 }, { 0.5f, 0.5f }, { 0, 0 }, { -40, -40 });
		// Kaplayanın içinde ortada; 90 derece döndürülmüş.
		const Entity child = addElement(scene, stretch, "Çocuk", { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0, 0 }, { 200, 20 });
		child.getComponent<RectTransform>()->rotation = 90.0f;
		// Ekranda olmayan: canvas'ın altında değil.
		const Entity orphan = addElement(scene, Entity(), "Yetim", { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 10, 10 });

		// 1600x1200 ekran, 800x600 referans: ölçek 2.
		UISystem::update(scene, { 1600.0f, 1200.0f });
		CHECK(canvasEntity.getComponent<Canvas>()->getScale() == doctest::Approx(2.0f));

		const RectTransform& a = *topLeft.getComponent<RectTransform>();
		REQUIRE(a.isLaidOut());
		CHECK(near(a.getRectSize(), { 100, 50 }));
		CHECK(near(a.getScreenCenter(), { (10 + 50) * 2.0f, (20 + 25) * 2.0f }));
		CHECK(a.containsScreenPoint({ 21, 41 }));
		CHECK_FALSE(a.containsScreenPoint({ 19, 41 }));

		const RectTransform& b = *bottomRight.getComponent<RectTransform>();
		CHECK(near(b.getScreenCenter(), { (800 - 10 - 40) * 2.0f, (600 - 10 - 20) * 2.0f }));

		const RectTransform& c = *stretch.getComponent<RectTransform>();
		CHECK(near(c.getRectSize(), { 760, 560 }));
		CHECK(near(c.getScreenCenter(), { 800, 600 }));

		const RectTransform& d = *child.getComponent<RectTransform>();
		CHECK(near(d.getScreenCenter(), { 800, 600 }));
		// Döndürülünce (90 derece) yatay şerit dikey durur.
		CHECK(d.containsScreenPoint({ 800, 600 + 150 }));
		CHECK_FALSE(d.containsScreenPoint({ 800 + 150, 600 }));

		CHECK_FALSE(orphan.getComponent<RectTransform>()->isLaidOut());

		// Pasif öğe yerleşmez.
		topLeft.setActive(false);
		UISystem::update(scene, { 1600.0f, 1200.0f });
		CHECK_FALSE(topLeft.getComponent<RectTransform>()->isLaidOut());
		topLeft.setActive(true);

		// Ekran boyutu değişince yeniden: 800x600'de ölçek 1.
		UISystem::update(scene, { 800.0f, 600.0f });
		CHECK(near(topLeft.getComponent<RectTransform>()->getScreenCenter(), { 60, 45 }));
	}

	TEST_CASE("isabet testi: üstteki öğe, raycastTarget, sıralama (sortOrder)") {
		Scene scene("UI");
		const Entity back = addCanvas(scene, "Arka");
		const Entity front = addCanvas(scene, "Ön");
		front.getComponent<Canvas>()->sortOrder = 5;
		back.getComponent<Canvas>()->sortOrder = 0;

		const Entity panel = addElement(scene, back, "Panel", { 0, 0 }, { 1, 1 }, { 0.5f, 0.5f }, { 0, 0 }, { 0, 0 });
		panel.addComponent<UIImage>();
		const Entity box = addElement(scene, back, "Kutu", { 0, 0 }, { 0, 0 }, { 0, 0 }, { 100, 100 }, { 100, 100 });
		box.addComponent<UIImage>();
		const Entity label = addElement(scene, box, "Yazı", { 0, 0 }, { 1, 1 }, { 0.5f, 0.5f }, { 0, 0 }, { 0, 0 });
		label.addComponent<UIText>().text = "a";	// raycastTarget kapalı: arkasındaki kutuya geçer
		const Entity overlay = addElement(scene, front, "Örtü", { 0, 0 }, { 0, 0 }, { 0, 0 }, { 500, 400 }, { 100, 100 });
		overlay.addComponent<UIImage>();

		UILayout layout;
		UISystem::computeLayout(scene, { 800.0f, 600.0f }, layout);
		CHECK(layout.canvases.size() == 2);
		CHECK(UISystem::hitTest(layout, { 150, 150 }, UISystem::PickMode::Raycast) == box);
		CHECK(UISystem::hitTest(layout, { 50, 50 }, UISystem::PickMode::Raycast) == panel);
		CHECK(UISystem::hitTest(layout, { 550, 450 }, UISystem::PickMode::Raycast) == overlay);	// önceki canvas üstte
		// Editör (AnyGraphic): yazı da seçilebilir.
		CHECK(UISystem::hitTest(layout, { 150, 150 }, UISystem::PickMode::AnyGraphic) == label);

		overlay.getComponent<UIImage>()->raycastTarget = false;
		UISystem::computeLayout(scene, { 800.0f, 600.0f }, layout);
		CHECK(UISystem::hitTest(layout, { 550, 450 }, UISystem::PickMode::Raycast) == panel);
		// Ön canvas'ın sırası düşünce arkada kalır.
		overlay.getComponent<UIImage>()->raycastTarget = true;
		front.getComponent<Canvas>()->sortOrder = -1;
		UISystem::computeLayout(scene, { 800.0f, 600.0f }, layout);
		CHECK(UISystem::hitTest(layout, { 550, 450 }, UISystem::PickMode::Raycast) == panel);
		CHECK(UISystem::hitTest(layout, { 900, 900 }, UISystem::PickMode::Raycast) == Entity());
	}

	TEST_CASE("buton: fareyle tıklama, basılıyken dışarı çıkma, klavye ve gamepad, etkileşime kapalı") {
		InputScope scope;
		InputState& input = InputState::getGlobal();
		Scene scene("UI");
		const Entity canvas = addCanvas(scene, "Canvas");
		const Entity first = addElement(scene, canvas, "Birinci", { 0, 0 }, { 0, 0 }, { 0, 0 }, { 100, 100 }, { 200, 50 });
		first.addComponent<UIImage>();
		UIButton& firstButton = first.addComponent<UIButton>();
		const Entity second = addElement(scene, canvas, "İkinci", { 0, 0 }, { 0, 0 }, { 0, 0 }, { 100, 200 }, { 200, 50 });
		second.addComponent<UIImage>();
		UIButton& secondButton = second.addComponent<UIButton>();
		const Entity label = addElement(scene, first, "Yazı", { 0, 0 }, { 1, 1 }, { 0.5f, 0.5f }, { 0, 0 }, { 0, 0 });
		label.addComponent<UIText>().text = "Tamam";
		const glm::vec2 screen(800.0f, 600.0f);

		// Fare üstte (yazının üstünde: yazı ışını engellemez), bas, bırak.
		input.moveMouse({ 200, 125 });
		UISystem::update(scene, screen);
		CHECK(firstButton.isHovered());
		CHECK_FALSE(firstButton.isPressed());
		CHECK(firstButton.getCurrentColor().r == doctest::Approx(firstButton.hoverColor.r));
		InputScope::nextFrame();
		input.pressMouseButton(Mouse::ButtonLeft);
		UISystem::update(scene, screen);
		CHECK(firstButton.isPressed());
		CHECK_FALSE(firstButton.wasClicked());
		InputScope::nextFrame();
		input.releaseMouseButton(Mouse::ButtonLeft);
		UISystem::update(scene, screen);
		CHECK(firstButton.wasClicked());
		CHECK_FALSE(secondButton.wasClicked());
		InputScope::nextFrame();
		UISystem::update(scene, screen);
		CHECK_FALSE(firstButton.wasClicked());	// tıklama yalnızca bir frame

		// Basılıyken dışarıda bırakılırsa tıklanmaz.
		input.pressMouseButton(Mouse::ButtonLeft);
		UISystem::update(scene, screen);
		InputScope::nextFrame();
		input.moveMouse({ 700, 50 });
		input.releaseMouseButton(Mouse::ButtonLeft);
		UISystem::update(scene, screen);
		CHECK_FALSE(firstButton.wasClicked());
		CHECK_FALSE(firstButton.isHovered());

		// Klavye: aşağı ok seçer (yoksa ilk), bir daha aşağı ikinciye geçer; Enter tıklar.
		InputScope::nextFrame();
		input.pressKey(Key::Down);
		UISystem::update(scene, screen);
		const bool firstSelected = firstButton.isHovered();
		InputScope::nextFrame();
		input.releaseKey(Key::Down);
		UISystem::update(scene, screen);
		if (firstSelected) {
			InputScope::nextFrame();
			input.pressKey(Key::Down);
			UISystem::update(scene, screen);
			InputScope::nextFrame();
			input.releaseKey(Key::Down);
			UISystem::update(scene, screen);
		}
		CHECK(secondButton.isHovered());
		CHECK_FALSE(firstButton.isHovered());
		InputScope::nextFrame();
		input.pressKey(Key::Enter);
		UISystem::update(scene, screen);
		CHECK(secondButton.isPressed());
		InputScope::nextFrame();
		input.releaseKey(Key::Enter);
		UISystem::update(scene, screen);
		CHECK(secondButton.wasClicked());

		// Gamepad: yukarı (D-pad) birinciye, A tıklar.
		input.setGamepadSimulated(0, true);
		InputState::GamepadButtons buttons{};
		buttons[GamepadButton::DPadUp] = true;
		InputScope::nextFrame();
		input.setGamepad(0, true, buttons, {});
		UISystem::update(scene, screen);
		CHECK(firstButton.isHovered());
		InputScope::nextFrame();
		input.setGamepad(0, true, {}, {});
		UISystem::update(scene, screen);
		buttons = {};
		buttons[GamepadButton::A] = true;
		InputScope::nextFrame();
		input.setGamepad(0, true, buttons, {});
		UISystem::update(scene, screen);
		InputScope::nextFrame();
		input.setGamepad(0, true, {}, {});
		UISystem::update(scene, screen);
		CHECK(firstButton.wasClicked());

		// Etkileşime kapalı: tıklanmaz, rengi disabledColor.
		firstButton.interactable = false;
		InputScope::nextFrame();
		input.moveMouse({ 200, 125 });
		input.pressMouseButton(Mouse::ButtonLeft);
		UISystem::update(scene, screen);
		InputScope::nextFrame();
		input.releaseMouseButton(Mouse::ButtonLeft);
		UISystem::update(scene, screen);
		CHECK_FALSE(firstButton.wasClicked());
		CHECK_FALSE(firstButton.isHovered());
		CHECK(firstButton.getCurrentColor().a == doctest::Approx(firstButton.disabledColor.a));

		// Oyun girdisi kapalıyken (editörde Oyun görünümü odakta değil) hiçbir şey olmaz.
		firstButton.interactable = true;
		GameInput::setRouting(false);
		InputScope::nextFrame();
		input.pressMouseButton(Mouse::ButtonLeft);
		UISystem::update(scene, screen);
		InputScope::nextFrame();
		input.releaseMouseButton(Mouse::ButtonLeft);
		UISystem::update(scene, screen);
		CHECK_FALSE(firstButton.wasClicked());
		CHECK_FALSE(firstButton.isHovered());
	}

	TEST_CASE("arayüz bileşenleri kaydedilip yüklenir") {
		Scene scene("UI");
		const Entity canvasEntity = addCanvas(scene, "Canvas", { 1280.0f, 720.0f });
		Canvas& canvas = *canvasEntity.getComponent<Canvas>();
		canvas.renderMode = CanvasRenderMode::WorldSpace;
		canvas.scaleMode = CanvasScaleMode::ConstantPixelSize;
		canvas.matchWidthOrHeight = 0.25f;
		canvas.scaleFactor = 1.5f;
		canvas.sortOrder = 3;
		canvas.pixelsPerUnit = 50.0f;
		const Entity entity = addElement(scene, canvasEntity, "Buton", { 0.1f, 0.2f }, { 0.3f, 0.4f }, { 0.0f, 1.0f }, { 5, 6 }, { 70, 80 });
		RectTransform& rect = *entity.getComponent<RectTransform>();
		rect.rotation = 15.0f;
		rect.scale = { 2.0f, 0.5f };
		UIImage& image = entity.addComponent<UIImage>();
		image.color = { 0.1f, 0.2f, 0.3f, 0.4f };
		image.texture = Texture(UUID(0x1234ull));
		image.preserveAspect = true;
		image.cornerRadius = 7.0f;
		image.fillAmount = 0.25f;
		image.raycastTarget = false;
		UIButton& button = entity.addComponent<UIButton>();
		button.interactable = false;
		button.hoverColor = { 0.5f, 0.6f, 0.7f, 1.0f };
		UIText& text = entity.addComponent<UIText>();
		text.text = "İki\nsatır: ğüşıöç";
		text.font = Font(UUID(0x5678ull));
		text.fontSize = 22.0f;
		text.alignment = TextAlignment::Right;
		text.verticalAlignment = TextVerticalAlignment::Bottom;
		text.wrap = false;
		text.lineSpacing = 1.25f;
		text.outlineWidth = 2.0f;
		text.outlineColor = { 1.0f, 0.0f, 0.0f, 1.0f };

		const std::string serialized = SceneSerializer::serialize(scene);
		Scene loaded("Yüklenen");
		REQUIRE(SceneSerializer::deserialize(loaded, serialized));
		const Entity readCanvas = loaded.findByName("Canvas");
		const Entity read = loaded.findByName("Buton");
		REQUIRE(readCanvas);
		REQUIRE(read);
		const Canvas& c = *readCanvas.getComponent<Canvas>();
		CHECK(c.renderMode == CanvasRenderMode::WorldSpace);
		CHECK(c.scaleMode == CanvasScaleMode::ConstantPixelSize);
		CHECK(c.referenceResolution == Vector2(1280.0f, 720.0f));
		CHECK(c.matchWidthOrHeight == doctest::Approx(0.25f));
		CHECK(c.scaleFactor == doctest::Approx(1.5f));
		CHECK(c.sortOrder == 3);
		CHECK(c.pixelsPerUnit == doctest::Approx(50.0f));
		const RectTransform& r = *read.getComponent<RectTransform>();
		CHECK(r.anchorMin == Vector2(0.1f, 0.2f));
		CHECK(r.anchorMax == Vector2(0.3f, 0.4f));
		CHECK(r.pivot == Vector2(0.0f, 1.0f));
		CHECK(r.position == Vector2(5.0f, 6.0f));
		CHECK(r.size == Vector2(70.0f, 80.0f));
		CHECK(r.rotation == doctest::Approx(15.0f));
		CHECK(r.scale == Vector2(2.0f, 0.5f));
		const UIImage& i = *read.getComponent<UIImage>();
		CHECK(i.color.b == doctest::Approx(0.3f));
		CHECK(i.texture.getID() == UUID(0x1234ull));
		CHECK(i.preserveAspect);
		CHECK(i.cornerRadius == doctest::Approx(7.0f));
		CHECK(i.fillAmount == doctest::Approx(0.25f));
		CHECK_FALSE(i.raycastTarget);
		const UIButton& bt = *read.getComponent<UIButton>();
		CHECK_FALSE(bt.interactable);
		CHECK(bt.hoverColor.g == doctest::Approx(0.6f));
		const UIText& t = *read.getComponent<UIText>();
		CHECK(t.text == "İki\nsatır: ğüşıöç");
		CHECK(t.font.getID() == UUID(0x5678ull));
		CHECK(t.fontSize == doctest::Approx(22.0f));
		CHECK(t.alignment == TextAlignment::Right);
		CHECK(t.verticalAlignment == TextVerticalAlignment::Bottom);
		CHECK_FALSE(t.wrap);
		CHECK(t.lineSpacing == doctest::Approx(1.25f));
		CHECK(t.outlineWidth == doctest::Approx(2.0f));
		CHECK(t.outlineColor.r == doctest::Approx(1.0f));
	}
}
