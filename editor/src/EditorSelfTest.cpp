#include "EditorSelfTest.h"
#include "Commands/SceneCommands.h"
#include "EditorActions.h"
#include "Panels/ContentBrowserPanel.h"
#include "Panels/ViewportPanels.h"
#include "Asset/MaterialFile.h"
#include "Audio/AudioClipData.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioWorld.h"
#include "Core/Application.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Time.h"
#include "Core/Input/GameInput.h"
#include "GameUI/FontAtlas.h"
#include "GameUI/UIRenderer.h"
#include "Renderer/SceneRenderer.h"
#include "SampleGame.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Prefab.h"
#include "Serialization/SceneSerializer.h"
#include "Scripting/ExternalEditor.h"
#include "Scripting/ScriptingSystem.h"

#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	// Kılavuzun örnek sahnesi: kısa, iki tonlu, sönümlenen bir "toplama" sesi (dalga formu görünsün).
	void writeCoinWav(const std::filesystem::path& path) {
		constexpr uint32_t SampleRate = 22050;
		const uint32_t frames = SampleRate * 6 / 10;
		std::string out;
		const auto u32 = [&](uint32_t value) {
			for (int i = 0; i < 4; ++i)
				out.push_back(static_cast<char>((value >> (8 * i)) & 0xFFu));
		};
		const auto u16 = [&](uint32_t value) {
			out.push_back(static_cast<char>(value & 0xFFu));
			out.push_back(static_cast<char>((value >> 8) & 0xFFu));
		};
		out += "RIFF";
		u32(36 + frames * 2);
		out += "WAVEfmt ";
		u32(16);
		u16(1);
		u16(1);
		u32(SampleRate);
		u32(SampleRate * 2);
		u16(2);
		u16(16);
		out += "data";
		u32(frames * 2);
		for (uint32_t i = 0; i < frames; ++i) {
			const float t = static_cast<float>(i) / static_cast<float>(SampleRate);
			const float frequency = t < 0.08f ? 988.0f : 1319.0f;
			const float envelope = std::exp(-t * (t < 0.08f ? 6.0f : 7.5f)) * std::min(1.0f, t * 400.0f);
			const float value = 0.6f * envelope * std::sin(2.0f * Mathf::PI * frequency * t);
			u16(static_cast<uint32_t>(static_cast<int16_t>(value * 32767.0f)) & 0xFFFFu);
		}
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		std::ofstream(path, std::ios::binary | std::ios::trunc) << out;
	}

	void writeMaterial(const std::filesystem::path& path, const Vector4& baseColor, float metallic, float roughness) {
		MaterialDefinition definition;
		definition.parameters["BaseColor"] = baseColor;
		definition.parameters["Metallic"] = Vector4(metallic, 0.0f, 0.0f, 0.0f);
		definition.parameters["Roughness"] = Vector4(roughness, 0.0f, 0.0f, 0.0f);
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		std::ofstream(path, std::ios::binary | std::ios::trunc) << MaterialFile::serialize(definition);
	}

	// Düzenlenen sahnedeki bir script alanı (reflection'la, Inspector gibi).
	void* editField(Entity entity, std::string_view typeName, std::string_view fieldName) {
		const Reflection::TypeInfo* type = Reflection::findType(typeName);
		const Reflection::FieldInfo* field = type ? type->findField(fieldName) : nullptr;
		if (!entity || !field)
			return nullptr;
		for (size_t i = 0; i < SceneHost::getBehaviourCount(entity); ++i) {
			const Catalyst::Detail::BehaviourType* behaviourType = SceneHost::getBehaviourType(entity, i);
			if (behaviourType && behaviourType->name == typeName)
				return field->getAddress(SceneHost::getBehaviour(entity, i));
		}
		return nullptr;
	}

	// Tek kanallı 16 bit WAV: düşük frekanslı ve kısık (test sırasında hoparlörden duyulmasın).
	void writeTestWav(const std::filesystem::path& path, float seconds, uint32_t sampleRate) {
		std::string out;
		const auto u32 = [&](uint32_t value) {
			for (int i = 0; i < 4; ++i)
				out.push_back(static_cast<char>((value >> (8 * i)) & 0xFFu));
		};
		const auto u16 = [&](uint32_t value) {
			out.push_back(static_cast<char>(value & 0xFFu));
			out.push_back(static_cast<char>((value >> 8) & 0xFFu));
		};
		const uint32_t frames = static_cast<uint32_t>(seconds * static_cast<float>(sampleRate));
		out += "RIFF";
		u32(36 + frames * 2);
		out += "WAVEfmt ";
		u32(16);
		u16(1);
		u16(1);
		u32(sampleRate);
		u32(sampleRate * 2);
		u16(2);
		u16(16);
		out += "data";
		u32(frames * 2);
		for (uint32_t i = 0; i < frames; ++i) {
			const float value = 0.05f * std::sin(2.0f * Mathf::PI * 30.0f * static_cast<float>(i) / static_cast<float>(sampleRate));
			u16(static_cast<uint32_t>(static_cast<int16_t>(value * 32767.0f)) & 0xFFFFu);
		}
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		std::ofstream(path, std::ios::binary | std::ios::trunc) << out;
	}
}

void EditorSelfTest::check(bool condition, const std::string& name) {
	if (condition) {
		++m_passes;
		CATALYST_INFO("SELFTEST GEÇTİ: {0}", name);
	}
	else {
		++m_failures;
		CATALYST_ERROR("SELFTEST BAŞARISIZ: {0}", name);
	}
}

Vector3 EditorSelfTest::pointOf(Entity entity) const {
	// Mesh'in dünyadaki sınırlarının merkezi (orijin mesh'in üstünde olmayabilir: ör. bir direğin dibi).
	const MeshRenderer* renderer = entity.getComponent<MeshRenderer>();
	const GpuMesh* mesh = renderer ? m_context.assets->getMesh(renderer->mesh.getID()) : nullptr;
	if (mesh && mesh->bounds.isValid())
		return fromGlm(mesh->bounds.transformed(toGlm(entity.getTransform().getWorldMatrix())).getCenter());
	return entity.getTransform().getWorldPosition();
}

bool EditorSelfTest::findTarget() {
	// Kameraya en yakın, görünen, MeshRenderer'lı bir entity: önünde başka bir nesne olma ihtimali en az.
	Scene& scene = *m_context.editScene;
	const Vector3 camera = m_sceneView.getCamera().getTransform().position;
	float best = 1.0e9f;
	m_target = {};
	for (const Entity entity : scene.findEntitiesWith<MeshRenderer>()) {
		if (!entity.isActiveInHierarchy())
			continue;
		const Vector3 point = pointOf(entity);
		if (!m_sceneView.worldToPixel(point))
			continue;
		const float distance = (point - camera).length();
		if (distance < best) {
			best = distance;
			m_target = entity;
		}
	}
	return m_target.isValid();
}

Behaviour* EditorSelfTest::findRotator() {
	for (const Entity entity : m_context.editScene->getRootEntities()) {
		for (size_t i = 0; i < SceneHost::getBehaviourCount(entity); ++i) {
			const Catalyst::Detail::BehaviourType* type = SceneHost::getBehaviourType(entity, i);
			if (type && type->name == "Rotator") {
				m_root = entity.getID();
				return SceneHost::getBehaviour(entity, i);
			}
		}
	}
	return nullptr;
}

float* EditorSelfTest::rotatorField(const char* name) {
	Behaviour* rotator = findRotator();
	const Reflection::TypeInfo* type = Reflection::findType("Rotator");
	const Reflection::FieldInfo* field = type ? type->findField(name) : nullptr;
	if (!rotator || !field || field->kind != Reflection::FieldKind::Float)
		return nullptr;
	return static_cast<float*>(field->getAddress(rotator));
}

bool EditorSelfTest::waitForScripts(uint32_t reloadsBefore) {
	// Derleme bitene ve (başarılıysa) modül yeniden yüklenene kadar; en çok 3 dakika.
	const ScriptingSystem* scripting = m_hooks.scripting;
	if (!scripting)
		return true;
	if (std::chrono::steady_clock::now() - m_scriptsStarted > std::chrono::minutes(3))
		return true;
	if (std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(1))
		return false;	// dosya izleyicisi değişikliği görsün
	if (scripting->isCompiling() || scripting->isReloadPending())
		return false;
	return scripting->getReloadCount() != reloadsBefore || scripting->getStatus() == ScriptingSystem::Status::Failed;
}

void EditorSelfTest::writeRotator(const std::string& extra) {
	const std::filesystem::path path = m_context.project.getScriptsDirectory() / "Scripts" / "Rotator.h";
	if (m_rotatorSource.empty()) {
		std::ifstream file(path, std::ios::binary);
		m_rotatorSource.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}
	std::string source = m_rotatorSource;
	const size_t position = source.find("\tVector3 axis");
	if (!extra.empty() && position != std::string::npos)
		source.insert(position, extra);
	std::ofstream(path, std::ios::binary | std::ios::trunc) << source;
	m_scriptsStarted = std::chrono::steady_clock::now();
	m_reloadsBefore = m_hooks.scripting ? m_hooks.scripting->getReloadCount() : 0;
}

void EditorSelfTest::writePlayerController(const std::string& extra) {
	// Kullanıcının IDE'de yazacağı gibi (tek dosya, Unity'deki gibi).
	const std::filesystem::path scripts = m_context.project.getScriptsDirectory() / "Scripts";
	std::error_code ec;
	std::filesystem::create_directories(scripts, ec);
	std::ofstream(scripts / "PlayerController.h", std::ios::binary | std::ios::trunc)
		<< "#pragma once\n#include <Catalyst/Script.h>\nusing namespace Catalyst;\n\n"
		<< "// WASD ile yerde hareket.\n"
		<< "class PlayerController : public Behaviour {\npublic:\n"
		<< "\tCATALYST_MIN(0)\n\tCATALYST_TOOLTIP(\"Birim/saniye\")\n\tfloat speed = 5.0f;\n" << extra << "\n"
		<< "\tvoid onUpdate(Timestep ts) override {\n"
		<< "\t\tVector3 move;\n"
		<< "\t\tif (Input::isKeyHeld(Key::W)) move.z -= 1.0f;\n"
		<< "\t\tif (Input::isKeyHeld(Key::S)) move.z += 1.0f;\n"
		<< "\t\tif (Input::isKeyHeld(Key::A)) move.x -= 1.0f;\n"
		<< "\t\tif (Input::isKeyHeld(Key::D)) move.x += 1.0f;\n"
		<< "\t\tif (move.lengthSquared() > 0.0f)\n"
		<< "\t\t\tgetTransform().translate(move.normalized() * speed * ts, Space::World);\n"
		<< "\t}\n};\n";
	m_scriptsStarted = std::chrono::steady_clock::now();
	m_reloadsBefore = m_hooks.scripting ? m_hooks.scripting->getReloadCount() : 0;
}

float* EditorSelfTest::playerSpeed() {
	const Entity player = m_context.getActiveScene().findByID(m_root);
	const Reflection::TypeInfo* type = Reflection::findType("PlayerController");
	const Reflection::FieldInfo* field = type ? type->findField("speed") : nullptr;
	if (!player || !field)
		return nullptr;
	for (size_t i = 0; i < SceneHost::getBehaviourCount(player); ++i) {
		const Catalyst::Detail::BehaviourType* behaviourType = SceneHost::getBehaviourType(player, i);
		if (behaviourType && behaviourType->name == "PlayerController")
			return static_cast<float*>(field->getAddress(SceneHost::getBehaviour(player, i)));
	}
	return nullptr;
}

void* EditorSelfTest::runtimeField(UUID id, std::string_view typeName, std::string_view fieldName) {
	const Entity entity = m_context.runtimeScene ? m_context.runtimeScene->findByID(id) : Entity();
	const Reflection::TypeInfo* type = Reflection::findType(typeName);
	const Reflection::FieldInfo* field = type ? type->findField(fieldName) : nullptr;
	if (!entity || !field)
		return nullptr;
	for (size_t i = 0; i < SceneHost::getBehaviourCount(entity); ++i) {
		const Catalyst::Detail::BehaviourType* behaviourType = SceneHost::getBehaviourType(entity, i);
		if (behaviourType && behaviourType->name == typeName)
			return field->getAddress(SceneHost::getBehaviour(entity, i));
	}
	return nullptr;
}

float EditorSelfTest::tourElapsed() const {
	return std::chrono::duration<float>(std::chrono::steady_clock::now() - m_tourStepStarted).count();
}

