// Kullanıcı API'sinin sızıntı kontrolü (roadmap ilke 12, 5.0).
//
// Bu dosya, oyun kodunun göreceği ortamda derlenir: include yolunda yalnızca engine/include var (tests.vcxproj'da
// bu dosyaya özel AdditionalIncludeDirectories; motorun iç başlıkları, engine/src, yok). Kullanıcı başlıklarından biri
// motorun iç başlığını include ederse dosya derlenmez; üçüncü parti bir kütüphaneyi ya da grafik API'sini include
// ederse aşağıdaki #error'lar derlemeyi durdurur.
#include <Catalyst/Script.h>

#if defined(GLM_VERSION) || defined(GLM_SETUP_INCLUDED)
	#error "Kullanıcı başlıkları GLM include ediyor."
#endif
#if defined(ENTT_VERSION_MAJOR)
	#error "Kullanıcı başlıkları EnTT include ediyor."
#endif
#if defined(SPDLOG_VERSION) || defined(FMT_VERSION)
	#error "Kullanıcı başlıkları spdlog/fmt include ediyor."
#endif
#if defined(IMGUI_VERSION)
	#error "Kullanıcı başlıkları Dear ImGui include ediyor."
#endif
#if defined(VK_HEADER_VERSION) || defined(VULKAN_CORE_H_) || defined(__glad_h_) || defined(__gl_h_) || defined(GL_VERSION_1_0) \
	|| defined(GLFW_VERSION_MAJOR) || defined(__d3d12_h__) || defined(__TRACY_HPP__)
	#error "Kullanıcı başlıkları bir grafik/platform API'si ya da profiler başlığı include ediyor."
#endif
#if defined(_WINDOWS_)
	#error "Kullanıcı başlıkları <windows.h> include ediyor."
#endif
#if defined(CATALYST_CORE_INFO) || defined(CATALYST_CORE_ASSERT) || defined(CATALYST_PROFILE_FUNCTION)
	#error "Kullanıcı başlıkları motorun iç makrolarını tanımlıyor."
#endif

#include <doctest/doctest.h>

using namespace Catalyst;

namespace {
	// roadmap 5.7'deki hedef kullanıcı kodu, birebir.
	class Rotator : public Behaviour {
	public:
		float speed = 90.0f;	// derece/saniye

		void onStart() override { Debug::log("Rotator başladı: {}", getEntity().getName()); }

		void onUpdate(Timestep ts) override {
			getTransform().rotate(Vector3::up, speed * ts);	// derece; GLM, quaternion ya da radyan yok
		}
	};

	// Script API'sinin geri kalanı: Input, Time, Mathf, Color, bileşenler, Debug çizimi.
	class Showcase : public Behaviour {
	public:
		Color tint = Color::orange;
		void onUpdate(Timestep ts) override {
			Transform& transform = getTransform();
			if (Input::isKeyHeld(Key::W))
				transform.translate(Vector3::forward * 3.0f * ts);
			if (Input::isMouseButtonDown(Mouse::ButtonLeft))
				Debug::log("Tık: {:.0f}", Input::getMousePosition());
			if (Light* light = getComponent<Light>())
				light->intensity = 1.0f + Mathf::sin(static_cast<float>(Time::getElapsedTime()) * 4.0f) * 0.5f;
			Debug::drawRay(transform.getWorldPosition(), transform.forward(), tint);
			if (transform.getWorldPosition().y < -10.0f)
				getScene().destroy(getEntity());
		}
	};
}

TEST_SUITE("UserApi") {
	TEST_CASE("oyun kodu yalnızca <Catalyst/Script.h> ile yazılabilir") {
		Scene scene;
		const Entity entity = scene.createEntity("Küp");
		entity.addComponent<Rotator>().speed = 45.0f;
		entity.addComponent<Showcase>();
		entity.addComponent<Light>().type = LightType::Spot;
		CHECK(entity.getComponent<Rotator>()->speed == 45.0f);
		CHECK(entity.getComponent<Light>()->type == LightType::Spot);
		CHECK(scene.findEntitiesWith<Rotator>().size() == 1);

		// Kullanıcının hesapları da yalnızca motor tipleriyle.
		Transform transform;
		transform.rotate(Vector3::up, 90.0f);
		CHECK(Vector3::distance(transform.forward(), Vector3::left) < 1.0e-4f);
		static_assert(Color::fromHex(0xFF0000) == Color::red);
		static_assert(Mathf::clamp01(2.0f) == 1.0f);
	}
}