void EditorSelfTest::buildSampleTour() {
	m_tour.clear();
	const auto scene = [this]() -> Scene& { return *m_context.runtimeScene; };
	const auto wait = [this](float seconds) {
		m_tour.push_back([this, seconds] { return tourElapsed() >= seconds; });
	};
	// Çekim: istek dosyası yazılır, betik görüntüyü alıp dosyayı silene kadar (en çok 20 sn) beklenir.
	const auto shot = [this](std::string name) {
		m_tour.push_back([this, name, requested = false]() mutable {
			const std::filesystem::path request = m_context.project.getLibraryDirectory() / "Shots" / "istek.txt";
			std::error_code error;
			if (!requested) {
				std::filesystem::create_directories(request.parent_path(), error);
				std::ofstream(request) << name;
				CATALYST_INFO("SELFTEST çekim: {0}", name);
				requested = true;
				return false;
			}
			if (std::filesystem::exists(request, error) && tourElapsed() < 20.0f)
				return false;
			check(!std::filesystem::exists(request, error), "çekim alındı: " + name);
			std::filesystem::remove(request, error);
			return true;
		});
	};
	const auto pointOfUI = [this](const std::string& name) -> std::optional<glm::vec2> {
		const Entity entity = m_context.runtimeScene->findByName(name);
		const RectTransform* rect = entity ? entity.getComponent<RectTransform>() : nullptr;
		check(rect && rect->isLaidOut(), name + " ekranda");
		if (!rect || !rect->isLaidOut())
			return std::nullopt;
		const Vector2 center = rect->getScreenCenter();
		return GameInput::getViewportOrigin() + glm::vec2(center.x, center.y);
	};
	const auto hover = [this, pointOfUI](std::string name) {
		m_tour.push_back([this, name, pointOfUI] {
			if (const std::optional<glm::vec2> point = pointOfUI(name))
				m_beforeRuntime = [point] { InputState::getGlobal().moveMouse(*point); };
			return true;
		});
	};
	const auto click = [this, pointOfUI](std::string name) {
		m_tour.push_back([this, name, pointOfUI] {
			if (const std::optional<glm::vec2> point = pointOfUI(name)) {
				m_beforeRuntime = [point] {
					InputState::getGlobal().moveMouse(*point);
					InputState::getGlobal().pressMouseButton(Mouse::ButtonLeft);
				};
			}
			return true;
		});
		m_tour.push_back([this] {
			m_beforeRuntime = [] { InputState::getGlobal().releaseMouseButton(Mouse::ButtonLeft); };
			return true;
		});
	};
	const auto press = [this](std::vector<KeyCode> keys) {
		m_tour.push_back([this, keys] {
			m_beforeRuntime = [keys] { for (KeyCode key : keys) InputState::getGlobal().pressKey(key); };
			return true;
		});
	};
	const auto release = [this](std::vector<KeyCode> keys) {
		m_tour.push_back([this, keys] {
			m_beforeRuntime = [keys] { for (KeyCode key : keys) InputState::getGlobal().releaseKey(key); };
			return true;
		});
	};
	const auto tap = [press, release, wait](KeyCode key) {
		press({ key });
		wait(0.05f);
		release({ key });
	};
	// Oyuncuyu bir noktaya ışınlar (fizik gövdesi bir sonraki adımda transform'u alır).
	const auto teleport = [this, scene](std::function<std::optional<Vector3>()> where) {
		m_tour.push_back([this, scene, where] {
			const Entity player = scene().findByName("Oyuncu");
			if (const std::optional<Vector3> point = where(); point && player) {
				player.getTransform().position = *point;
				m_startPosition = *point;
			}
			return true;
		});
	};

	const auto cameraTarget = [this, scene](bool follow) {
		m_tour.push_back([this, scene, follow] {
			const Entity camera = scene().findByName("Ana Kamera");
			if (void* field = SampleGame::findScriptField(camera, "CameraRig", "target"))
				*static_cast<Entity*>(field) = follow ? scene().findByName("Oyuncu") : Entity{};
			return true;
		});
	};
	const auto placeCamera = [this, scene](Vector3 position, Vector3 target) {
		m_tour.push_back([this, scene, position, target] {
			if (const Entity camera = scene().findByName("Ana Kamera")) {
				camera.getTransform().position = position;
				camera.getTransform().lookAt(target);
			}
			return true;
		});
	};

	if (m_bench) {
		// Ölçüm: VSync kapalı; her açıda önce ısınma, sonra 4 sn boyunca frame sayısı ve aşamaların ortalaması.
		wait(3.0f);
		click("Oyna Butonu");
		wait(2.5f);
		m_tour.push_back([] {
			Application::get().getGraphicsDevice().setVSync(false);
			return true;
		});
		cameraTarget(false);
		// rotateSun: güneş her frame döner (gün döngüsü): gökyüzü ışığı her frame yeniden hesaplanır.
		const auto measure = [this, placeCamera, wait](std::string name, Vector3 position, Vector3 target, bool rotateSun = false) {
			placeCamera(position, target);
			wait(1.5f);
			m_tour.push_back([this, name, rotateSun, frames = 0, waitSum = 0.0f, cpu = 0.0f, submit = 0.0f, graph = 0.0, graphRhi = 0.0, graphs = 0, colorGpu = 0.0,
				sceneGpu = 0.0, skyGpu = 0.0, skyLightGpu = 0.0, shadowGpu = 0.0, fogGpu = 0.0, samples = 0, last = std::chrono::steady_clock::time_point{}]() mutable {
				const auto now = std::chrono::steady_clock::now();
				if (rotateSun) {
					if (const Entity sun = m_context.getActiveScene().findByName("Güneş"))
						sun.getTransform().rotation = Quaternion::angleAxis(0.5f, Vector3::up) * sun.getTransform().rotation;
				}
				const FrameStats& stats = getFrameStats();
				if (frames++ > 0 && now - last >= std::chrono::milliseconds(500)) {	// her örnekleme aralığında bir kez
					waitSum += stats.waitMs;
					cpu += stats.cpuMs;
					submit += stats.submitMs;
					// Render graph'ların kendi CPU maliyeti (derleme + bariyerler; bu frame çizilen bütün görünümler).
					if (m_context.renderer) {
						const uint64_t frame = Application::get().getGraphicsDevice().getFrameNumber();
						for (const SceneRenderer::ViewGraph& view : m_context.renderer->getViewGraphs())
							if (view.frame + 1 >= frame) {
								graph += view.report.cpuMilliseconds;
								graphRhi += view.report.rhiMilliseconds;
								++graphs;
							}
					}
					// GPU süreleri (bu frame'deki bütün görünümler): renk hattı (otomatik pozlama + ton eşleme) ve sahne geçişleri.
					for (const RHI::GpuTiming& timing : Application::get().getGraphicsDevice().getGpuTimings()) {
						if (timing.name == "LuminanceHistogram" || timing.name == "AutoExposure" || timing.name == "Composite")
							colorGpu += timing.milliseconds;
						else if (timing.name == "Opaque" || timing.name == "Transparent")	// materyallerin aydınlatması
							sceneGpu += timing.milliseconds;
						else if (timing.name == "SkyView" || timing.name == "Sky")	// gökyüzü (her frame)
							skyGpu += timing.milliseconds;
						else if (timing.name == "Transmittance" || timing.name == "MultiScattering" || timing.name == "SkyCapture"
							|| timing.name == "SkyCaptureView" || timing.name == "SpecularFilter" || timing.name == "DiffuseSH")	// gökyüzü ışığı (gökyüzü değişince)
							skyLightGpu += timing.milliseconds;
						else if (timing.name.starts_with("Shadow"))	// gölge haritaları (kaskatlar ve atlas)
							shadowGpu += timing.milliseconds;
						else if (timing.name.starts_with("Fog") || timing.name == "AerialPerspective")	// sis ve hava perspektifi
							fogGpu += timing.milliseconds;
					}
					++samples;
					last = now;
				}
				else if (frames == 1) {
					last = now;
				}
				const float elapsed = tourElapsed();
				if (elapsed < 4.0f)
					return false;
				const float n = static_cast<float>(std::max(samples, 1));
				const float milliseconds = 1000.0f * elapsed / static_cast<float>(frames);
				CATALYST_INFO("SELFTEST ölçüm: {0}: {1:.0f} FPS, {2:.2f} ms (bekleme {3:.2f}, CPU {4:.2f}, gönderme {5:.2f}); "
					"render graph başına CPU {6:.3f} ms + RHI komutları {7:.3f} ms ({8:.1f} graph/frame); renk hattı GPU {9:.3f} ms/frame; sahne geçişleri GPU {10:.3f} ms/frame; "
					"gökyüzü GPU {11:.3f} ms/frame; gökyüzü ışığı GPU {12:.3f} ms/frame; gölgeler GPU {13:.3f} ms/frame; sis GPU {14:.3f} ms/frame", name,
					1000.0f / milliseconds, milliseconds, waitSum / n, cpu / n, submit / n, graph / std::max(graphs, 1), graphRhi / std::max(graphs, 1),
					static_cast<float>(graphs) / n, colorGpu / n, sceneGpu / n, skyGpu / n, skyLightGpu / n, shadowGpu / n, fogGpu / n);
				check(frames > 10, "ölçüldü: " + name);
				return true;
			});
		};
		measure("genel", Vector3(-30.0f, 14.0f, 26.0f), Vector3(0.0f, 0.0f, 0.0f));
		measure("oyuncu", Vector3(0.0f, 3.0f, 16.0f), Vector3(0.0f, 1.0f, 8.0f));
		measure("yayla", Vector3(-0.5f, 2.2f, 2.5f), Vector3(7.5f, 2.5f, -6.5f));
		measure("gokyuzu", Vector3(0.0f, 2.0f, 0.0f), Vector3(0.0f, 30.0f, 1.0f));
		measure("gun-dongusu", Vector3(-30.0f, 14.0f, 26.0f), Vector3(0.0f, 0.0f, 0.0f), true);
		m_tour.push_back([] {
			Application::get().getGraphicsDevice().setVSync(true);
			return true;
		});
		return;
	}

	wait(3.0f);								// perde açılsın, başlık ve butonlar yerleşsin
	hover("Oyna Butonu");
	wait(0.5f);
	shot("01-menu");
	click("Nasıl Oynanır Butonu");
	wait(0.8f);
	shot("02-yardim");
	tap(Key::Escape);
	wait(0.6f);
	click("Ayarlar Butonu");
	wait(0.8f);
	shot("03-ayarlar");
	tap(Key::Escape);
	wait(0.6f);
	click("Oyna Butonu");
	wait(2.4f);								// perde kararıp açılır
	shot("04-gostergeler");
	press({ Key::W, Key::LeftShift });
	wait(0.9f);
	shot("05-kosu");
	release({ Key::W, Key::LeftShift });
	wait(0.4f);
	teleport([scene]() -> std::optional<Vector3> {
		const Entity crystal = scene().findByName("Kristal");
		if (!crystal || !crystal.isActive())
			return std::nullopt;
		return crystal.getTransform().getWorldPosition() - Vector3(0.0f, 0.9f, 0.0f);
	});
	wait(0.2f);
	shot("06-kristal");
	wait(1.5f);
	teleport([scene]() -> std::optional<Vector3> {		// tabelanın önü (tabela +Z'ye bakar)
		const Entity sign = scene().findByName("Tabela");
		if (!sign)
			return std::nullopt;
		const Transform& transform = sign.getTransform();
		return transform.getWorldPosition() + transform.getWorldRotation() * Vector3(0.0f, 0.4f, 3.2f);
	});
	wait(1.6f);
	shot("07-tabela");
	teleport([scene]() -> std::optional<Vector3> {		// dönen kütüğün kolunun yolu
		const Entity spinner = scene().findByName("Dönen Kütük");
		if (!spinner)
			return std::nullopt;
		return spinner.getTransform().getWorldPosition() + Vector3(3.0f, 0.2f, 0.0f);
	});
	m_tour.push_back([this, scene] {			// kol çarpınca oyuncu savrulur
		const Entity player = scene().findByName("Oyuncu");
		const bool hit = player && Vector3::distance(player.getTransform().position, m_startPosition) > 1.2f;
		if (!hit && tourElapsed() < 8.0f)
			return false;
		check(hit, "dönen kütüğün kolu oyuncuyu savurur");
		return true;
	});
	wait(0.15f);
	shot("08-hasar");
	wait(1.0f);
	tap(Key::Escape);
	wait(0.6f);
	shot("09-duraklatma");
	click("Devam Butonu");
	wait(0.4f);
	// Arazi: kamera oyuncudan ayrılır (CameraRig'in hedefi boşken kamerayı oynatmaz), sabit açılardan bakılır.
	const auto view = [placeCamera, wait, shot](std::string name, Vector3 position, Vector3 target) {
		placeCamera(position, target);
		wait(0.4f);
		shot(std::move(name));
	};
	cameraTarget(false);
	view("12-ada-yandan", Vector3(-34.0f, 1.0f, 24.0f), Vector3(0.0f, -3.0f, 0.0f));
	view("13-ada-alttan", Vector3(14.0f, -24.0f, 26.0f), Vector3(0.0f, -6.0f, 0.0f));
	view("14-kenar-alcak", Vector3(-1.5f, 0.5f, 16.6f), Vector3(6.0f, 1.0f, -4.0f));
	view("15-kenar-disari", Vector3(-2.0f, 1.2f, 11.0f), Vector3(0.0f, -1.5f, 22.0f));
	view("16-yayla", Vector3(-0.5f, 2.2f, 2.5f), Vector3(7.5f, 2.5f, -6.5f));
	view("17-yayla-ust", Vector3(1.5f, 10.0f, 0.5f), Vector3(7.5f, 4.5f, -6.5f));
	view("18-adacik", Vector3(-22.0f, 1.5f, 10.0f), Vector3(-30.0f, 0.0f, 2.5f));
	cameraTarget(true);
	// Kalan kristaller: her biri sırayla, sonuncusu oyunu bitirir.
	m_tour.push_back([this, scene] {
		if (tourElapsed() < 0.35f)
			return false;
		const Entity group = scene().findByName("Kristaller");
		const Entity player = scene().findByName("Oyuncu");
		if (!group || !player)
			return true;
		for (const Entity crystal : group.getChildren()) {
			if (crystal.isActive()) {
				player.getTransform().position = crystal.getTransform().getWorldPosition() - Vector3(0.0f, 0.9f, 0.0f);
				m_tourStepStarted = std::chrono::steady_clock::now();
				return false;
			}
		}
		return true;
	});
	wait(4.5f);								// sonuç: yıldızlar ve puan sayacı
	m_tour.push_back([this, scene] {
		const Entity result = scene().findByName("Sonuç");
		check(result && result.isActive(), "bütün kristaller toplanınca sonuç ekranı açılır");
		return true;
	});
	shot("10-sonuc");
	hover("Tekrar Oyna Butonu");
	wait(0.4f);
	shot("11-sonuc-buton");
}

void EditorSelfTest::beforeRuntimeUpdate() {
	if (!m_beforeRuntime)
		return;
	const std::function<void()> action = std::move(m_beforeRuntime);
	m_beforeRuntime = nullptr;
	action();
}

void EditorSelfTest::update() {
	if (m_finished)
		return;
	++m_frames;
	switch (m_step) {
	case 0:
		// Asset'ler yüklensin, görünüm birkaç kez çizilsin.
		if (m_frames < 30)
			return;
		m_context.assets->waitForLoads();
		if (!findTarget()) {
			check(false, "görünümde seçilecek bir nesne var");
			m_step = 100;
			return;
		}
		CATALYST_INFO("SELFTEST: hedef '{0}'", m_target.getName());
		m_context.selection.clear();
		m_sceneView.requestPick(*m_sceneView.worldToPixel(pointOf(m_target)));
		m_step = 1;
		return;
	case 1:
		if (m_sceneView.isPickPending())
			return;
		if (m_context.selection.getPrimary() != m_target.getID()) {
			const Entity picked = m_context.editScene->findByID(m_context.selection.getPrimary());
			CATALYST_WARN("SELFTEST: seçilen '{0}'", picked ? picked.getName() : std::string("(hiçbiri)"));
		}
		check(m_context.selection.getPrimary() == m_target.getID(), "nesneye tıklayınca o seçilir (GPU kimlik geçişi + okuma)");
		// Gökyüzü: sol üst köşe
		m_sceneView.requestPick(ImVec2(3.0f, 3.0f));
		m_step = 2;
		return;
	case 2: {
		if (m_sceneView.isPickPending())
			return;
		check(!m_context.selection.hasEntities(), "boşluğa tıklayınca seçim kalkar");
		// Materyal sürükle-bırak: hedefin materyalinden farklı bir materyal asset'i.
		const MeshRenderer* renderer = m_target.getComponent<MeshRenderer>();
		const UUID current = renderer && !renderer->materials.empty() ? renderer->materials.front().getID() : UUID::invalid();
		for (const AssetMetadata* metadata : m_context.assets->getAssets()) {
			if (metadata->type == AssetType::Material && metadata->id != current && !metadata->missing) {
				m_material = metadata->id;
				break;
			}
		}
		if (!m_material.isValid()) {
			check(false, "projede materyal var");
			m_step = 4;
			return;
		}
		m_before = captureComponent(m_target, { "MeshRenderer" });
		m_sceneView.requestPick(*m_sceneView.worldToPixel(pointOf(m_target)), m_material);
		m_step = 3;
		return;
	}
	case 3: {
		if (m_sceneView.isPickPending())
			return;
		const MeshRenderer* renderer = m_target.getComponent<MeshRenderer>();
		check(renderer && !renderer->materials.empty() && renderer->materials.front().getID() == m_material, "bırakılan materyal tıklanan nesneye atanır");
		m_context.history.undo(m_context);
		check(captureComponent(m_target, { "MeshRenderer" }) == m_before, "materyal atama undo ile geri alınır");
		m_step = 4;
		return;
	}
	case 4: {
		const size_t count = m_context.editScene->getEntityCount();
		const Entity cube = Actions::createEntity(m_context, Actions::CreateKind::Cube);
		m_created = cube ? cube.getID() : UUID::invalid();
		check(cube && m_context.editScene->getEntityCount() == count + 1 && m_context.selection.getPrimary() == m_created, "oluştur: entity eklenir ve seçilir");
		m_context.history.undo(m_context);
		check(!m_context.editScene->findByID(m_created) && m_context.editScene->getEntityCount() == count, "oluşturma undo ile geri alınır");
		m_context.history.redo(m_context);
		check(m_context.editScene->findByID(m_created).isValid(), "redo aynı kimlikle geri getirir");
		m_context.history.undo(m_context);
		// Önizlemeler: ilk materyalin klasörü açılır, materyal ve modellerin önizlemeleri çizilene kadar beklenir.
		auto* assets = dynamic_cast<EditorAssetManager*>(m_context.assets);
		for (const AssetMetadata* metadata : m_context.assets->getAssets()) {
			if ((metadata->type == AssetType::Material || metadata->type == AssetType::Model) && metadata->hasFile() && !metadata->missing)
				m_thumbnailAssets.push_back(metadata->id);
		}
		for (const UUID id : m_thumbnailAssets) {
			const AssetMetadata* metadata = m_context.assets->getMetadata(id);
			if (assets && metadata->type == AssetType::Material) {
				m_contentBrowser.navigate(assets->getRegistry().getAbsolutePath(*metadata).parent_path());
				break;
			}
		}
		m_step = m_thumbnailAssets.empty() ? 100 : 5;
		m_stepFrames = 0;
		return;
	}
	case 5: {
		size_t ready = 0;
		for (const UUID id : m_thumbnailAssets)
			ready += m_contentBrowser.getThumbnails().get(m_context, id).isValid() ? 1 : 0;
		if (ready < m_thumbnailAssets.size() && ++m_stepFrames < 900)
			return;
		check(ready == m_thumbnailAssets.size(), std::format("materyal ve model önizlemeleri çizilir ({}/{})", ready, m_thumbnailAssets.size()));
		m_step = 6;
		m_stepFrames = 0;
		return;
	}
	case 6:
		// Ekran görüntüsü alınabilsin diye biraz beklenir.
		if (++m_stepFrames < 180)
			return;
		m_step = 100;
		return;
	// --- Bitti kriteri, ilk çalıştırma (şablondan yeni proje) ---
	case 200: {
		if (m_frames == 1) {
			// Örnek Behaviour, kullanıcının yazacağı gibi: projenin script klasörüne bir dosya. Editör derleyip yükler
			// (roadmap 8.2); test bu arada diğer adımları yapar, Rotator'ı eklemeden önce bekler (201).
			const std::filesystem::path scripts = m_context.project.getScriptsDirectory() / "Scripts";
			std::error_code ec;
			std::filesystem::create_directories(scripts, ec);
			std::ofstream(scripts / "Rotator.h", std::ios::binary)
				<< "#pragma once\n#include <Catalyst/Script.h>\nusing namespace Catalyst;\n\n"
				<< "// Nesneyi bir eksen etrafında sabit hızla döndürür. Çocukları da onunla birlikte döner.\n"
				<< "class Rotator : public Behaviour {\npublic:\n"
				<< "\tCATALYST_TOOLTIP(\"Derece/saniye\")\n\tfloat speed = 90.0f;\n\tVector3 axis = Vector3::up;\n\n"
				<< "\tvoid onUpdate(Timestep ts) override {\n\t\tgetTransform().rotate(axis, speed * ts);\n\t}\n};\n";
			m_scriptsStarted = std::chrono::steady_clock::now();
		}
		if (m_frames < 30)
			return;
		m_context.assets->waitForLoads();
		UUID model = UUID::invalid();
		for (const AssetMetadata* metadata : m_context.assets->getAssets()) {
			if (metadata->type == AssetType::Model && metadata->hasFile() && !metadata->missing)
				model = metadata->id;
		}
		// Model editör açıkken Assets'e kopyalanır (Explorer'dan sürükler gibi): dosya izleyicisinin görmesi beklenir.
		if (!model.isValid() && m_frames < 900)
			return;
		check(m_context.editScene->getName() == "Main" && m_context.editScene->findByName("Ana Kamera"), "proje şablonun başlangıç sahnesiyle açılır");
		check(model.isValid(), "Assets'e kopyalanan glTF modeli projede görünür (dosya izleyicisi)");
		if (!model.isValid()) {
			m_step = 100;
			return;
		}
		// "Sahneye sürükle": görünümün ortasına bırakılır (sürükle-bırakın kullandığı yol).
		const ImVec2 size = m_sceneView.getViewSize();
		const Entity root = m_sceneView.dropAsset(m_context, model, ImVec2(size.x * 0.5f, size.y * 0.6f));
		check(root && root.getChildCount() > 0, "model sahneye bırakılınca entity'leriyle eklenir");
		if (!root) {
			m_step = 100;
			return;
		}
		m_root = root.getID();

		// Işık ve kamera
		const size_t count = m_context.editScene->getEntityCount();
		const Entity lamp = Actions::createEntity(m_context, Actions::CreateKind::PointLight);
		const Entity camera = Actions::createEntity(m_context, Actions::CreateKind::Camera);
		check(lamp && camera && m_context.editScene->getEntityCount() == count + 2, "ışık ve kamera eklenir");

		// Yerleştir (gizmo bırakılınca oluşan komut)
		const ComponentRef transform{ "Transform" };
		const std::string before = captureComponent(root, transform);
		root.getTransform().position = { 1.5f, 0.0f, -1.0f };
		root.getTransform().scale = Vector3(1.2f);
		m_context.execute(std::make_unique<TransformsCommand>(std::vector<TransformsCommand::Change>{ { m_root, before, captureComponent(root, transform) } }));
		check(root.getTransform().position == Vector3(1.5f, 0.0f, -1.0f), "model yerleştirilir");

		// Inspector'dan değer değiştir, Ctrl+Z ile geri al
		const ComponentRef light{ "Light" };
		const std::string lightBefore = captureComponent(lamp, light);
		lamp.getComponent<Light>()->intensity = 5.0f;
		m_context.execute(std::make_unique<ComponentDataCommand>("Light", lamp.getID(), light, lightBefore, captureComponent(lamp, light)));
		const bool changed = lamp.getComponent<Light>()->intensity == 5.0f;
		m_context.history.undo(m_context);
		check(changed && lamp.getComponent<Light>()->intensity == 1.0f, "Inspector'daki değişiklik Ctrl+Z ile geri alınır");

		m_step = 201;
		return;
	}
	case 201: {
		// Rotator.h derlenip yüklenene kadar (ilk derleme MSBuild'in açılışıyla birkaç saniye sürer).
		const bool registered = ComponentRegistry::findBehaviourType("Rotator") != nullptr;
		const bool compiling = m_hooks.scripting && m_hooks.scripting->isCompiling();
		if (!registered && (compiling || std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(5))
			&& std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::minutes(3))
			return;
		check(registered, "projeye yazılan script derlenip editöre yüklenir (GameModule)");
		const Entity root = m_context.editScene->findByID(m_root);
		m_context.execute(std::make_unique<AddComponentCommand>(m_root, "Rotator", true));
		check(root && SceneHost::getBehaviourCount(root) == 1, "Rotator eklenir");

		const bool saved = m_hooks.save && m_hooks.save();
		check(saved && !m_context.history.isDirty(), "sahne kaydedilir");
		m_step = 100;
		return;
	}
	// --- Bitti kriteri, ikinci çalıştırma (editör kapatılıp açıldı) ---
	case 300: {
		if (m_frames < 30)
			return;
		m_context.assets->waitForLoads();
		auto* assets = dynamic_cast<EditorAssetManager*>(m_context.assets);
		const AssetMetadata* metadata = m_context.assets->getMetadata(m_context.sceneAsset);
		std::string onDisk;
		if (assets && metadata) {
			if (const std::optional<std::string> text = FileSystem::readText(assets->getRegistry().getAbsolutePath(*metadata).string()))
				onDisk = *text;
		}
		m_sceneText = SceneSerializer::serialize(*m_context.editScene);
		// Dosyaya yazılırken sona bir satır sonu eklenir (Yaml::writeFile).
		if (!m_sceneText.ends_with(char(10)))
			m_sceneText.push_back(char(10));
		if (m_sceneText != onDisk) {
			// İlk farklı satır (teşhis için)
			size_t line = 1, i = 0;
			while (i < m_sceneText.size() && i < onDisk.size() && m_sceneText[i] == onDisk[i]) {
				if (m_sceneText[i] == '\n')
					++line;
				++i;
			}
			const auto lineAt = [](const std::string& text, size_t at) {
				const size_t begin = text.rfind('\n', at == 0 ? 0 : at - 1);
				const size_t start = begin == std::string::npos ? 0 : begin + 1;
				return text.substr(start, text.find('\n', start) - start);
			};
			CATALYST_WARN("SELFTEST: {0} / {1} bayt; {2}. satırda fark: '{3}' <> diskte '{4}'", m_sceneText.size(), onDisk.size(), line,
				lineAt(m_sceneText, i), lineAt(onDisk, i));
		}
		check(!onDisk.empty() && m_sceneText == onDisk, "editör kapatılıp açılınca aynı sahne (diskteki dosyayla bayt bayt)");
		Entity root;
		for (const Entity entity : m_context.editScene->getRootEntities()) {
			if (SceneHost::getBehaviourCount(entity) > 0)
				root = entity;
		}
		check(root.isValid(), "Rotator'lı model sahnede");
		if (!root || !m_hooks.play) {
			m_step = 100;
			return;
		}
		m_root = root.getID();
		m_rotationBefore = root.getTransform().rotation;
		m_hooks.play();
		m_stepFrames = 0;
		m_step = 301;
		return;
	}
	case 301: {
		if (++m_stepFrames < 30)
			return;
		const Entity running = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		check(running && running.getTransform().rotation != m_rotationBefore, "Play'de Rotator çalışır (model döner)");
		m_hooks.stop();
		std::string afterStop = SceneSerializer::serialize(*m_context.editScene);
		if (!afterStop.ends_with(char(10)))
			afterStop.push_back(char(10));
		check(!m_context.isPlaying() && afterStop == m_sceneText, "Stop'ta sahne Play öncesi halinde");
		m_step = 100;
		return;
	}
	// --- Hot reload (workflow'un oluşturduğu projede) ---
	case 400: {
		if (m_frames == 1)
			m_scriptsStarted = std::chrono::steady_clock::now();
		if (m_frames < 30)
			return;
		// Motor yeniden derlendiyse modül açılışta bayattır: önce derlenip yüklenmesi beklenir.
		const bool loading = m_hooks.scripting && (m_hooks.scripting->isCompiling() || m_hooks.scripting->isReloadPending());
		if (loading && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::minutes(3))
			return;
		float* speed = rotatorField("speed");
		check(m_hooks.scripting && m_hooks.scripting->getModule().isLoaded() && speed, "proje açılınca oyun modülü yüklü, Rotator sahnede");
		if (!speed) {
			m_step = 100;
			return;
		}
		// Inspector'dan değiştirilmiş bir değer (dosyadaki varsayılan 90).
		*speed = 45.0f;
		// Kod değişir: yeni bir alan.
		writeRotator("\tfloat wobble = 2.5f;\n");
		m_step = 401;
		return;
	}
	case 401: {
		if (!waitForScripts(m_reloadsBefore))
			return;
		const float* speed = rotatorField("speed");
		const float* wobble = rotatorField("wobble");
		check(m_hooks.scripting->getReloadCount() == m_reloadsBefore + 1, "script değişince editör yeniden derleyip yükler (hot reload)");
		check(speed && *speed == 45.0f, "Inspector'daki değer hot reload'dan sonra korunur");
		check(wobble && *wobble == 2.5f, "yeni alan varsayılan değeriyle gelir");
		check(!m_context.history.isDirty(), "hot reload sahneyi değiştirilmiş saymaz");
		// Derleme hatası
		writeRotator("\tfloat broken = undefinedSymbol;\n");
		m_step = 402;
		return;
	}
	case 402: {
		if (!waitForScripts(m_reloadsBefore))
			return;
		const ScriptingSystem& scripting = *m_hooks.scripting;
		bool located = false;
		for (const ScriptDiagnostic& diagnostic : scripting.getDiagnostics())
			located |= diagnostic.severity == ScriptDiagnostic::Severity::Error && diagnostic.file.filename() == "Rotator.h" && diagnostic.line > 0;
		check(scripting.getStatus() == ScriptingSystem::Status::Failed && scripting.getErrorCount() > 0 && located,
			"derleme hatası dosya ve satırıyla bildirilir");
		const float* speed = rotatorField("speed");
		check(scripting.getReloadCount() == m_reloadsBefore && scripting.getModule().isLoaded() && speed && *speed == 45.0f,
			"derleme başarısızsa önceki modül yüklü kalır");
		// Düzelt: ilk haline
		writeRotator("");
		m_step = 403;
		return;
	}
	case 403: {
		if (!waitForScripts(m_reloadsBefore))
			return;
		const float* speed = rotatorField("speed");
		check(m_hooks.scripting->getStatus() == ScriptingSystem::Status::Ready && m_hooks.scripting->getReloadCount() == m_reloadsBefore + 1
			&& speed && *speed == 45.0f && !rotatorField("wobble"), "hata düzeltilince yeniden yüklenir; silinen alan kalkar");
		CATALYST_INFO("SELFTEST: son derleme {0:.1f} sn", m_hooks.scripting->getLastCompileSeconds());
		m_step = 100;
		return;
	}
	// --- Roadmap 8 bitti kriteri (şablondan yeni projede) ---
	case 600: {
		if (m_frames < 30)
			return;
		writePlayerController("");
		m_step = 601;
		return;
	}
	case 601: {
		if (!waitForScripts(m_reloadsBefore))
			return;
		check(ComponentRegistry::findBehaviourType("PlayerController") != nullptr, "PlayerController.h oluşturulup editörden derlenir");
		// Entity'ye ekle, speed'i Inspector'dan ayarla (Inspector'ın kullandığı komut), kaydet.
		const Entity player = Actions::createEntity(m_context, Actions::CreateKind::Cube);
		m_root = player ? player.getID() : UUID::invalid();
		if (player)
			player.setName("Oyuncu");
		m_context.execute(std::make_unique<AddComponentCommand>(m_root, "PlayerController", true));
		const ComponentRef controller{ "PlayerController", true, 0 };
		float* speed = playerSpeed();
		check(player && speed && *speed == 5.0f, "PlayerController entity'ye eklenir");
		if (!speed) {
			m_step = 100;
			return;
		}
		const std::string before = captureComponent(player, controller);
		*speed = 8.0f;
		m_context.execute(std::make_unique<ComponentDataCommand>("speed", m_root, controller, before, captureComponent(player, controller)));
		check(*playerSpeed() == 8.0f, "speed Inspector'dan ayarlanır");
		const bool saved = m_hooks.save && m_hooks.save();
		check(saved, "sahne kaydedilir");
		// Editör açıkken kod değişir (koşma tuşu eklenir) ve kaydedilir.
		writePlayerController("\tfloat sprint = 2.0f;\n");
		m_step = 602;
		return;
	}
	case 602: {
		if (!waitForScripts(m_reloadsBefore))
			return;
		const float* speed = playerSpeed();
		check(m_hooks.scripting->getReloadCount() == m_reloadsBefore + 1 && Reflection::findType("PlayerController")->findField("sprint"),
			"kod değişince editör yeniden derleyip yükler");
		check(speed && *speed == 8.0f, "Inspector'daki speed hot reload'dan sonra korunur");
		check(!m_context.history.isDirty(), "hot reload sahneyi değiştirilmiş saymaz");
		// Play: W basılı (ileri, -Z)
		m_startPosition = m_context.editScene->findByID(m_root).getTransform().position;
		m_sceneText = SceneSerializer::serialize(*m_context.editScene);
		m_hooks.play();
		m_stepFrames = 0;
		m_step = 610;
		return;
	}
	case 610: {
		// Play'de Oyun görünümü odağa gelir; oyun girdiyi ancak o zaman görür (roadmap 9.2).
		if (!GameInput::isEnabled() && ++m_stepFrames < 120)
			return;
		check(GameInput::isEnabled(), "Play'de Oyun görünümü odağa gelir, oyun girdi alır");
		InputState::getGlobal().pressKey(Key::W);
		m_playSeconds = 0.0f;
		m_stepFrames = 0;
		m_step = 603;
		return;
	}
	case 603: {
		// Oyunun bu frame'lerde gördüğü süre (script ts ile çarpar; ilk frame önceki uzun frame'i taşıyabilir).
		m_playSeconds += Time::getUnscaledDeltaTime().getSeconds();
		if (++m_stepFrames < 20)
			return;
		InputState::getGlobal().releaseKey(Key::W);
		const Entity running = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		const Vector3 moved = running ? running.getTransform().position - m_startPosition : Vector3::zero;
		CATALYST_INFO("SELFTEST: W ile {0:.3f} birim, oyun süresi {1:.3f} sn, speed 8 -> beklenen {2:.3f}", -moved.z, m_playSeconds, 8.0f * m_playSeconds);
		check(running && std::abs(-moved.z - 8.0f * m_playSeconds) < 0.01f && std::abs(moved.x) < 1.0e-4f,
			"Play'de W ile ileri gider (speed x süre kadar)");
		InputState::getGlobal().pressKey(Key::D);
		m_startPosition = running ? running.getTransform().position : Vector3::zero;
		m_stepFrames = 0;
		m_step = 604;
		return;
	}
	case 604: {
		if (++m_stepFrames < 10)
			return;
		InputState::getGlobal().releaseKey(Key::D);
		const Entity running = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		check(running && running.getTransform().position.x > m_startPosition.x + 0.02f, "Play'de D ile sağa gider");
		// Başka bir panele tıklanınca (Proje) tuşlar oyuna gitmez.
		ImGui::SetWindowFocus(m_contentBrowser.getTitle());
		m_stepFrames = 0;
		m_step = 611;
		return;
	}
	case 611: {
		if (GameInput::isEnabled() && ++m_stepFrames < 60)
			return;
		const Entity running = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		m_startPosition = running ? running.getTransform().position : Vector3::zero;
		InputState::getGlobal().pressKey(Key::W);
		m_stepFrames = 0;
		m_step = 612;
		return;
	}
	case 612: {
		if (++m_stepFrames < 10)
			return;
		InputState::getGlobal().releaseKey(Key::W);
		const Entity running = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		check(!GameInput::isEnabled() && running && running.getTransform().position == m_startPosition,
			"Oyun görünümü odakta değilken tuşlar oyuna gitmez");
		m_hooks.stop();
		std::string afterStop = SceneSerializer::serialize(*m_context.editScene);
		check(!m_context.isPlaying() && afterStop == m_sceneText, "Stop'ta sahne Play öncesi halinde");
		// Derleme hatası
		writePlayerController("\tfloat sprint = 2.0f\n");	// noktalı virgül yok
		m_step = 605;
		return;
	}
	case 605: {
		if (!waitForScripts(m_reloadsBefore))
			return;
		const ScriptingSystem& scripting = *m_hooks.scripting;
		const std::filesystem::path file = m_context.project.getScriptsDirectory() / "Scripts" / "PlayerController.h";
		// Console'daki satır: tıklanınca açılacak konum o satırdan çözülür.
		bool opensAtLine = false;
		std::vector<LogEntry> entries;
		Log::getBuffer().copySince(0, entries);
		for (const LogEntry& entry : entries) {
			if (entry.level < LogLevel::Error || entry.message.find("PlayerController.h(") == std::string::npos)
				continue;
			const std::optional<SourceLocation> location = ExternalEditor::parseLocation(entry.message, m_context.project.getRoot());
			std::error_code ec;
			opensAtLine |= location && std::filesystem::equivalent(location->file, file, ec) && location->line > 0;
		}
		check(scripting.getStatus() == ScriptingSystem::Status::Failed && scripting.getErrorCount() > 0, "derleme hatası bildirilir");
		check(opensAtLine, "hata Console'da dosya:satır ile, tıklanınca açılacak konumuyla");
		check(scripting.getModule().isLoaded() && playerSpeed() && *playerSpeed() == 8.0f, "derleme başarısızsa önceki sürüm çalışmaya devam eder");
		writePlayerController("\tfloat sprint = 2.0f;\n");
		m_step = 606;
		return;
	}
	case 606: {
		if (!waitForScripts(m_reloadsBefore))
			return;
		check(m_hooks.scripting->getStatus() == ScriptingSystem::Status::Ready && playerSpeed() && *playerSpeed() == 8.0f,
			"hata düzeltilince yeniden yüklenir");
		m_step = 100;
		return;
	}
	// --- Input v2 (roadmap 9.2), şablondan yeni projede ---
	case 700: {
		if (m_frames == 1) {
			const std::filesystem::path scripts = m_context.project.getScriptsDirectory() / "Scripts";
			std::error_code ec;
			std::filesystem::create_directories(scripts, ec);
			std::ofstream(scripts / "InputProbe.h", std::ios::binary)
				<< "#pragma once\n#include <Catalyst/Script.h>\nusing namespace Catalyst;\n\n"
				<< "// Action'ların değerlerini alanlara yazar (test okur).\n"
				<< "class InputProbe : public Behaviour {\npublic:\n"
				<< "\tVector2 move;\n\tfloat fire = 0.0f;\n\tint jumps = 0;\n\tbool jumpHeld = false;\n\tbool gamepad = false;\n\n"
				<< "\tvoid onUpdate(Timestep ts) override {\n"
				<< "\t\tmove = Input::getActionVector(\"Move\");\n"
				<< "\t\tfire = Input::getActionValue(\"Fire\");\n"
				<< "\t\tjumpHeld = Input::isActionHeld(\"Jump\");\n"
				<< "\t\tif (Input::isActionDown(\"Jump\"))\n\t\t\t++jumps;\n"
				<< "\t\tgamepad = Input::isGamepadConnected();\n"
				<< "\t}\n};\n";
			m_scriptsStarted = std::chrono::steady_clock::now();
			m_reloadsBefore = 0;
		}
		if (m_frames < 30)
			return;
		m_step = 701;
		return;
	}
	case 701: {
		if (!waitForScripts(m_reloadsBefore) && ComponentRegistry::findBehaviourType("InputProbe") == nullptr)
			return;
		check(ComponentRegistry::findBehaviourType("InputProbe") != nullptr, "action'ları okuyan script derlenir");
		const Entity probe = Actions::createEntity(m_context, Actions::CreateKind::Empty);
		m_root = probe ? probe.getID() : UUID::invalid();
		m_context.execute(std::make_unique<AddComponentCommand>(m_root, "InputProbe", true));
		m_hooks.play();
		m_stepFrames = 0;
		m_step = 702;
		return;
	}
	case 702: {
		if (!GameInput::isEnabled() && ++m_stepFrames < 120)
			return;
		check(GameInput::isEnabled(), "Play'de Oyun görünümü odağa gelir");
		InputState::getGlobal().pressKey(Key::W);
		InputState::getGlobal().pressKey(Key::D);
		m_stepFrames = 0;
		m_step = 703;
		return;
	}
	case 703: {
		if (++m_stepFrames < 3)
			return;
		const auto* move = static_cast<const Vector2*>(runtimeField(m_root, "InputProbe", "move"));
		check(move && std::abs(move->x - 0.7071f) < 0.001f && std::abs(move->y - 0.7071f) < 0.001f, "Move: W + D çaprazda (0.71, 0.71)");
		InputState::getGlobal().releaseKey(Key::W);
		InputState::getGlobal().releaseKey(Key::D);
		// Gamepad (simüle): A basılı, sol çubuk sağa, sağ tetik 0.8
		InputState& input = InputState::getGlobal();
		input.setGamepadSimulated(0, true);
		InputState::GamepadButtons buttons{};
		buttons[GamepadButton::A] = true;
		InputState::GamepadAxes axes{};
		axes[GamepadAxis::LeftX] = 1.0f;
		axes[GamepadAxis::RightTrigger] = 0.8f;
		input.setGamepad(0, true, buttons, axes);
		m_stepFrames = 0;
		m_step = 704;
		return;
	}
	case 704: {
		if (++m_stepFrames < 4)
			return;
		const auto* move = static_cast<const Vector2*>(runtimeField(m_root, "InputProbe", "move"));
		const auto* fire = static_cast<const float*>(runtimeField(m_root, "InputProbe", "fire"));
		const auto* jumps = static_cast<const int32_t*>(runtimeField(m_root, "InputProbe", "jumps"));
		const auto* jumpHeld = static_cast<const bool*>(runtimeField(m_root, "InputProbe", "jumpHeld"));
		const auto* gamepad = static_cast<const bool*>(runtimeField(m_root, "InputProbe", "gamepad"));
		check(gamepad && *gamepad, "gamepad bağlı görünür");
		check(move && std::abs(move->x - 1.0f) < 0.001f && std::abs(move->y) < 0.001f, "Move: sol çubuk");
		check(jumps && *jumps == 1 && jumpHeld && *jumpHeld, "Jump: gamepad A bir kez Down, sonra Held");
		check(fire && std::abs(*fire - 0.75f) < 0.001f, "Fire: sağ tetik (ölü bölgeyle 0.75)");
		// Başka bir panele tıklanınca oyun girdi görmez (gamepad dahil).
		InputState::getGlobal().setGamepad(0, true, {}, {});
		ImGui::SetWindowFocus(m_contentBrowser.getTitle());
		m_stepFrames = 0;
		m_step = 705;
		return;
	}
	case 705: {
		if (GameInput::isEnabled() && ++m_stepFrames < 60)
			return;
		InputState::GamepadButtons buttons{};
		buttons[GamepadButton::A] = true;
		InputState::getGlobal().setGamepad(0, true, buttons, {});
		InputState::getGlobal().pressKey(Key::W);
		m_stepFrames = 0;
		m_step = 706;
		return;
	}
	case 706: {
		if (++m_stepFrames < 4)
			return;
		const auto* move = static_cast<const Vector2*>(runtimeField(m_root, "InputProbe", "move"));
		const auto* jumps = static_cast<const int32_t*>(runtimeField(m_root, "InputProbe", "jumps"));
		check(!GameInput::isEnabled() && move && *move == Vector2::zero && jumps && *jumps == 1,
			"Oyun görünümü odakta değilken oyun girdi görmez (klavye ve gamepad)");
		InputState::getGlobal().releaseKey(Key::W);
		InputState::getGlobal().setGamepad(0, false);
		InputState::getGlobal().setGamepadSimulated(0, false);
		m_hooks.stop();
		m_step = 100;
		return;
	}
	// --- Fizik (roadmap 9.1), şablondan yeni projede ---
	case 800: {
		if (m_frames < 30)
			return;
		const Entity cube = Actions::createEntity(m_context, Actions::CreateKind::Cube);
		m_root = cube ? cube.getID() : UUID::invalid();
		check(cube && cube.getComponent<BoxCollider>() != nullptr, "menüden oluşturulan küp collider'ıyla gelir");
		const Entity ground = m_context.editScene->findByName("Zemin");
		check(ground && ground.getComponent<BoxCollider>() != nullptr, "şablonun zemininde collider var");
		if (!cube) {
			m_step = 100;
			return;
		}
		const ComponentRef transform{ "Transform" };
		const std::string before = captureComponent(cube, transform);
		cube.getTransform().position = Vector3(0.0f, 4.0f, 0.0f);
		m_context.execute(std::make_unique<TransformsCommand>(std::vector<TransformsCommand::Change>{ { m_root, before, captureComponent(cube, transform) } }));
		m_context.execute(std::make_unique<AddComponentCommand>(m_root, "RigidBody", false));
		check(cube.getComponent<RigidBody>() != nullptr, "RigidBody eklenir");
		m_hooks.simulate();
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 801;
		return;
	}
	case 801: {
		// Koşul gerçekleşene kadar (en çok 20 sn): frame hızı düşükse (ör. ekran uykudayken sunum yavaşlar) fizik de
		// yavaşlar (frame başına en çok 4 adım); test duvar saatine bağlı olmasın.
		const Entity simulated = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		const bool settled = simulated && std::abs(simulated.getTransform().position.y - 0.5f) < 0.006f;
		if (!settled && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(20))
			return;
		const Entity edited = m_context.editScene->findByID(m_root);
		CATALYST_INFO("SELFTEST: Simulate'te küp y = {0:.3f}", simulated ? simulated.getTransform().position.y : -1.0f);
		check(m_context.playState == PlayState::Simulate && simulated && std::abs(simulated.getTransform().position.y - 0.5f) < 0.006f,
			"Simulate'te küp zemine düşüp oturur");
		check(edited && edited.getTransform().position.y == 4.0f, "Simulate düzenlenen sahneyi değiştirmez");
		m_hooks.stop();
		check(!m_context.isPlaying() && !m_context.runtimeScene, "Stop'ta Simulate biter");
		m_hooks.play();
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 802;
		return;
	}
	case 802: {
		const Entity running = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		const bool landed = running && std::abs(running.getTransform().position.y - 0.5f) < 0.006f;
		if (!landed && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(20))
			return;
		CATALYST_INFO("SELFTEST: Play'de küp y = {0:.3f}", running ? running.getTransform().position.y : -1.0f);
		check(running && std::abs(running.getTransform().position.y - 0.5f) < 0.006f, "Play'de küp zemine düşüp oturur");
		m_hooks.stop();
		const Entity edited = m_context.editScene->findByID(m_root);
		check(edited && edited.getTransform().position.y == 4.0f, "Stop'ta sahne Play öncesi halinde");
		// 9.1b: temas olayları ve sorgular gerçek bir script'te (oyun modülünün DLL'i üzerinden).
		const std::filesystem::path scripts = m_context.project.getScriptsDirectory() / "Scripts";
		std::error_code ec;
		std::filesystem::create_directories(scripts, ec);
		std::ofstream(scripts / "ImpactCounter.h", std::ios::binary | std::ios::trunc)
			<< "#pragma once\n#include <Catalyst/Script.h>\nusing namespace Catalyst;\n\n"
			<< "class ImpactCounter : public Behaviour {\npublic:\n"
			<< "\tint hits = 0;\n\tint triggers = 0;\n\tfloat groundDistance = -1.0f;\n\n"
			<< "\tvoid onCollisionEnter(const Collision& collision) override {\n"
			<< "\t\t++hits;\n\t\tDebug::log(\"SELFTEST: çarpışma: {} (hız {:.1f})\", collision.other.getName(), collision.relativeVelocity.length());\n\t}\n"
			<< "\tvoid onTriggerEnter(Entity) override { ++triggers; }\n"
			<< "\tvoid onUpdate(Timestep) override {\n"
			<< "\t\tRaycastHit hit;\n"
			<< "\t\tgroundDistance = Physics::raycast(getTransform().position, Vector3::down, hit, 20.0f) ? hit.distance : -1.0f;\n"
			<< "\t}\n};\n";
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_reloadsBefore = m_hooks.scripting ? m_hooks.scripting->getReloadCount() : 0;
		m_step = 803;
		return;
	}
	case 803: {
		if (!waitForScripts(m_reloadsBefore) && ComponentRegistry::findBehaviourType("ImpactCounter") == nullptr)
			return;
		check(ComponentRegistry::findBehaviourType("ImpactCounter") != nullptr, "temas olaylarını dinleyen script derlenir");
		m_context.execute(std::make_unique<AddComponentCommand>(m_root, "ImpactCounter", true));
		// Küpün düşerken içinden geçeceği tetik bölgesi; katmanı komutla değişir ve geri alınır.
		const Entity zone = Actions::createEntity(m_context, Actions::CreateKind::Empty);
		if (zone) {
			const UUID zoneID = zone.getID();
			const ComponentRef transform{ "Transform" };
			const std::string before = captureComponent(zone, transform);
			zone.getTransform().position = Vector3(0.0f, 2.0f, 0.0f);
			m_context.execute(std::make_unique<TransformsCommand>(std::vector<TransformsCommand::Change>{ { zoneID, before, captureComponent(zone, transform) } }));
			m_context.execute(std::make_unique<AddComponentCommand>(zoneID, "BoxCollider", false));
			const ComponentRef box{ "BoxCollider" };
			const std::string boxBefore = captureComponent(zone, box);
			BoxCollider* collider = zone.getComponent<BoxCollider>();
			collider->size = Vector3(3.0f, 0.5f, 3.0f);
			collider->isTrigger = true;
			m_context.execute(std::make_unique<ComponentDataCommand>("BoxCollider", zoneID, box, boxBefore, captureComponent(zone, box)));
			const EntityHeader header = EntityHeader::capture(zone);
			EntityHeader moved = header;
			moved.layer = LayerMask::IgnoreRaycast;
			m_context.execute(std::make_unique<EntityHeaderCommand>("Katman", zoneID, header, moved));
			check(zone.getLayer() == LayerMask::IgnoreRaycast, "katman komutla değişir");
			m_context.history.undo(m_context);
			check(m_context.editScene->findByID(zoneID).getLayer() == LayerMask::Default, "katman değişikliği geri alınır");
		}
		m_hooks.play();
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 804;
		return;
	}
	case 804: {
		const auto* landedDistance = static_cast<const float*>(runtimeField(m_root, "ImpactCounter", "groundDistance"));
		const bool landed = landedDistance && std::abs(*landedDistance - 0.5f) < 0.02f;
		if (!landed && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(20))
			return;
		m_stepFrames = 0;
		m_step = 805;
		return;
	}
	case 805: {
		// Oturduktan sonra bir süre daha (uyusun): temas yeniden Enter üretmemeli.
		if (++m_stepFrames < 60)
			return;
		const auto* hits = static_cast<const int*>(runtimeField(m_root, "ImpactCounter", "hits"));
		const auto* triggers = static_cast<const int*>(runtimeField(m_root, "ImpactCounter", "triggers"));
		const auto* distance = static_cast<const float*>(runtimeField(m_root, "ImpactCounter", "groundDistance"));
		CATALYST_INFO("SELFTEST: script: {0} çarpışma, {1} tetik, zemine {2:.3f}", hits ? *hits : -1, triggers ? *triggers : -1, distance ? *distance : -1.0f);
		check(hits && *hits == 1, "onCollisionEnter zemine bir kez gelir (uyuyunca yeniden gelmez)");
		check(triggers && *triggers == 1, "onTriggerEnter düşerken geçilen bölgede bir kez gelir");
		check(distance && std::abs(*distance - 0.5f) < 0.02f, "Physics::raycast küpün kendisini değil zemini görür (0.5)");
		m_hooks.stop();
		m_context.selection.select(m_root);	// collider'ı sahne görünümünde (ekran görüntüsü için)
		m_step = 100;
		return;
	}
	// --- Prefab'lar, şablondan yeni projede ---
	case 900: {
		if (m_frames < 30)
			return;
		const Entity cube = Actions::createEntity(m_context, Actions::CreateKind::Cube);
		const Entity lamp = cube ? Actions::createEntity(m_context, Actions::CreateKind::PointLight, cube) : Entity();
		if (!cube || !lamp) {
			check(false, "küp ve ışıklı çocuğu oluşturulur");
			m_step = 100;
			return;
		}
		m_root = cube.getID();
		m_prefabName = cube.getName();
		const UUID lampId = lamp.getID();
		m_prefab = Actions::createPrefab(m_context, cube, m_context.project.getAssetsDirectory() / "Prefabs");
		const AssetMetadata* metadata = m_context.assets->getMetadata(m_prefab);
		CATALYST_INFO("SELFTEST: prefab: {0} (ad '{1}')", metadata ? metadata->path : std::string("(yok)"), m_prefabName);
		check(metadata && metadata->path == "Prefabs/" + m_prefabName + ".cprefab", "küpten Prefabs/<adı>.cprefab oluşur");
		check(PrefabUtility::isInstanceRoot(cube) && m_context.editScene->findByID(lampId) == lamp && PrefabUtility::isPartOfInstance(lamp),
			"küp kimlikleri değişmeden prefab'ın örneği olur");
		// İkinci örnek (sahneye sürükleme gibi) ve ışığında override
		const Vector3 position(3.0f, 0.0f, 0.0f);
		const Entity second = Actions::instantiatePrefab(m_context, m_prefab, {}, &position);
		m_second = second ? second.getID() : UUID::invalid();
		const Entity secondLamp = second ? second.getChild(0) : Entity();
		check(second && secondLamp && secondLamp.getID() != lampId && second.getTransform().position == position,
			"ikinci örnek kendi kimlikleriyle, bırakılan yerde");
		if (secondLamp) {
			const ComponentRef light{ "Light" };
			const std::string before = captureComponent(secondLamp, light);
			secondLamp.getComponent<Light>()->intensity = 7.0f;
			m_context.execute(std::make_unique<ComponentDataCommand>("Light", secondLamp.getID(), light, before, captureComponent(secondLamp, light)));
			const std::vector<std::string> overridden = PrefabUtility::getOverriddenProperties(secondLamp);
			check(std::find(overridden.begin(), overridden.end(), "Light.intensity") != overridden.end(), "örneğin ışık şiddeti override olur");
		}
		check(m_hooks.save(), "sahne kaydedilir");
		const std::filesystem::path scenePath = m_context.project.getAssetsDirectory() / "Scenes" / "Main.cscene";
		std::ifstream file(scenePath, std::ios::binary);
		const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		check(text.find("prefab:") != std::string::npos && text.find("intensity: 7") != std::string::npos,
			"sahne dosyasında örnekler prefab kaydı ve override'larıyla");
		// Prefab modu
		m_hooks.openPrefab(m_prefab);
		m_step = 901;
		return;
	}
	case 901: {
		const std::vector<Entity> roots = m_context.editScene->getRootEntities();
		check(m_context.editingPrefab == m_prefab && roots.size() == 1 && roots.front().getName() == m_prefabName, "prefab modunda prefab'ın içeriği açılır");
		if (roots.size() != 1) {
			m_step = 100;
			return;
		}
		const Entity prefabRoot = roots.front();
		m_context.execute(std::make_unique<AddComponentCommand>(prefabRoot.getID(), "RigidBody", false));
		// Yeni nesne prefab'ın kökünün altına
		const Entity extra = Actions::createEntity(m_context, Actions::CreateKind::Empty);
		check(extra && extra.getParent() == prefabRoot, "prefab modunda yeni nesne kökün altına");
		if (const Entity lamp = prefabRoot.getChild(0)) {
			const ComponentRef light{ "Light" };
			const std::string before = captureComponent(lamp, light);
			lamp.getComponent<Light>()->intensity = 2.0f;
			m_context.execute(std::make_unique<ComponentDataCommand>("Light", lamp.getID(), light, before, captureComponent(lamp, light)));
		}
		check(m_hooks.save(), "prefab kaydedilir");
		m_hooks.closePrefab();
		check(!m_context.editingPrefab.isValid() && m_context.editScene->findByID(m_root), "sahneye dönülür");
		m_stepFrames = 0;
		m_step = 902;
		return;
	}
	case 902: {
		if (++m_stepFrames < 3)
			return;	// örnekler bir sonraki güncellemede eşitlenir
		const Entity first = m_context.editScene->findByID(m_root);
		const Entity second = m_context.editScene->findByID(m_second);
		const auto intensity = [](Entity entity) {
			const Entity lamp = entity ? entity.getChild(0) : Entity();
			const Light* light = lamp ? lamp.getComponent<Light>() : nullptr;
			return light ? light->intensity : -1.0f;
		};
		check(first && second && first.hasComponent<RigidBody>() && second.hasComponent<RigidBody>() && first.getChildCount() == 2,
			"prefab'daki değişiklik (RigidBody, yeni çocuk) bütün örneklere yayılır");
		check(intensity(first) == 2.0f && intensity(second) == 7.0f, "örneğin override'ı korunur, diğer örnek prefab'ın değerini alır");
		// Apply: ikinci örneğin şiddeti prefab'a
		Actions::applyPrefab(m_context, second);
		check(intensity(first) == 7.0f && !PrefabUtility::hasOverrides(second), "Uygula: değişiklik prefab'a ve öbür örneğe geçer");
		// Revert (undo/redo ile)
		const EntityHeader header = EntityHeader::capture(first);
		EntityHeader renamed = header;
		renamed.name = "Değişik";
		m_context.execute(std::make_unique<EntityHeaderCommand>("Yeniden adlandır", m_root, header, renamed));
		Actions::revertPrefab(m_context, first);
		check(m_context.editScene->findByID(m_root).getName() == m_prefabName, "Geri dön: ad prefab'ınkine döner");
		m_context.history.undo(m_context);
		check(m_context.editScene->findByID(m_root).getName() == "Değişik", "Geri dön geri alınır");
		m_context.history.redo(m_context);
		check(m_context.editScene->findByID(m_root).getName() == m_prefabName, "Geri dön yinelenir");
		// Unpack (undo ile)
		Actions::unpackPrefab(m_context, m_context.editScene->findByID(m_second));
		check(!PrefabUtility::isPartOfInstance(m_context.editScene->findByID(m_second)), "bağlantı koparılır");
		m_context.history.undo(m_context);
		check(PrefabUtility::isInstanceRoot(m_context.editScene->findByID(m_second)), "bağlantı koparma geri alınır");
		check(m_hooks.save(), "sahne yeniden kaydedilir");
		// Kaydedilen sahne açılınca örnekler prefab'ın son haliyle
		std::string error;
		const std::unique_ptr<Scene> loaded = SceneSerializer::load(m_context.project.getAssetsDirectory() / "Scenes" / "Main.cscene", &error);
		const Entity loadedSecond = loaded ? loaded->findByID(m_second) : Entity();
		check(loadedSecond && PrefabUtility::isInstanceRoot(loadedSecond) && intensity(loadedSecond) == 7.0f && loadedSecond.hasComponent<RigidBody>(),
			"kaydedilen sahne açılınca örnekler prefab'ın son haliyle");
		m_context.selection.select(m_second);
		m_step = 100;
		return;
	}
	// --- IDE'de açma (pencereyi betik denetler) ---
	case 500: {
		if (m_frames < 30)
			return;
		const std::filesystem::path file = m_context.project.getScriptsDirectory() / "Scripts" / "Rotator.h";
		check(std::filesystem::exists(file) && m_context.openScript != nullptr, "açılacak script var");
		if (m_context.openScript)
			m_context.openScript(file, 7, 2);
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 501;
		return;
	}
	case 501: {
		const bool busy = m_hooks.externalEditor && m_hooks.externalEditor->isBusy();
		if (busy && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::minutes(3))
			return;
		check(!busy, "düzenleyiciye açma işi bitti");
		m_step = 100;
		return;
	}
	// --- Ses (roadmap 9.3), şablondan yeni projede ---
	case 1000: {
		if (m_frames < 30)
			return;
		const Entity camera = m_context.editScene->findByName("Ana Kamera");
		check(camera && camera.hasComponent<AudioListener>(), "şablonun kamerasında AudioListener var");
		writeTestWav(m_context.project.getAssetsDirectory() / "Sounds" / "Bip.wav", 1.0f, 22050);
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 1001;
		return;
	}
	case 1001: {
		// Dosya izleyicisi yeni dosyayı görene kadar.
		const UUID clip = m_context.assets->findByPath("Sounds/Bip.wav");
		if (!clip.isValid() && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(10))
			return;
		const AssetMetadata* metadata = clip.isValid() ? m_context.assets->getMetadata(clip) : nullptr;
		check(metadata && metadata->type == AssetType::AudioClip, "ses dosyası asset olur (AudioClip)");
		if (!metadata) {
			m_step = 100;
			return;
		}
		m_clip = clip;
		m_context.assets->getAudioClip(clip);	// yüklemeyi başlatır
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 1002;
		return;
	}
	case 1002: {
		const std::shared_ptr<const AudioClipData> data = m_context.assets->getAudioClip(m_clip);
		if (!data && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(10))
			return;
		check(data && std::abs(data->getLength() - 1.0f) < 0.01f && data->waveform.size() == AudioClipData::WaveformResolution,
			"ses yüklenir (1 sn, dalga formu)");
		check(std::filesystem::exists(m_context.project.getAssetsDirectory() / "Sounds" / "Bip.wav.meta"), "ses dosyasının .meta'sı yazılır");
		// Inspector'daki "Dinle"
		AudioEngine::playPreview(data);
		check(AudioEngine::isPreviewPlaying() && AudioEngine::getPreviewClip() == data.get(), "önizleme çalar");
		AudioEngine::stopPreview();
		check(!AudioEngine::isPreviewPlaying(), "önizleme durur");

		// Sahneye bırakmak gibi: sesi çalan nesne; geri alınır, yinelenir.
		const Entity source = Actions::createAudioSource(m_context, m_clip);
		const AudioSource* component = source ? source.getComponent<AudioSource>() : nullptr;
		check(component && component->clip.getID() == m_clip && source.getName() == "Bip", "ses dosyasından AudioSource'lu nesne (adı dosyanın adı)");
		if (!source) {
			m_step = 100;
			return;
		}
		m_root = source.getID();
		m_context.history.undo(m_context);
		check(!m_context.editScene->findByID(m_root), "sesten nesne oluşturma geri alınır");
		m_context.history.redo(m_context);
		const Entity restored = m_context.editScene->findByID(m_root);
		check(restored && restored.hasComponent<AudioSource>(), "yinelenir");
		if (!restored) {
			m_step = 100;
			return;
		}
		// Inspector'dan değiştirmek gibi: döngü ve 3D.
		const ComponentRef audioRef{ "AudioSource" };
		const std::string before = captureComponent(restored, audioRef);
		AudioSource* editable = restored.getComponent<AudioSource>();
		editable->loop = true;
		editable->spatial = true;
		editable->maxDistance = 8.0f;
		m_context.execute(std::make_unique<ComponentDataCommand>("AudioSource", m_root, audioRef, before, captureComponent(restored, audioRef)));

		const Entity menuSource = Actions::createEntity(m_context, Actions::CreateKind::AudioSource);
		check(menuSource && menuSource.hasComponent<AudioSource>(), "menüden Ses Kaynağı");

		// Ses API'sini kullanan script (AudioClip alanı CatalystHeaderTool'dan geçer, fonksiyonlar motorun DLL'inden).
		const std::filesystem::path scripts = m_context.project.getScriptsDirectory() / "Scripts";
		std::error_code ec;
		std::filesystem::create_directories(scripts, ec);
		std::ofstream(scripts / "Beeper.h", std::ios::binary | std::ios::trunc)
			<< "#pragma once\n#include <Catalyst/Script.h>\nusing namespace Catalyst;\n\n"
			<< "class Beeper : public Behaviour {\npublic:\n"
			<< "\tAudioClip extra;\n\tbool played = false;\n\n"
			<< "\tvoid onStart() override {\n"
			<< "\t\tAudioSource* source = getComponent<AudioSource>();\n"
			<< "\t\tif (!source)\n\t\t\treturn;\n"
			<< "\t\tsource->playOneShot(source->clip, 0.5f);\n"
			<< "\t\tAudio::playClipAtPoint(source->clip, getTransform().getWorldPosition());\n"
			<< "\t\tAudio::setVolume(AudioGroup::Music, 0.8f);\n"
			<< "\t\tplayed = source->isPlaying() && Audio::getVolume(AudioGroup::Music) > 0.79f;\n"
			<< "\t\tDebug::log(\"SELFTEST: Beeper: {} ({:.1f} sn)\", source->clip.getName(), source->clip.getLength());\n"
			<< "\t}\n};\n";
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_reloadsBefore = m_hooks.scripting ? m_hooks.scripting->getReloadCount() : 0;
		m_step = 1003;
		return;
	}
	case 1003: {
		if (!waitForScripts(m_reloadsBefore) && ComponentRegistry::findBehaviourType("Beeper") == nullptr)
			return;
		const Reflection::TypeInfo* type = Reflection::findType("Beeper");
		const Reflection::FieldInfo* field = type ? type->findField("extra") : nullptr;
		check(field && field->kind == Reflection::FieldKind::AudioClip, "script'teki AudioClip alanı kaydedilir (Inspector'da asset alanı)");
		m_context.execute(std::make_unique<AddComponentCommand>(m_root, "Beeper", true));
		m_hooks.play();
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 1004;
		return;
	}
	case 1004: {
		const auto* played = static_cast<const bool*>(runtimeField(m_root, "Beeper", "played"));
		const Entity running = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		const AudioSource* source = running ? running.getComponent<AudioSource>() : nullptr;
		const bool ready = played && *played && source && source->getTime() > 0.2f;
		if (!ready && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(10))
			return;
		const AudioWorld* world = m_context.runtimeScene ? SceneHost::getAudio(*m_context.runtimeScene) : nullptr;
		CATALYST_INFO("SELFTEST: ses: {0} ses çalıyor, kaynak {1:.2f} sn ({2})", world ? world->getVoiceCount() : 0,
			source ? source->getTime() : -1.0f, AudioEngine::hasDevice() ? "ses kartı" : "cihazsız");
		check(source && source->isPlaying(), "Play'de ses kaynağı çalar (playOnStart)");
		check(source && source->getTime() > 0.2f, "ses ilerler");
		check(played && *played, "script: playOneShot, Audio::playClipAtPoint, Audio::setVolume");
		check(world && world->getVoiceCount() >= 2, "kaynağın sesi ve script'in sesleri birlikte çalar");
		// Duraklat: oyunun sesleri olduğu yerde bekler.
		m_context.playState = PlayState::Paused;
		m_stepFrames = 0;
		m_step = 1005;
		return;
	}
	case 1005: {
		if (++m_stepFrames < 5)
			return;
		check(AudioEngine::isGamePaused(), "duraklatınca oyunun sesi bekler");
		m_context.playState = PlayState::Play;
		// Oyun görünümündeki "sesi kapat" (kullanıcının tercihi test sonunda eski haline döner).
		m_mutedBefore = AudioEngine::isMuted();
		AudioEngine::setMuted(true);
		m_stepFrames = 0;
		m_step = 1006;
		return;
	}
	case 1006: {
		if (++m_stepFrames < 3)
			return;
		check(!AudioEngine::isGamePaused(), "devam edince ses sürer");
		check(AudioEngine::isMuted(), "oyunun sesi kapatılır");
		AudioEngine::setMuted(m_mutedBefore);
		m_hooks.stop();
		check(!m_context.runtimeScene && !AudioEngine::isGamePaused(), "Stop'ta oyunun sesleri biter");
		check(Audio::getVolume(AudioGroup::Music) > 0.79f, "script'in değiştirdiği seviye Stop'ta kalır (bir sonraki Play ayarlarla başlar)");
		check(m_hooks.save && m_hooks.save(), "sahne kaydedilir");
		std::ifstream file(m_context.project.getAssetsDirectory() / "Scenes" / "Main.cscene", std::ios::binary);
		const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		check(text.find("AudioSource:") != std::string::npos && text.find(std::format("{:016X}", m_clip.getValue())) != std::string::npos,
			"sahne dosyasında AudioSource ve sesin kimliği");
		m_context.selection.select(m_root);	// menzil küreleri sahne görünümünde (ekran görüntüsü için)
		m_step = 100;
		return;
	}
	// --- Animasyon (roadmap 9.5), şablondan yeni projede; Models/Worm.gltf'i test eden betik kopyalar ---
	case 1100: {
		if (m_frames < 30)
			return;
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 1101;
		return;
	}
	case 1101: {
		const UUID model = m_context.assets->findByPath("Models/Worm.gltf");
		const bool loaded = model.isValid() && m_context.assets->getModel(model) != nullptr;
		if (!loaded && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(30))
			return;
		check(loaded, "skin'li ve animasyonlu model yüklenir (Models/Worm.gltf)");
		if (!loaded) {
			m_step = 100;
			return;
		}
		// Sahneye bırakmak: node ağacı, kemikli SkinnedMeshRenderer, klipli Animator (tek undo adımı).
		const ImVec2 size = m_sceneView.getViewSize();
		const Entity root = m_sceneView.dropAsset(m_context, model, ImVec2(size.x * 0.5f, size.y * 0.6f));
		check(root && root.getName() == "Worm", "model sahneye bırakılır");
		if (!root) {
			m_step = 100;
			return;
		}
		m_root = root.getID();
		const Entity armature = root.findChild("Armature");
		const Entity bone0 = armature ? armature.findChild("Bone0") : Entity();
		const Entity bone1 = bone0 ? bone0.findChild("Bone1") : Entity();
		const Entity body = root.findChild("Body");
		const SkinnedMeshRenderer* renderer = body ? body.getComponent<SkinnedMeshRenderer>() : nullptr;
		const GpuMesh* mesh = renderer ? m_context.assets->getMesh(renderer->mesh.getID()) : nullptr;
		check(renderer && renderer->bones.size() == 4 && renderer->bones[1] == bone1, "Body'de kemikleri bağlı SkinnedMeshRenderer");
		check(mesh && mesh->isSkinned() && mesh->skin->getJointCount() == 4, "mesh GPU'da skin'li (eklem ağırlıkları, 4 eklem)");
		const Animator* animator = root.getComponent<Animator>();
		check(animator && animator->clips.size() == 3 && animator->clips[0].getName() == "Wave", "kökte 3 klipli Animator");
		if (!renderer || !bone1) {
			m_step = 100;
			return;
		}
		m_body = body.getID();
		m_bone = bone1.getID();
		m_context.history.undo(m_context);
		check(!m_context.editScene->findByID(m_root), "modeli bırakma geri alınır");
		m_context.history.redo(m_context);
		check(m_context.editScene->findByID(m_body).getComponent<SkinnedMeshRenderer>() != nullptr, "yinelenir (kemik bağlantılarıyla)");

		// Animator API'sini kullanan script: Wave biraz ilerleyince Bend'e bir kez geçer.
		const std::filesystem::path scripts = m_context.project.getScriptsDirectory() / "Scripts";
		std::error_code ec;
		std::filesystem::create_directories(scripts, ec);
		std::ofstream(scripts / "Dancer.h", std::ios::binary | std::ios::trunc)
			<< "#pragma once\n#include <Catalyst/Script.h>\nusing namespace Catalyst;\n\n"
			<< "class Dancer : public Behaviour {\npublic:\n"
			<< "\tAnimationClip favorite;\n\tbool sawWave = false;\n\tbool switched = false;\n"
			<< "\tAnimationCurve sway = AnimationCurve::easeInOut(0.0f, 0.0f, 1.0f, 2.0f);\n\tfloat swayAtHalf = -1.0f;\n\n"
			<< "\tvoid onUpdate(Timestep) override {\n"
			<< "\t\tswayAtHalf = sway.evaluate(0.5f);\n"
			<< "\t\tAnimator* animator = getComponent<Animator>();\n"
			<< "\t\tif (!animator || switched)\n\t\t\treturn;\n"
			<< "\t\tsawWave = sawWave || animator->isPlaying(\"Wave\");\n"
			<< "\t\tif (animator->getTime() > 0.3f) {\n"
			<< "\t\t\tanimator->play(\"Bend\", 0.2f, false);\n"
			<< "\t\t\tswitched = animator->isPlaying(\"Bend\");\n"
			<< "\t\t\tDebug::log(\"SELFTEST: Dancer: {} -> Bend\", favorite.getName());\n"
			<< "\t\t}\n\t}\n};\n";
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_reloadsBefore = m_hooks.scripting ? m_hooks.scripting->getReloadCount() : 0;
		m_step = 1102;
		return;
	}
	case 1102: {
		if (!waitForScripts(m_reloadsBefore) && ComponentRegistry::findBehaviourType("Dancer") == nullptr)
			return;
		const Reflection::TypeInfo* type = Reflection::findType("Dancer");
		const Reflection::FieldInfo* field = type ? type->findField("favorite") : nullptr;
		check(field && field->kind == Reflection::FieldKind::AnimationClip, "script'teki AnimationClip alanı kaydedilir (Inspector'da asset alanı)");
		const Reflection::FieldInfo* curveField = type ? type->findField("sway") : nullptr;
		check(curveField && curveField->kind == Reflection::FieldKind::Curve, "script'teki AnimationCurve alanı kaydedilir (Inspector'da eğri düzenleyicisi)");
		m_context.execute(std::make_unique<AddComponentCommand>(m_root, "Dancer", true));

		// GPU skinning: yandan bakan kamera; Bone1 X ekseninde 90 derece dönünce üst kısım öne (+Z) eğilir.
		const Entity root = m_context.editScene->findByID(m_root);
		const Vector3 base = root.getTransform().getWorldPosition();
		m_sceneView.getCamera().lookAt(base + Vector3(5.0f, 1.0f, 0.75f), base + Vector3(0.0f, 1.0f, 0.75f));
		m_bindTip = base + Vector3(0.0f, 1.85f, 0.0f);
		m_bentTip = base + Vector3(0.0f, 0.5f, 1.35f);
		m_context.editScene->findByID(m_bone).getTransform().rotation = Quaternion::angleAxis(90.0f, Vector3(1.0f, 0.0f, 0.0f));
		m_stepFrames = 0;
		m_step = 1103;
		return;
	}
	case 1103: {
		if (++m_stepFrames < 3)
			return;	// kamera ve duruş çizilsin (worldToPixel son çizimin kamerasını kullanır)
		m_context.selection.clear();
		const std::optional<ImVec2> pixel = m_sceneView.worldToPixel(m_bentTip);
		check(pixel.has_value(), "eğilen uç görünümde");
		if (!pixel) {
			m_step = 100;
			return;
		}
		m_sceneView.requestPick(*pixel);
		m_step = 1104;
		return;
	}
	case 1104: {
		if (m_sceneView.isPickPending())
			return;
		check(m_context.selection.getPrimary() == m_body, "skin'li mesh kemikle birlikte çizilir: eğilen uca tıklayınca Body seçilir (GPU)");
		m_context.selection.clear();
		const std::optional<ImVec2> pixel = m_sceneView.worldToPixel(m_bindTip);
		if (pixel)
			m_sceneView.requestPick(*pixel);
		m_step = 1105;
		return;
	}
	case 1105: {
		if (m_sceneView.isPickPending())
			return;
		check(m_context.selection.getPrimary() != m_body, "ucun bağlama duruşundaki yeri boş (mesh orada çizilmiyor)");
		m_context.editScene->findByID(m_bone).getTransform().rotation = Quaternion();
		m_hooks.play();
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 1106;
		return;
	}
	case 1106: {
		const Entity root = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_root) : Entity();
		const Animator* animator = root ? root.getComponent<Animator>() : nullptr;
		const auto* switched = static_cast<const bool*>(runtimeField(m_root, "Dancer", "switched"));
		const bool done = animator && switched && *switched && !animator->isPlaying();
		if (!done && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(15))
			return;
		const auto* sawWave = static_cast<const bool*>(runtimeField(m_root, "Dancer", "sawWave"));
		CATALYST_INFO("SELFTEST: animasyon: {0}, {1:.2f} sn", animator ? animator->getCurrentClip().getName() : std::string("-"), animator ? animator->getTime() : -1.0f);
		check(sawWave && *sawWave, "Play'de ilk klip (Wave) kendiliğinden çalar");
		check(switched && *switched, "script Animator.play ile Bend'e geçer");
		const auto* swayAtHalf = static_cast<const float*>(runtimeField(m_root, "Dancer", "swayAtHalf"));
		check(swayAtHalf && std::abs(*swayAtHalf - 1.0f) < 1.0e-4f, "script'te AnimationCurve::evaluate (yumuşak eğrinin ortası)");
		check(animator && !animator->isPlaying() && animator->getCurrentClip().getName() == "Bend" && animator->getTime() > 0.99f,
			"bir kez oynatılan klip sonunda durur");
		m_hooks.stop();
		const Entity bone = m_context.editScene->findByID(m_bone);
		check(bone && std::abs(bone.getTransform().rotation.w - 1.0f) < 1.0e-5f, "Stop'ta kemikler Play öncesi halinde");
		check(m_hooks.save && m_hooks.save(), "sahne kaydedilir");
		std::ifstream file(m_context.project.getAssetsDirectory() / "Scenes" / "Main.cscene", std::ios::binary);
		const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		check(text.find("SkinnedMeshRenderer:") != std::string::npos && text.find("bones:") != std::string::npos && text.find("Animator:") != std::string::npos,
			"sahne dosyasında SkinnedMeshRenderer (kemikleriyle) ve Animator");
		m_context.selection.select(m_body);	// iskelet sahne görünümünde (ekran görüntüsü için)
		m_step = 100;
		return;
	}
	// --- Kılavuzun örnek sahnesi; Models/Lantern.glb ve Models/Worm.gltf'i test eden betik kopyalar ---
	case 1200: {
		if (m_frames < 30)
			return;
		const std::filesystem::path assets = m_context.project.getAssetsDirectory();
		const std::filesystem::path scripts = m_context.project.getScriptsDirectory() / "Scripts";
		std::error_code ec;
		std::filesystem::create_directories(scripts, ec);
		std::ofstream(scripts / "Spinner.h", std::ios::binary | std::ios::trunc)
			<< "#pragma once\n#include <Catalyst/Script.h>\nusing namespace Catalyst;\n\n"
			<< "// Nesneyi kendi ekseni etrafında döndürür.\n"
			<< "class Spinner : public Behaviour {\npublic:\n"
			<< "\tCATALYST_RANGE(0, 360)\n\tCATALYST_TOOLTIP(\"Derece/saniye\")\n\tfloat speed = 90.0f;\n\n"
			<< "\tvoid onUpdate(Timestep ts) override {\n\t\tgetTransform().rotate(Vector3::up, speed * ts);\n\t}\n};\n";
		std::ofstream(scripts / "Coin.h", std::ios::binary | std::ios::trunc)
			<< "#pragma once\n#include <Catalyst/Script.h>\nusing namespace Catalyst;\n\n"
			<< "// Toplanabilir altın: yavaşça inip çıkar; oyuncu değince ses çalar, puan yazar ve kaybolur.\n"
			<< "class Coin : public Behaviour {\npublic:\n"
			<< "\tint value = 10;\n\tAudioClip pickupSound;\n"
			<< "\tAnimationCurve bob = AnimationCurve::easeInOut(0.0f, 0.0f, 1.0f, 0.25f);\n\n"
			<< "\tvoid onStart() override {\n\t\tbob.wrapMode = CurveWrapMode::PingPong;\n\t\tbaseHeight = getTransform().position.y;\n\t}\n"
			<< "\tvoid onUpdate(Timestep) override {\n\t\tgetTransform().position.y = baseHeight + bob.evaluate(Time::getElapsedTime());\n\t}\n"
			<< "\tvoid onTriggerEnter(Entity other) override {\n"
			<< "\t\tAudio::playClipAtPoint(pickupSound, getTransform().getWorldPosition());\n"
			<< "\t\tDebug::log(\"{} altını topladı: +{}\", other.getName(), value);\n"
			<< "\t\tgetScene().destroy(getEntity());\n\t}\n"
			<< "private:\n\tfloat baseHeight = 0.0f;\n};\n";
		writeCoinWav(assets / "Sounds" / "Coin.wav");
		writeMaterial(assets / "Materials" / "Kirmizi.cmat", Vector4(0.8f, 0.16f, 0.1f, 1.0f), 0.0f, 0.5f);
		writeMaterial(assets / "Materials" / "Altin.cmat", Vector4(1.0f, 0.78f, 0.2f, 1.0f), 1.0f, 0.3f);
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_reloadsBefore = m_hooks.scripting ? m_hooks.scripting->getReloadCount() : 0;
		m_step = 1201;
		return;
	}
	case 1201: {
		AssetManager& assets = *m_context.assets;
		const UUID lantern = assets.findByPath("Models/Lantern.glb");
		const UUID worm = assets.findByPath("Models/Worm.gltf");
		const UUID coinSound = assets.findByPath("Sounds/Coin.wav");
		const UUID red = assets.findByPath("Materials/Kirmizi.cmat");
		const UUID gold = assets.findByPath("Materials/Altin.cmat");
		const bool ready = lantern.isValid() && worm.isValid() && coinSound.isValid() && red.isValid() && gold.isValid()
			&& assets.getModel(lantern) && assets.getModel(worm) && ComponentRegistry::findBehaviourType("Coin")
			&& ComponentRegistry::findBehaviourType("Spinner");
		if (!ready && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(120))
			return;
		check(ready, "örnek sahnenin asset'leri ve script'leri hazır");
		if (!ready) {
			m_step = 100;
			return;
		}
		assets.waitForLoads();
		Scene& scene = *m_context.editScene;

		// Fener: ~2 birim boyunda, tabanı zeminde
		if (const ModelAsset* model = assets.getModel(lantern)) {
			const Entity root = instantiateModel(assets, scene, lantern);
			const glm::vec3 size = model->bounds.max - model->bounds.min;
			const float scale = 2.0f / std::max({ size.x, size.y, size.z, 1.0e-4f });
			const glm::vec3 center = model->bounds.getCenter();
			root.getTransform().scale = Vector3(scale);
			root.getTransform().position = Vector3(-2.4f - center.x * scale, -model->bounds.min.y * scale, -0.6f - center.z * scale);
		}
		const Entity wormRoot = instantiateModel(assets, scene, worm);
		wormRoot.getTransform().position = Vector3(2.4f, 0.0f, -0.4f);

		const Entity box = scene.createPrimitive(PrimitiveType::Cube);
		box.setName("Kutu");
		box.getTransform().position = Vector3(0.3f, 3.0f, -1.4f);
		box.getTransform().rotation = Quaternion::euler(20.0f, 35.0f, 10.0f);
		box.addComponent<RigidBody>().mass = 2.0f;

		const Entity ball = scene.createPrimitive(PrimitiveType::Sphere);
		ball.setName("Top");
		ball.getTransform().position = Vector3(-0.7f, 0.5f, 1.2f);
		ball.getComponent<MeshRenderer>()->materials = { Material(red) };
		ball.addComponent<RigidBody>().bounciness = 0.6f;

		const Entity lamp = scene.createEntity("Lamba");
		lamp.getTransform().position = Vector3(0.6f, 1.9f, 1.6f);
		Light& light = lamp.addComponent<Light>();
		light.type = LightType::Point;
		light.color = Color(1.0f, 0.62f, 0.25f);
		light.intensity = 3.0f;
		light.range = 6.0f;

		const Entity speaker = scene.createEntity("Hoparlör");
		speaker.getTransform().position = Vector3(1.4f, 0.4f, 1.8f);
		AudioSource& source = speaker.addComponent<AudioSource>();
		source.clip = AudioClip(coinSound);
		source.spatial = true;
		source.playOnStart = false;
		source.maxDistance = 6.0f;

		// Altın: dönen, inip çıkan, tetikleyicili; prefab'ı ve ikinci örneği
		const Entity coin = scene.createPrimitive(PrimitiveType::Sphere);
		coin.setName("Altın");
		coin.getTransform().position = Vector3(-0.2f, 0.6f, 2.4f);
		coin.getTransform().scale = Vector3(0.45f, 0.45f, 0.14f);
		coin.getComponent<MeshRenderer>()->materials = { Material(gold) };
		coin.getComponent<SphereCollider>()->isTrigger = true;
		SceneHost::addBehaviour(coin, *ComponentRegistry::findBehaviourType("Spinner"));
		SceneHost::addBehaviour(coin, *ComponentRegistry::findBehaviourType("Coin"));
		if (auto* sound = static_cast<AudioClip*>(editField(coin, "Coin", "pickupSound")))
			*sound = AudioClip(coinSound);
		const UUID prefab = Actions::createPrefab(m_context, coin, m_context.project.getAssetsDirectory() / "Prefabs");
		check(prefab.isValid(), "altın prefab'ı oluşturulur");
		const Vector3 second(0.7f, 0.6f, 2.6f);
		Actions::instantiatePrefab(m_context, prefab, {}, &second);

		// Oyun arayüzü (menüdeki öğelerle): sol üstte puan paneli, altta ortada buton
		const Entity scorePanel = Actions::createEntity(m_context, Actions::CreateKind::UIPanel);
		check(scorePanel && scorePanel.getParent().hasComponent<Canvas>(), "arayüz paneli (canvas'ıyla)");
		if (scorePanel) {
			scorePanel.setName("Puan Paneli");
			scorePanel.getParent().setName("Arayüz");
			RectTransform& rect = *scorePanel.getComponent<RectTransform>();
			rect.setAnchors({ 0.0f, 0.0f });
			rect.position = { 32.0f, 32.0f };
			rect.size = { 420.0f, 120.0f };
			const Entity scoreText = scene.createEntity("Puan", scorePanel);
			RectTransform& textRect = scoreText.addComponent<RectTransform>();
			textRect.setAnchors({ 0.0f, 0.0f }, { 1.0f, 1.0f });
			textRect.size = { -48.0f, 0.0f };
			UIText& text = scoreText.addComponent<UIText>();
			text.text = "Puan: 0";
			text.fontSize = 56.0f;
			text.verticalAlignment = TextVerticalAlignment::Middle;
			text.color = Color(1.0f, 0.85f, 0.3f, 1.0f);
			text.outlineWidth = 3.0f;
			text.outlineColor = Color(0.05f, 0.05f, 0.1f, 1.0f);
		}
		if (const Entity startButton = Actions::createEntity(m_context, Actions::CreateKind::UIButton)) {
			startButton.setName("Başla Butonu");
			RectTransform& rect = *startButton.getComponent<RectTransform>();
			rect.setAnchors({ 0.5f, 1.0f });
			rect.position = { 0.0f, -48.0f };
			if (const Entity label = startButton.findChild("Yazı"))
				label.getComponent<UIText>()->text = "Başla";
		}

		// Kamera: sahneyi önden, biraz yukarıdan görsün
		if (const Entity camera = scene.findByName("Ana Kamera")) {
			camera.getTransform().position = Vector3(0.0f, 2.8f, 7.6f);
			camera.getTransform().lookAt(Vector3(0.0f, 0.8f, 0.0f));
		}
		check(m_hooks.save && m_hooks.save(), "örnek sahne kaydedilir");
		m_step = 100;
		return;
	}
	// --- Oyun arayüzü (roadmap 9.6), şablondan yeni projede ---
	case 1300: {
		if (m_frames < 30)
			return;
		Scene& scene = *m_context.editScene;
		const size_t count = scene.getEntityCount();
		const Entity button = Actions::createEntity(m_context, Actions::CreateKind::UIButton);
		const Entity canvas = button ? button.getParent() : Entity();
		check(button && button.hasComponent<RectTransform>() && button.hasComponent<UIImage>() && button.hasComponent<UIButton>(),
			"menüden buton (RectTransform, UIImage, UIButton)");
		check(canvas && canvas.hasComponent<Canvas>() && canvas.hasComponent<RectTransform>(), "canvas yoksa butonla birlikte oluşturulur");
		const Entity label = button ? button.findChild("Yazı") : Entity();
		check(label && label.hasComponent<UIText>() && label.getComponent<UIText>()->text == "Buton", "butonun yazısı (çocuk nesne)");
		check(button && m_context.selection.getPrimary() == button.getID(), "oluşturulan buton seçilir");
		if (!button || !canvas) {
			m_step = 100;
			return;
		}
		m_created = button.getID();
		m_root = canvas.getID();
		m_context.history.undo(m_context);
		check(!scene.findByID(m_root) && !scene.findByID(m_created) && scene.getEntityCount() == count, "undo canvas'ı ve butonu birlikte geri alır");
		m_context.history.redo(m_context);
		check(scene.findByID(m_root) && scene.findByID(m_created), "redo ikisini aynı kimliklerle geri getirir");

		const Entity text = Actions::createEntity(m_context, Actions::CreateKind::UIText);
		check(text && text.hasComponent<UIText>() && text.getParent().getID() == m_root, "yeni yazı var olan canvas'ın altına");
		const Entity holder = Actions::createEntity(m_context, Actions::CreateKind::Empty);
		m_context.execute(std::make_unique<AddComponentCommand>(holder.getID(), "UIImage", false));
		check(holder.hasComponent<UIImage>() && holder.hasComponent<RectTransform>(), "UIImage eklenince RectTransform da eklenir");
		m_context.history.undo(m_context);
		check(!holder.hasComponent<UIImage>() && !holder.hasComponent<RectTransform>(), "undo ikisini birlikte kaldırır");

		// Projeye yazı tipi dosyası ve butonu dinleyen script.
		std::error_code ec;
		const std::filesystem::path fonts = m_context.project.getAssetsDirectory() / "Fonts";
		std::filesystem::create_directories(fonts, ec);
		std::filesystem::copy_file(FileSystem::resolve("engine://fonts/Inter.ttf"), fonts / "Baslik.ttf", std::filesystem::copy_options::overwrite_existing, ec);
		check(!ec, "yazı tipi dosyası projeye kopyalanır");
		const std::filesystem::path scripts = m_context.project.getScriptsDirectory() / "Scripts";
		std::filesystem::create_directories(scripts, ec);
		std::ofstream(scripts / "MenuProbe.h", std::ios::binary | std::ios::trunc)
			<< "#pragma once\n#include <Catalyst/Script.h>\n#include <string>\nusing namespace Catalyst;\n\n"
			<< "// Butona her tıklanınca sayar ve yazısını değiştirir (test okur).\n"
			<< "class MenuProbe : public Behaviour {\npublic:\n"
			<< "\tFont titleFont;\n\tint clicks = 0;\n\tbool laidOut = false;\n\tbool hovered = false;\n\tint screenWidth = 0;\n\n"
			<< "\tvoid onUpdate(Timestep ts) override {\n"
			<< "\t\tUIButton* button = getComponent<UIButton>();\n"
			<< "\t\tconst RectTransform* rect = getComponent<RectTransform>();\n"
			<< "\t\tlaidOut = rect && rect->isLaidOut();\n"
			<< "\t\thovered = button && button->isHovered();\n"
			<< "\t\tscreenWidth = Screen::getWidth();\n"
			<< "\t\tif (!button || !button->wasClicked())\n\t\t\treturn;\n"
			<< "\t\t++clicks;\n"
			<< "\t\tif (Entity child = getEntity().findChild(\"Yazı\"))\n"
			<< "\t\t\tif (UIText* label = child.getComponent<UIText>())\n"
			<< "\t\t\t\tlabel->text = \"Tıklandı: \" + std::to_string(clicks);\n"
			<< "\t}\n};\n";
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_reloadsBefore = m_hooks.scripting ? m_hooks.scripting->getReloadCount() : 0;
		m_step = 1301;
		return;
	}
	case 1301: {
		if (!waitForScripts(m_reloadsBefore) && ComponentRegistry::findBehaviourType("MenuProbe") == nullptr)
			return;
		const Reflection::TypeInfo* type = Reflection::findType("MenuProbe");
		const Reflection::FieldInfo* field = type ? type->findField("titleFont") : nullptr;
		check(field && field->kind == Reflection::FieldKind::Font, "script'teki Font alanı kaydedilir (Inspector'da asset alanı)");
		m_context.execute(std::make_unique<AddComponentCommand>(m_created, "MenuProbe", true));
		m_stepFrames = 0;
		m_step = 1302;
		return;
	}
	case 1302: {
		const UUID font = m_context.assets->findByPath("Fonts/Baslik.ttf");
		if (!font.isValid() && ++m_stepFrames < 300)
			return;
		const AssetMetadata* metadata = font.isValid() ? m_context.assets->getMetadata(font) : nullptr;
		check(metadata && metadata->type == AssetType::Font, ".ttf dosyası Font asset'i olur");
		const Entity button = m_context.editScene->findByID(m_created);
		if (metadata) {
			m_context.assets->getFont(font);	// yüklemeyi başlatır (atlas ilk seferde oluşturulur, sonra Library'den)
			m_context.assets->waitForLoads();
			const FontAsset* asset = m_context.assets->getFont(font);
			check(asset && asset->data && asset->data->glyphs.size() > 300 && asset->texture.isValid(), "yazı tipi yüklenir (atlas ve harfler)");
			const Entity label = button.findChild("Yazı");
			if (UIText* text = label ? label.getComponent<UIText>() : nullptr)
				text->font = Font(font);
			if (auto* titleFont = static_cast<Font*>(editField(button, "MenuProbe", "titleFont")))
				*titleFont = Font(font);
		}
		m_font = font;
		m_context.selection.select(m_created);
		m_stepFrames = 0;
		m_step = 1303;
		return;
	}
	case 1303: {
		if (++m_stepFrames < 4)
			return;
		check(m_sceneView.isUIMode(), "arayüz öğesi seçilince sahne görünümü 2D arayüz görünümüne geçer");
		check(m_context.renderer && m_context.renderer->getUIRenderer().getLastQuads() > 0, "arayüz çizilir");
		const Entity camera = SceneHost::findMainCamera(*m_context.editScene);
		if (camera)
			m_context.selection.select(camera.getID());
		m_stepFrames = 0;
		m_step = 1304;
		return;
	}
	case 1304: {
		if (++m_stepFrames < 4)
			return;
		check(!m_sceneView.isUIMode(), "3D nesne seçilince 3D görünüme döner");
		m_hooks.play();
		m_stepFrames = 0;
		m_step = 1305;
		return;
	}
	case 1305: {
		if (!GameInput::isEnabled() && ++m_stepFrames < 120)
			return;
		if (++m_stepFrames < 130)
			return;	// birkaç frame: yerleşim ve script'ler çalışsın
		check(GameInput::isEnabled(), "Play'de Oyun görünümü odağa gelir");
		const Entity button = m_context.runtimeScene ? m_context.runtimeScene->findByID(m_created) : Entity();
		const RectTransform* rect = button ? button.getComponent<RectTransform>() : nullptr;
		const auto* laidOut = static_cast<const bool*>(runtimeField(m_created, "MenuProbe", "laidOut"));
		const auto* screenWidth = static_cast<const int32_t*>(runtimeField(m_created, "MenuProbe", "screenWidth"));
		check(rect && rect->isLaidOut() && laidOut && *laidOut, "butonun ekrandaki yeri hesaplanır (script RectTransform'dan okur)");
		check(Screen::getWidth() > 0 && Screen::getWidth() == static_cast<int>(GameInput::getScreenSize().x) && screenWidth
			&& *screenWidth == Screen::getWidth(), "Screen: Oyun görünümünün boyutu");
		if (!rect) {
			m_hooks.stop();
			m_step = 100;
			return;
		}
		m_buttonPoint = rect->getScreenCenter();
		const glm::vec2 point = GameInput::getViewportOrigin() + glm::vec2(m_buttonPoint.x, m_buttonPoint.y);
		m_beforeRuntime = [point] { InputState::getGlobal().moveMouse(point); };
		m_stepFrames = 0;
		m_step = 1306;
		return;
	}
	case 1306: {
		if (++m_stepFrames < 3)
			return;
		const Entity button = m_context.runtimeScene->findByID(m_created);
		const auto* hovered = static_cast<const bool*>(runtimeField(m_created, "MenuProbe", "hovered"));
		check(button.getComponent<UIButton>()->isHovered() && hovered && *hovered, "fare butonun üstünde: hover");
		const glm::vec2 point = GameInput::getViewportOrigin() + glm::vec2(m_buttonPoint.x, m_buttonPoint.y);
		m_beforeRuntime = [point] {
			InputState::getGlobal().moveMouse(point);
			InputState::getGlobal().pressMouseButton(Mouse::ButtonLeft);
		};
		m_step = 1307;
		return;
	}
	case 1307: {
		check(m_context.runtimeScene->findByID(m_created).getComponent<UIButton>()->isPressed(), "fareyle basılınca buton basılı");
		m_beforeRuntime = [] { InputState::getGlobal().releaseMouseButton(Mouse::ButtonLeft); };
		m_step = 1308;
		return;
	}
	case 1308: {
		const auto* clicks = static_cast<const int32_t*>(runtimeField(m_created, "MenuProbe", "clicks"));
		check(clicks && *clicks == 1, "fareyle tıklanınca wasClicked (bir kez)");
		// Fare boşluğa; klavyeyle gezilip Enter'la tıklanır.
		const glm::vec2 corner = GameInput::getViewportOrigin() + glm::vec2(2.0f, 2.0f);
		m_beforeRuntime = [corner] {
			InputState::getGlobal().moveMouse(corner);
			InputState::getGlobal().pressKey(Key::Down);
		};
		m_step = 1309;
		return;
	}
	case 1309: {
		const UIButton* button = m_context.runtimeScene->findByID(m_created).getComponent<UIButton>();
		check(button->isHovered() && !button->isPressed(), "ok tuşuyla buton seçilir");
		m_beforeRuntime = [] {
			InputState::getGlobal().releaseKey(Key::Down);
			InputState::getGlobal().pressKey(Key::Enter);
		};
		m_step = 1310;
		return;
	}
	case 1310: {
		check(m_context.runtimeScene->findByID(m_created).getComponent<UIButton>()->isPressed(), "Enter'a basılınca seçili buton basılı");
		m_beforeRuntime = [] { InputState::getGlobal().releaseKey(Key::Enter); };
		m_step = 1311;
		return;
	}
	case 1311: {
		const auto* clicks = static_cast<const int32_t*>(runtimeField(m_created, "MenuProbe", "clicks"));
		check(clicks && *clicks == 2, "Enter bırakılınca tıklanır");
		m_beforeRuntime = [] {
			InputState& input = InputState::getGlobal();
			input.setGamepadSimulated(0, true);
			InputState::GamepadButtons buttons{};
			buttons[GamepadButton::A] = true;
			input.setGamepad(0, true, buttons, {});
		};
		m_step = 1312;
		return;
	}
	case 1312: {
		m_beforeRuntime = [] { InputState::getGlobal().setGamepad(0, true, {}, {}); };
		m_step = 1313;
		return;
	}
	case 1313: {
		const auto* clicks = static_cast<const int32_t*>(runtimeField(m_created, "MenuProbe", "clicks"));
		check(clicks && *clicks == 3, "gamepad'in A tuşuyla tıklanır");
		const Entity button = m_context.runtimeScene->findByID(m_created);
		const Entity label = button.findChild("Yazı");
		const UIText* text = label ? label.getComponent<UIText>() : nullptr;
		check(text && text->text == "Tıklandı: 3", "script butonun yazısını değiştirir");
		check(m_context.renderer && m_context.renderer->getUIRenderer().getLastQuads() > 0 && m_context.renderer->getUIRenderer().getLastDrawCalls() > 0,
			"Oyun görünümünde arayüz çizilir");
		button.getComponent<UIButton>()->interactable = false;
		m_beforeRuntime = [] { InputState::getGlobal().pressKey(Key::Enter); };
		m_step = 1314;
		return;
	}
	case 1314: {
		m_beforeRuntime = [] { InputState::getGlobal().releaseKey(Key::Enter); };
		m_step = 1315;
		return;
	}
	case 1315: {
		const auto* clicks = static_cast<const int32_t*>(runtimeField(m_created, "MenuProbe", "clicks"));
		check(clicks && *clicks == 3, "etkileşime kapalı buton tıklanmaz");
		InputState::getGlobal().setGamepad(0, false);
		InputState::getGlobal().setGamepadSimulated(0, false);
		m_hooks.stop();
		const Entity button = m_context.editScene->findByID(m_created);
		const Entity label = button ? button.findChild("Yazı") : Entity();
		const UIText* text = label ? label.getComponent<UIText>() : nullptr;
		check(!m_context.runtimeScene && text && text->text == "Buton" && button.getComponent<UIButton>()->interactable,
			"Stop'ta düzenlenen sahne Play öncesi halinde");
		check(m_hooks.save && m_hooks.save(), "sahne kaydedilir");
		std::ifstream file(m_context.project.getAssetsDirectory() / "Scenes" / "Main.cscene", std::ios::binary);
		const std::string scene((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		check(scene.find("Canvas:") != std::string::npos && scene.find("RectTransform:") != std::string::npos && scene.find("UIButton:") != std::string::npos
			&& scene.find("UIText:") != std::string::npos && scene.find("MenuProbe") != std::string::npos,
			"sahne dosyasında arayüz bileşenleri ve script");
		check(m_font.isValid() && scene.find(std::format("{:016X}", m_font.getValue())) != std::string::npos, "sahne dosyasında yazı tipinin kimliği");
		m_context.selection.select(m_created);
		m_step = 100;
		return;
	}
	// --- Örnek oyun (samples/KristalVadisi): kurulum ---
	case 1400: {
		if (m_frames < 30)
			return;
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 1401;
		return;
	}
	case 1401: {
		const std::vector<std::string> missing = SampleGame::findMissing(m_context);
		if (!missing.empty() && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(240))
			return;
		std::string list;
		for (const std::string& name : missing)
			list += (list.empty() ? ": " : ", ") + name;
		check(missing.empty(), "örnek oyunun asset'leri ve script'leri hazır" + list);
		if (!missing.empty()) {
			m_step = 100;
			return;
		}
		const std::vector<std::string> errors = SampleGame::writeSettings(m_context);
		for (const std::string& error : errors)
			CATALYST_ERROR("Örnek oyun: {0}", error);
		check(errors.empty(), "proje ayarları (girdi, katmanlar, fizik, ses), materyaller, yazı tipinin kalınlığı");
		m_scriptsStarted = std::chrono::steady_clock::now();
		m_step = 1402;
		return;
	}
	case 1402: {
		const bool ready = SampleGame::settingsReady(m_context);
		if (!ready && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(120))
			return;
		check(ready, "materyaller ve kalın yazı tipi yüklendi");
		const std::vector<std::string> errors = SampleGame::buildScene(m_context);
		for (const std::string& error : errors)
			CATALYST_ERROR("Örnek oyun: {0}", error);
		check(errors.empty(), "sahne, prefab'lar ve arayüz kurulur");
		check(m_hooks.save && m_hooks.save(), "örnek oyunun sahnesi kaydedilir");
		m_stepFrames = 0;
		m_step = 1500;
		return;
	}
	// --- Örnek oyun: oynanış ---
	case 1500: {
		if (m_frames < 30)
			return;
		if (m_stepFrames++ == 0)
			m_scriptsStarted = std::chrono::steady_clock::now();
		const bool ready = SampleGame::findMissing(m_context).empty() && SampleGame::settingsReady(m_context);
		if (!ready && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(240))
			return;
		check(ready, "örnek oyunun script'leri, asset'leri ve kalın yazı tipi hazır");
		if (!ready) {
			m_step = 100;
			return;
		}
		m_context.assets->waitForLoads();
		m_hooks.play();
		m_stepFrames = 0;
		m_step = 1501;
		return;
	}
	case 1501: {
		if (++m_stepFrames < 100)
			return;	// perde açılsın, menü yerleşsin
		Scene* scene = m_context.runtimeScene.get();
		const Entity menu = scene ? scene->findByName("Ana Menü") : Entity();
		const Entity hud = scene ? scene->findByName("Göstergeler") : Entity();
		const Entity button = scene ? scene->findByName("Oyna Butonu") : Entity();
		check(menu && menu.isActive() && hud && !hud.isActive(), "oyun ana menüyle açılır");
		const Entity music = scene ? scene->findByName("Müzik") : Entity();
		check(music && music.getComponent<AudioSource>()->isPlaying(), "müzik çalar");
		const RectTransform* rect = button ? button.getComponent<RectTransform>() : nullptr;
		check(rect && rect->isLaidOut(), "Oyna butonu ekranda");
		if (!rect) {
			m_hooks.stop();
			m_step = 100;
			return;
		}
		const Vector2 center = rect->getScreenCenter();
		const glm::vec2 point = GameInput::getViewportOrigin() + glm::vec2(center.x, center.y);
		m_beforeRuntime = [point] {
			InputState::getGlobal().moveMouse(point);
			InputState::getGlobal().pressMouseButton(Mouse::ButtonLeft);
		};
		m_step = 1502;
		return;
	}
	case 1502:
		m_beforeRuntime = [] { InputState::getGlobal().releaseMouseButton(Mouse::ButtonLeft); };
		m_stepFrames = 0;
		m_step = 1503;
		return;
	case 1503: {
		if (++m_stepFrames < 70)
			return;	// perde kararıp açılır
		Scene& scene = *m_context.runtimeScene;
		const Entity menu = scene.findByName("Ana Menü");
		const Entity hud = scene.findByName("Göstergeler");
		const Entity player = scene.findByName("Oyuncu");
		check(menu && !menu.isActive() && hud && hud.isActive(), "Oyna'ya tıklanınca oyun başlar: menü kapanır, göstergeler açılır");
		check(player.isValid(), "sahnede oyuncu");
		m_body = player ? player.getID() : UUID::invalid();
		m_startPosition = player ? player.getTransform().position : Vector3::zero;
		m_beforeRuntime = [] { InputState::getGlobal().pressKey(Key::W); };
		m_stepFrames = 0;
		m_step = 1504;
		return;
	}
	case 1504: {
		// Süreyle (frame sayısıyla değil): Release'te frame'ler çok kısa.
		if (m_stepFrames++ == 0)
			m_scriptsStarted = std::chrono::steady_clock::now();
		if (std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::milliseconds(1200))
			return;
		Scene& scene = *m_context.runtimeScene;
		const Entity player = scene.findByID(m_body);
		const Vector3 position = player ? player.getTransform().position : m_startPosition;
		check(m_startPosition.z - position.z > 2.0f, std::format("W ile ileri yürür ({:.2f} m)", m_startPosition.z - position.z));
		const Entity fox = scene.findByName("Tilki");
		const Animator* animator = fox ? fox.getComponent<Animator>() : nullptr;
		check(animator && (animator->isPlaying("Walk") || animator->isPlaying("Run")), "yürürken yürüme animasyonu");
		m_beforeRuntime = [] { InputState::getGlobal().releaseKey(Key::W); };
		// İlk kristalin yerine ışınla: trigger'a girer.
		const Entity crystal = scene.findByName("Kristal");
		check(crystal && crystal.isActive(), "sahnede kristal");
		if (crystal && player) {
			m_created = crystal.getID();
			player.getTransform().position = crystal.getTransform().getWorldPosition() - Vector3(0.0f, 0.9f, 0.0f);
		}
		m_stepFrames = 0;
		m_step = 1505;
		return;
	}
	case 1505: {
		// Efektler kısa ömürlü (Debug'da birkaç frame de uzun sürebilir): kristal toplandığı ilk frame'de bakılır.
		Scene& scene = *m_context.runtimeScene;
		const Entity crystal = scene.findByID(m_created);
		if (crystal && crystal.isActive() && ++m_stepFrames < 60)
			return;
		check(crystal && !crystal.isActive(), "oyuncu değince kristal toplanır (trigger)");
		const Entity count = scene.findByName("Sayı");
		const UIText* text = count ? count.getComponent<UIText>() : nullptr;
		check(text && text->text == "1 / 10", "göstergede toplanan kristal: " + (text ? text->text : std::string("yok")));
		check(scene.findByName("Kristal Parçaları") && scene.findByName("Artı Bir"), "toplama efekti ve \"+1\" prefab'lardan oluşur");
		m_beforeRuntime = [] { InputState::getGlobal().pressKey(Key::Escape); };
		m_step = 1506;
		return;
	}
	case 1506:
		m_beforeRuntime = [] { InputState::getGlobal().releaseKey(Key::Escape); };
		m_stepFrames = 0;
		m_step = 1507;
		return;
	case 1507: {
		if (++m_stepFrames < 10)
			return;
		Scene& scene = *m_context.runtimeScene;
		const Entity pause = scene.findByName("Duraklatma");
		check(pause && pause.isActive() && Time::getTimeScale() == 0.0f, "Esc ile oyun duraklar (pencere açılır, zaman ölçeği 0)");
		const Entity player = scene.findByID(m_body);
		m_startPosition = player ? player.getTransform().position : Vector3::zero;
		m_stepFrames = 0;
		m_step = 1508;
		return;
	}
	case 1508: {
		if (++m_stepFrames < 30)
			return;
		Scene& scene = *m_context.runtimeScene;
		const Entity player = scene.findByID(m_body);
		check(player && Vector3::distance(player.getTransform().position, m_startPosition) < 1.0e-4f, "duraklatılınca oyun durur (fizik, script'ler)");
		const Entity resume = scene.findByName("Devam Butonu");
		const RectTransform* rect = resume ? resume.getComponent<RectTransform>() : nullptr;
		check(rect && rect->isLaidOut(), "Devam butonu ekranda");
		if (!rect) {
			m_hooks.stop();
			m_step = 100;
			return;
		}
		const Vector2 center = rect->getScreenCenter();
		const glm::vec2 point = GameInput::getViewportOrigin() + glm::vec2(center.x, center.y);
		m_beforeRuntime = [point] {
			InputState::getGlobal().moveMouse(point);
			InputState::getGlobal().pressMouseButton(Mouse::ButtonLeft);
		};
		m_step = 1509;
		return;
	}
	case 1509:
		m_beforeRuntime = [] { InputState::getGlobal().releaseMouseButton(Mouse::ButtonLeft); };
		m_stepFrames = 0;
		m_step = 1510;
		return;
	case 1510: {
		if (++m_stepFrames < 10)
			return;
		Scene& scene = *m_context.runtimeScene;
		const Entity pause = scene.findByName("Duraklatma");
		check(pause && !pause.isActive() && Time::getTimeScale() == 1.0f, "Devam'a tıklanınca oyun sürer");
		m_hooks.stop();
		const Entity crystal = m_context.editScene->findByID(m_created);
		const Entity hud = m_context.editScene->findByName("Göstergeler");
		check(!m_context.runtimeScene && crystal && crystal.isActive() && hud && !hud.isActive(), "Stop'ta düzenlenen sahne Play öncesi halinde");
		m_step = 100;
		return;
	}
	// --- Örnek oyun: ekran görüntüleri turu ---
	case 1600: {
		if (m_frames < 30)
			return;
		if (m_stepFrames++ == 0)
			m_scriptsStarted = std::chrono::steady_clock::now();
		const bool ready = SampleGame::findMissing(m_context).empty() && SampleGame::settingsReady(m_context);
		if (!ready && std::chrono::steady_clock::now() - m_scriptsStarted < std::chrono::seconds(240))
			return;
		check(ready, "örnek oyunun script'leri, asset'leri ve kalın yazı tipi hazır");
		if (!ready) {
			m_step = 100;
			return;
		}
		m_context.assets->waitForLoads();
		m_hooks.play();
		buildSampleTour();
		m_tourIndex = 0;
		m_tourStepStarted = std::chrono::steady_clock::now();
		m_step = 1601;
		return;
	}
	case 1601: {
		if (!m_context.runtimeScene) {
			check(false, "tur sürerken oyun çalışır");
			m_step = 100;
			return;
		}
		if (m_tourIndex < m_tour.size()) {
			if (m_tour[m_tourIndex]()) {
				++m_tourIndex;
				m_tourStepStarted = std::chrono::steady_clock::now();
			}
			return;
		}
		m_hooks.stop();
		m_tour.clear();
		m_step = 100;
		return;
	}
	default:
		CATALYST_INFO("SELFTEST bitti: {0} geçti, {1} başarısız", m_passes, m_failures);
		m_finished = true;
		return;
	}
}
