#include "SampleGame.h"
#include "EditorActions.h"
#include "Asset/AssetManager.h"
#include "Asset/EditorAssetManager.h"
#include "Asset/MaterialFile.h"
#include "Audio/AudioSettings.h"
#include "Core/Input/InputActions.h"
#include "GameUI/FontAtlas.h"
#include "Physics/PhysicsSettings.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/SceneHost.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <functional>
#include <map>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	namespace fs = std::filesystem;

	// --- Arazi (tools/SampleAssets/models.py ile aynı formül: nesneler zemine oturur) ---

	float groundHeight(float x, float z) {
		const float noise = 0.22f * std::sin(0.55f * x + 1.3f) * std::cos(0.47f * z - 0.4f) + 0.12f * std::sin(0.9f * x + 1.4f * z + 2.0f)
			+ 0.08f * std::cos(1.7f * x - 1.1f * z);
		const float d = std::hypot(x - 7.5f, z + 6.5f);
		const float t = std::clamp((5.8f - d) / (5.8f - 4.2f), 0.0f, 1.0f);
		return noise + 5.0f * t * t * (3.0f - 2.0f * t);
	}

	Vector3 ground(float x, float z, float up = 0.0f) { return { x, groundHeight(x, z) + up, z }; }

	constexpr Vector3 WestIslet{ -30.0f, 1.4f, 2.5f };
	constexpr Vector3 EastIslet{ 30.0f, 0.0f, 0.0f };
	constexpr Vector3 SpawnPoint{ 0.0f, 0.0f, 10.0f };

	// Arayüz renkleri
	constexpr Color PanelColor{ 0.06f, 0.08f, 0.17f, 0.82f };
	constexpr Color CardColor{ 0.07f, 0.09f, 0.19f, 0.95f };
	constexpr Color Cream{ 1.0f, 0.96f, 0.86f, 1.0f };
	constexpr Color Navy{ 0.06f, 0.08f, 0.2f, 1.0f };
	constexpr Color SoftBlue{ 0.84f, 0.9f, 1.0f, 1.0f };
	constexpr Color Gold{ 1.0f, 0.84f, 0.3f, 1.0f };

	enum class ButtonStyle { Primary, Secondary, Neutral };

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

	void forEachDescendant(Entity entity, const std::function<void(Entity)>& visit) {
		for (const Entity child : entity.getChildren()) {
			visit(child);
			forEachDescendant(child, visit);
		}
	}

	Entity findDescendant(Entity root, std::string_view name) {
		Entity found;
		forEachDescendant(root, [&](Entity entity) {
			if (!found && entity.getName() == name)
				found = entity;
		});
		return found;
	}

	struct Setup {
		EditorContext& context;
		Scene& scene;
		AssetManager& assets;
		std::vector<std::string> errors;
		std::map<std::string, UUID, std::less<>> materialMap;	// modelin materyal adı -> projenin materyali
		UUID uiAudio = UUID::invalid();
		Font titleFont;

		UUID id(std::string_view path) {
			const UUID result = assets.findByPath(path);
			if (!result.isValid())
				errors.push_back(std::format("asset bulunamadı: {}", path));
			return result;
		}
		Texture texture(std::string_view path) { return Texture(id(path)); }
		AudioClip sound(std::string_view path) { return AudioClip(id(path)); }

		Behaviour* script(Entity entity, std::string_view type) {
			const Catalyst::Detail::BehaviourType* behaviourType = ComponentRegistry::findBehaviourType(type);
			if (!behaviourType) {
				errors.push_back(std::format("script tipi yok: {}", type));
				return nullptr;
			}
			return &SceneHost::addBehaviour(entity, *behaviourType);
		}

		template<typename T>
		void set(Entity entity, std::string_view type, std::string_view field, const T& value) {
			if (void* address = editField(entity, type, field))
				*static_cast<T*>(address) = value;
			else
				errors.push_back(std::format("alan yok: {}.{}", type, field));
		}

		Entity model(std::string_view path, const Vector3& position, float yaw = 0.0f, float scale = 1.0f, Entity parent = {}, std::string_view name = {}) {
			const UUID modelID = id(path);
			const ModelAsset* asset = modelID.isValid() ? assets.getModel(modelID) : nullptr;
			if (modelID.isValid() && !asset) {
				assets.waitForLoads();
				asset = assets.getModel(modelID);
			}
			if (!asset) {
				errors.push_back(std::format("model yüklenmedi: {}", path));
				return scene.createEntity(name.empty() ? path : name, parent);	// sonraki adımlar boş bir nesneyle sürsün
			}
			const Entity root = instantiateModel(assets, scene, modelID, parent);
			if (!name.empty())
				root.setName(name);
			Transform& transform = root.getTransform();
			transform.position = position;
			transform.rotation = Quaternion::euler(0.0f, yaw, 0.0f);
			transform.scale = Vector3(scale);
			remapMaterials(root);
			return root;
		}

		void remapMaterials(Entity root) {
			const auto remap = [&](Entity entity) {
				if (MeshRenderer* renderer = entity.getComponent<MeshRenderer>()) {
					for (Material& material : renderer->materials) {
						const auto found = materialMap.find(material.getName());
						if (found != materialMap.end())
							material = Material(found->second);
					}
				}
			};
			remap(root);
			forEachDescendant(root, remap);
		}

		// Gölge atmayan model (gökyüzü küresi, oyuncunun altındaki yardımcı gölge).
		void noShadows(Entity root) {
			const auto disable = [](Entity entity) {
				if (MeshRenderer* renderer = entity.getComponent<MeshRenderer>())
					renderer->castShadows = false;
			};
			disable(root);
			forEachDescendant(root, disable);
		}

		// Modelin mesh'li nesnelerine şeklinin aynısı olan collider (hareket etmeyen arazi, taşlar).
		void meshColliders(Entity root) {
			forEachDescendant(root, [](Entity entity) {
				if (entity.hasComponent<MeshRenderer>() && !entity.hasComponent<MeshCollider>())
					entity.addComponent<MeshCollider>();
			});
		}

		Mesh firstMesh(Entity root) {
			Mesh mesh;
			forEachDescendant(root, [&](Entity entity) {
				if (const MeshRenderer* renderer = entity.getComponent<MeshRenderer>(); renderer && !mesh)
					mesh = renderer->mesh;
			});
			return mesh;
		}

		Entity trigger(std::string_view name, const Vector3& position, const Vector3& size, Entity parent = {}) {
			const Entity entity = scene.createEntity(name, parent);
			entity.getTransform().position = position;
			BoxCollider& box = entity.addComponent<BoxCollider>();
			box.size = size;
			box.isTrigger = true;
			return entity;
		}

		Entity pointLight(std::string_view name, Entity parent, const Vector3& position, const Color& color, float intensity, float range) {
			const Entity entity = scene.createEntity(name, parent);
			entity.getTransform().position = position;
			Light& light = entity.addComponent<Light>();
			light.type = LightType::Point;
			light.color = color;
			light.intensity = intensity;
			light.range = range;
			return entity;
		}

		// --- Arayüz ---

		Entity rect(Entity parent, std::string_view name, Vector2 anchorMin, Vector2 anchorMax, Vector2 pivot, Vector2 position, Vector2 size) {
			const Entity entity = scene.createEntity(name, parent);
			RectTransform& rectTransform = entity.addComponent<RectTransform>();
			rectTransform.anchorMin = anchorMin;
			rectTransform.anchorMax = anchorMax;
			rectTransform.pivot = pivot;
			rectTransform.position = position;
			rectTransform.size = size;
			return entity;
		}
		Entity at(Entity parent, std::string_view name, Vector2 anchor, Vector2 pivot, Vector2 position, Vector2 size) {
			return rect(parent, name, anchor, anchor, pivot, position, size);
		}
		Entity fill(Entity parent, std::string_view name, Vector2 grow = {}) {
			return rect(parent, name, { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 0.5f }, {}, grow);
		}

		UIImage& image(Entity entity, const Color& color, std::string_view texturePath = {}, float radius = 0.0f) {
			UIImage& component = entity.addComponent<UIImage>();
			component.color = color;
			if (!texturePath.empty())
				component.texture = texture(texturePath);
			component.cornerRadius = radius;
			return component;
		}

		UIText& text(Entity entity, std::string_view value, float size, const Color& color, bool bold,
			TextAlignment alignment = TextAlignment::Center, TextVerticalAlignment vertical = TextVerticalAlignment::Middle) {
			UIText& component = entity.addComponent<UIText>();
			component.text = value;
			component.fontSize = size;
			component.color = color;
			if (bold)
				component.font = titleFont;
			component.alignment = alignment;
			component.verticalAlignment = vertical;
			return component;
		}

		// Yumuşak gölge: öğenin arkasına (önce oluşturulur). Gölge resminde bulanıklık için kenar boşluğu var.
		Entity shadow(Entity parent, Vector2 anchor, Vector2 pivot, Vector2 position, Vector2 size, bool card, float alpha = 0.45f) {
			const Vector2 texture = card ? Vector2(384.0f, 384.0f) : Vector2(320.0f, 128.0f);
			const float blur = card ? 40.0f : 24.0f;
			const Vector2 inner(texture.x - 2.0f * blur, texture.y - 2.0f * blur);
			const Vector2 grown(size.x * texture.x / inner.x, size.y * texture.y / inner.y);
			const Entity entity = at(parent, "Gölge", anchor, pivot,
				position + Vector2((grown.x - size.x) * (pivot.x - 0.5f), (grown.y - size.y) * (pivot.y - 0.5f) + 10.0f), grown);
			UIImage& component = image(entity, Color(0.0f, 0.0f, 0.02f, alpha), card ? "UI/GolgeKart.png" : "UI/GolgeSerit.png");
			component.raycastTarget = false;
			return entity;
		}

		Entity panel(Entity parent, std::string_view name, Vector2 anchor, Vector2 pivot, Vector2 position, Vector2 size, const Color& color, float radius, bool card) {
			shadow(parent, anchor, pivot, position, size, card);
			const Entity entity = at(parent, name, anchor, pivot, position, size);
			image(entity, color, {}, radius);
			return entity;
		}

		Entity button(Entity parent, std::string_view name, std::string_view label, Vector2 anchor, Vector2 pivot, Vector2 position, Vector2 size,
			ButtonStyle style, float fontSize = 40.0f) {
			Color face, hover, lip;
			switch (style) {
			case ButtonStyle::Primary:
				face = Color(1.0f, 0.6f, 0.16f);
				hover = Color(1.0f, 0.72f, 0.32f);
				lip = Color(0.7f, 0.3f, 0.05f);
				break;
			case ButtonStyle::Secondary:
				face = Color(0.2f, 0.62f, 0.88f);
				hover = Color(0.34f, 0.74f, 0.96f);
				lip = Color(0.09f, 0.33f, 0.55f);
				break;
			case ButtonStyle::Neutral:
				face = Color(0.34f, 0.38f, 0.52f);
				hover = Color(0.44f, 0.49f, 0.64f);
				lip = Color(0.17f, 0.19f, 0.3f);
				break;
			}
			const float radius = std::min(size.y * 0.5f, 26.0f);
			shadow(parent, anchor, pivot, position + Vector2(0.0f, 4.0f), size, false, 0.35f);
			const Entity root = at(parent, name, anchor, pivot, position, size);
			image(root, lip, {}, radius);
			UIButton& component = root.addComponent<UIButton>();
			component.hoverColor = Color::white;
			component.pressedColor = Color(0.92f, 0.92f, 0.92f, 1.0f);
			const Entity faceEntity = rect(root, "Yüz", { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 0.0f }, {}, { 0.0f, -8.0f });
			image(faceEntity, face, {}, radius).raycastTarget = false;
			const Entity labelEntity = fill(faceEntity, "Yazı");
			UIText& caption = text(labelEntity, label, fontSize, Color::white, true);
			caption.outlineWidth = 2.0f;
			caption.outlineColor = Color(lip.r * 0.6f, lip.g * 0.6f, lip.b * 0.6f, 0.8f);
			caption.wrap = false;
			if (script(root, "UIButtonFx")) {
				set(root, "UIButtonFx", "face", faceEntity);
				set(root, "UIButtonFx", "faceColor", face);
				set(root, "UIButtonFx", "faceHoverColor", hover);
				set(root, "UIButtonFx", "hoverSound", sound("Sounds/ButonUstu.wav"));
				set(root, "UIButtonFx", "clickSound", sound("Sounds/ButonTik.wav"));
				set(root, "UIButtonFx", "uiAudio", scene.findByID(uiAudio));
			}
			return root;
		}
	};

	// --- Proje ayarları ---

	void writeInput(const fs::path& root, std::vector<std::string>& errors) {
		using Kind = InputBinding::Kind;
		std::vector<InputAction> actions;
		for (InputAction& action : InputActions::getDefaults()) {
			if (action.name == "Fire")
				continue;	// bu oyunda ateş yok
			if (action.name == "Look")
				action.bindings = { { Kind::GamepadStick, 1, {}, 1.0f } };	// fareyle döndürme script'te (sağ tuşla sürükleme)
			actions.push_back(std::move(action));
		}
		InputAction pause;
		pause.name = "Pause";
		pause.type = InputActionType::Button;
		pause.bindings = { { Kind::Key, static_cast<uint16_t>(Key::Escape), {}, 1.0f }, { Kind::Key, static_cast<uint16_t>(Key::P), {}, 1.0f },
			{ Kind::GamepadButton, static_cast<uint16_t>(GamepadButton::Start), {}, 1.0f } };
		actions.push_back(pause);
		InputActions::set(actions);
		std::string error;
		if (!InputActions::save(root / InputActions::SettingsFile, &error))
			errors.push_back("girdi ayarları yazılamadı: " + error);
	}

	void writeLayersAndPhysics(const fs::path& root, std::vector<std::string>& errors) {
		Layers::Names names = Layers::getDefaults();
		names[2] = "Oyuncu";
		names[3] = "Toplanabilir";
		Layers::set(names);
		std::string error;
		if (!Layers::save(root / Layers::SettingsFile, &error))
			errors.push_back("katmanlar yazılamadı: " + error);
		PhysicsSettings physics = PhysicsSettings::getProject();
		physics.gravity = Vector3(0.0f, -20.0f, 0.0f);	// oyun hissi: hızlı düşüş, kısa zıplama
		physics.setCollision(3, 3, false);				// kristaller birbirine ve araziye çarpmaz (yalnızca trigger)
		physics.setCollision(3, LayerMask::Default, false);
		PhysicsSettings::setProject(physics);
		if (!PhysicsSettings::save(root / PhysicsSettings::SettingsFile, &error))
			errors.push_back("fizik ayarları yazılamadı: " + error);
		AudioSettings audio = AudioSettings::getProject();
		audio.musicVolume = 0.7f;
		AudioSettings::setProject(audio);
		if (!AudioSettings::save(root / AudioSettings::SettingsFile, &error))
			errors.push_back("ses ayarları yazılamadı: " + error);
	}

	void writeMaterial(const fs::path& path, const Vector4& color, float roughness, UUID albedo, UUID normal, float tiling, float normalScale,
		std::vector<std::string>& errors) {
		MaterialDefinition definition;
		definition.parameters["BaseColor"] = color;
		definition.parameters["Roughness"] = Vector4(roughness, 0.0f, 0.0f, 0.0f);
		definition.parameters["Tiling"] = Vector4(tiling, tiling, 0.0f, 0.0f);
		definition.parameters["NormalScale"] = Vector4(normalScale, 0.0f, 0.0f, 0.0f);
		if (albedo.isValid())
			definition.textures["AlbedoMap"] = albedo;
		if (normal.isValid())
			definition.textures["NormalMap"] = normal;
		std::error_code ec;
		fs::create_directories(path.parent_path(), ec);
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file << MaterialFile::serialize(definition);
		if (!file)
			errors.push_back("materyal yazılamadı: " + path.filename().string());
	}

	Vector4 srgb(uint32_t hex) {
		return { static_cast<float>((hex >> 16) & 0xFF) / 255.0f, static_cast<float>((hex >> 8) & 0xFF) / 255.0f, static_cast<float>(hex & 0xFF) / 255.0f, 1.0f };
	}
}

void* SampleGame::findScriptField(Entity entity, std::string_view type, std::string_view field) {
	return editField(entity, type, field);
}

std::vector<std::string> SampleGame::findMissing(EditorContext& context) {
	std::vector<std::string> missing;
	AssetManager& assets = *context.assets;
	for (const char* path : { "Models/Ada.glb", "Models/Fox.glb", "Models/Lantern.glb", "Models/Kristal.glb", "Models/Gokyuzu.glb",
		"Fonts/Baslik.ttf", "Music/Muzik.wav", "Sounds/Kristal.wav", "UI/Kristal.png", "Textures/Cimen.png" }) {
		const UUID id = assets.findByPath(path);
		const AssetMetadata* metadata = id.isValid() ? assets.getMetadata(id) : nullptr;
		if (!metadata || (metadata->type == AssetType::Model && !assets.getModel(id)))
			missing.emplace_back(path);
	}
	// Bütün modeller yüklensin (ilk istek yüklemeyi başlatır).
	for (const AssetMetadata* metadata : assets.getAssets()) {
		if (metadata->type == AssetType::Model && !assets.getModel(metadata->id))
			missing.push_back(metadata->path);
	}
	for (const char* type : { "GameManager", "PlayerController", "CameraRig", "Crystal", "Hud", "MainMenu", "ResultScreen", "ScreenFader",
		"UIButtonFx", "UIPopIn", "Checkpoint", "Hazard", "KillZone", "BouncePad", "HintZone", "MovingPlatform", "ShardBurst", "FloatingText",
		"LanternFlicker", "CloudDrift", "Spinner", "DebugOverlay" }) {
		if (!ComponentRegistry::findBehaviourType(type))
			missing.emplace_back(type);
	}
	return missing;
}

std::vector<std::string> SampleGame::writeSettings(EditorContext& context) {
	std::vector<std::string> errors;
	const fs::path root = context.project.getRoot();
	writeInput(root, errors);
	writeLayersAndPhysics(root, errors);

	AssetManager& assets = *context.assets;
	const fs::path materials = context.project.getAssetsDirectory() / "Materials";
	const UUID grass = assets.findByPath("Textures/Cimen.png"), grassNormal = assets.findByPath("Textures/Cimen_normal.png");
	const UUID rock = assets.findByPath("Textures/Kaya.png"), rockNormal = assets.findByPath("Textures/Kaya_normal.png");
	const UUID dirt = assets.findByPath("Textures/Toprak.png");
	writeMaterial(materials / "Cimen.cmat", srgb(0x7CC552), 0.95f, grass, grassNormal, 1.0f, 0.6f, errors);
	writeMaterial(materials / "Kayalik.cmat", srgb(0x9A938C), 0.9f, rock, rockNormal, 0.5f, 0.9f, errors);
	writeMaterial(materials / "Toprak.cmat", srgb(0xA0703F), 1.0f, dirt, UUID::invalid(), 1.0f, 1.0f, errors);
	writeMaterial(materials / "AdaAlti.cmat", srgb(0x7B6A60), 1.0f, rock, rockNormal, 0.35f, 1.0f, errors);

	// Başlıkların yazı tipi: Inter'in kalın hali (değişken yazı tipinin kalınlık ekseni; import ayarı).
	if (auto* editorAssets = dynamic_cast<EditorAssetManager*>(context.assets)) {
		const UUID font = assets.findByPath("Fonts/Baslik.ttf");
		AssetMetadata* metadata = font.isValid() ? editorAssets->getRegistry().getMutable(font) : nullptr;
		if (metadata) {
			metadata->font.weight = 800.0f;
			if (!editorAssets->getRegistry().writeMeta(*metadata))
				errors.push_back("yazı tipinin .meta'sı yazılamadı");
		}
		else {
			errors.push_back("Fonts/Baslik.ttf yok");
		}
	}
	return errors;
}

bool SampleGame::settingsReady(EditorContext& context) {
	AssetManager& assets = *context.assets;
	for (const char* path : { "Materials/Cimen.cmat", "Materials/Kayalik.cmat", "Materials/Toprak.cmat", "Materials/AdaAlti.cmat" })
		if (!assets.findByPath(path).isValid())
			return false;
	const FontAsset* font = assets.getFont(assets.findByPath("Fonts/Baslik.ttf"));
	return font && font->data && font->data->weight == 800.0f;
}

std::vector<std::string> SampleGame::buildScene(EditorContext& context) {
	AssetManager& assets = *context.assets;
	assets.waitForLoads();
	Scene& scene = *context.editScene;
	Setup s{ context, scene, assets };
	s.titleFont = Font(s.id("Fonts/Baslik.ttf"));
	s.materialMap = { { "Çimen", s.id("Materials/Cimen.cmat") }, { "Kayalık", s.id("Materials/Kayalik.cmat") },
		{ "Toprak", s.id("Materials/Toprak.cmat") }, { "Ada Altı", s.id("Materials/AdaAlti.cmat") } };
	const int playerLayer = Layers::find("Oyuncu");
	const int collectibleLayer = Layers::find("Toplanabilir");
	const fs::path prefabs = context.project.getAssetsDirectory() / "Prefabs";

	// --- Ortam: güneş, ortam ışığı, gökyüzü, kamera ---
	if (const Entity floor = scene.findByName("Zemin"))
		scene.destroy(floor);
	// Gökyüzü kubbesi (model) arka planı çizer; ışık ve yansımalar gerçek gökyüzünden (güneşin yönüne göre).
	scene.getEnvironment().sky = SkyMode::Atmosphere;
	// Adaların arasında hafif sis: uzaklar havaya karışır, güneşe bakınca parlar, ağaçların arasından ışık huzmeleri.
	{
		Environment& environment = scene.getEnvironment();
		environment.fog = true;
		environment.fogDensity = 0.01f;
		environment.fogHeight = 0.0f;
		environment.fogFalloff = 5.0f;
	}
	if (const Entity sun = scene.findByName("Güneş")) {
		sun.getTransform().rotation = Quaternion::euler(-48.0f, 28.0f, 0.0f);
		Light& light = *sun.getComponent<Light>();
		light.color = Color(1.0f, 0.95f, 0.84f);
		light.intensity = 1.7f;
	}
	s.noShadows(s.model("Models/Gokyuzu.glb", Vector3::zero, 0.0f, 400.0f, {}, "Gökyüzü"));
	const Entity camera = scene.findByName("Ana Kamera");
	if (!camera) {
		s.errors.push_back("Ana Kamera yok");
		return s.errors;
	}
	camera.getTransform().position = Vector3(0.0f, 15.0f, 36.0f);
	camera.getTransform().lookAt(Vector3(0.0f, 1.0f, 0.0f));
	{
		Camera& component = *camera.getComponent<Camera>();
		component.backgroundColor = Color(0.66f, 0.8f, 0.95f, 1.0f);
		component.fieldOfView = 60.0f;
		component.farClip = 1000.0f;
	}

	// --- Ada, adacıklar, taşlar ---
	const Entity island = s.model("Models/Ada.glb", Vector3::zero, 0.0f, 1.0f, {}, "Ada");
	s.meshColliders(island);
	for (const auto& [position, yaw, name] : { std::tuple{ WestIslet, 30.0f, "Batı Adacığı" }, std::tuple{ EastIslet, -50.0f, "Doğu Adacığı" } }) {
		const Entity islet = s.model("Models/Adacik.glb", position, yaw, 1.0f, {}, name);
		s.meshColliders(islet);
	}
	const Entity stones = scene.createEntity("Basamak Taşları");
	int stoneIndex = 0;
	for (const Vector3& position : { Vector3(-17.0f, 0.0f, 2.0f), Vector3(-20.5f, 0.5f, 3.0f), Vector3(-23.6f, 1.0f, 2.0f) }) {
		const Entity stone = s.model("Models/TasPlatform.glb", position, 40.0f * static_cast<float>(stoneIndex), 1.0f, stones,
			std::format("Taş {}", ++stoneIndex));
		s.meshColliders(stone);
	}
	// Hareketli platform: gövde kökte (Kinematic), şekli modelin mesh'i
	const Entity platform = s.model("Models/TasPlatform.glb", Vector3(18.0f, 0.0f, 0.0f), 15.0f, 1.0f, {}, "Hareketli Platform");
	{
		RigidBody& body = platform.addComponent<RigidBody>();
		body.type = BodyType::Kinematic;
		platform.addComponent<MeshCollider>().mesh = s.firstMesh(platform);
		if (s.script(platform, "MovingPlatform")) {
			s.set(platform, "MovingPlatform", "offset", Vector3(5.6f, 0.0f, 0.0f));
			s.set(platform, "MovingPlatform", "travelTime", 3.2f);
		}
	}

	// --- Bitkiler, kayalar, süsler ---
	const Entity nature = scene.createEntity("Doğa");
	for (const auto& [x, z, yaw] : { std::tuple{ -12.0f, 6.0f, 10.0f }, std::tuple{ -13.0f, -2.0f, 70.0f }, std::tuple{ 12.0f, 8.0f, 130.0f },
		std::tuple{ -3.0f, -12.5f, 200.0f }, std::tuple{ 13.5f, -3.0f, 40.0f }, std::tuple{ -6.5f, 11.5f, 300.0f } }) {
		const Entity tree = s.model("Models/Cam.glb", ground(x, z, -0.05f), yaw, 1.0f + 0.1f * std::sin(x), nature, "Çam");
		CapsuleCollider& capsule = tree.addComponent<CapsuleCollider>();
		capsule.radius = 0.3f;
		capsule.height = 3.0f;
		capsule.center = Vector3(0.0f, 1.5f, 0.0f);
	}
	for (const auto& [x, z, yaw] : { std::tuple{ -10.0f, 10.0f, 30.0f }, std::tuple{ 10.0f, 10.5f, 160.0f }, std::tuple{ 2.0f, -13.5f, 250.0f },
		std::tuple{ 5.0f, -12.8f, 90.0f } }) {
		const Entity tree = s.model("Models/Agac.glb", ground(x, z, -0.05f), yaw, 1.0f + 0.08f * std::cos(z), nature, "Ağaç");
		CapsuleCollider& capsule = tree.addComponent<CapsuleCollider>();
		capsule.radius = 0.3f;
		capsule.height = 2.6f;
		capsule.center = Vector3(0.0f, 1.3f, 0.0f);
	}
	const Entity westTree = s.model("Models/Cam.glb", WestIslet + Vector3(-1.8f, -0.05f, -1.7f), 50.0f, 0.9f, nature, "Çam");
	westTree.addComponent<CapsuleCollider>().center = Vector3(0.0f, 1.0f, 0.0f);
	const Entity eastTree = s.model("Models/Agac.glb", EastIslet + Vector3(2.5f, -0.05f, 0.6f), 120.0f, 0.95f, nature, "Ağaç");
	eastTree.addComponent<CapsuleCollider>().center = Vector3(0.0f, 1.0f, 0.0f);
	for (const auto& [x, z, scale, yaw] : { std::tuple{ -6.0f, 8.5f, 0.9f, 20.0f }, std::tuple{ 8.5f, 3.5f, 1.1f, 80.0f }, std::tuple{ 1.5f, -10.0f, 1.0f, 140.0f },
		std::tuple{ 15.0f, 3.5f, 0.8f, 200.0f }, std::tuple{ -9.5f, 6.5f, 0.7f, 260.0f }, std::tuple{ 4.5f, 11.5f, 0.75f, 320.0f } }) {
		const Entity rock = s.model("Models/Kaya.glb", ground(x, z, -0.15f), yaw, scale, nature, "Kaya");
		s.meshColliders(rock);
	}
	for (const auto& [x, z] : { std::pair{ -9.0f, 3.5f }, std::pair{ 8.0f, 7.5f }, std::pair{ -1.0f, -8.5f }, std::pair{ 4.0f, -1.0f } })
		s.model("Models/Cali.glb", ground(x, z, -0.05f), x * 20.0f, 1.0f, nature, "Çalı");
	for (const auto& [x, z] : { std::pair{ -2.5f, 7.5f }, std::pair{ 3.0f, 7.0f }, std::pair{ -6.5f, 2.5f }, std::pair{ 6.5f, 0.5f },
		std::pair{ -3.0f, -5.0f }, std::pair{ 9.0f, 6.0f }, std::pair{ -9.0f, -1.5f }, std::pair{ 1.0f, 12.5f } })
		s.model("Models/Cicekler.glb", ground(x, z, -0.02f), x * 37.0f, 1.0f, nature, "Çiçekler");
	{
		uint32_t seed = 12345u;
		const auto next = [&seed] {
			seed = seed * 1664525u + 1013904223u;
			return static_cast<float>(seed >> 8) / static_cast<float>(1u << 24);
		};
		for (int i = 0; i < 36; ++i) {
			const float angle = next() * 2.0f * Mathf::PI;
			const float radius = 2.0f + next() * 11.5f;
			const float x = std::cos(angle) * radius, z = std::sin(angle) * radius;
			if (std::hypot(x - 7.5f, z + 6.5f) < 6.4f)
				continue;	// yaylanın yamacı
			s.model("Models/Ot.glb", ground(x, z, -0.02f), next() * 360.0f, 0.8f + next() * 0.6f, nature, "Ot");
		}
	}
	s.model("Models/KristalKumesi.glb", ground(9.2f, -8.8f, -0.05f), 20.0f, 1.2f, nature, "Kristal Kümesi");
	s.model("Models/KristalKumesi.glb", WestIslet + Vector3(0.8f, -0.05f, 2.4f), 140.0f, 0.9f, nature, "Kristal Kümesi");
	s.model("Models/KristalKumesi.glb", EastIslet + Vector3(0.2f, -0.05f, -2.9f), 260.0f, 1.0f, nature, "Kristal Kümesi");
	const Entity clouds = scene.createEntity("Bulutlar");
	int cloudIndex = 0;
	for (const auto& [position, scale] : { std::pair{ Vector3(-38.0f, -6.0f, -20.0f), 3.0f }, std::pair{ Vector3(35.0f, -10.0f, -30.0f), 3.5f },
		std::pair{ Vector3(45.0f, 4.0f, 20.0f), 2.6f }, std::pair{ Vector3(-25.0f, 8.0f, 40.0f), 3.2f }, std::pair{ Vector3(10.0f, -14.0f, 45.0f), 4.0f },
		std::pair{ Vector3(-52.0f, 2.0f, 10.0f), 2.8f }, std::pair{ Vector3(20.0f, 10.0f, -50.0f), 3.0f }, std::pair{ Vector3(-10.0f, -18.0f, -42.0f), 4.5f } }) {
		const Entity cloud = s.model(cloudIndex % 2 ? "Models/Bulut2.glb" : "Models/Bulut.glb", position, cloudIndex * 47.0f, scale, clouds, "Bulut");
		if (s.script(cloud, "CloudDrift"))
			s.set(cloud, "CloudDrift", "speed", 0.7f + 0.15f * static_cast<float>(cloudIndex % 4));
		++cloudIndex;
	}

	// --- Fenerler (ışıkları titrer) ---
	const UUID lanternModel = s.id("Models/Lantern.glb");
	const ModelAsset* lanternAsset = lanternModel.isValid() ? assets.getModel(lanternModel) : nullptr;
	for (const auto& [position, yaw] : { std::pair{ ground(-2.4f, 7.6f), 200.0f }, std::pair{ ground(9.3f, -4.6f), 120.0f },
		std::pair{ EastIslet + Vector3(-2.0f, 0.0f, 2.2f), 300.0f } }) {
		if (!lanternAsset)
			break;
		const glm::vec3 size = lanternAsset->bounds.max - lanternAsset->bounds.min;
		const float scale = 2.6f / std::max(size.y, 1.0e-4f);
		const Entity lantern = s.model("Models/Lantern.glb", position + Vector3(0.0f, -lanternAsset->bounds.min.y * scale, 0.0f), yaw, scale, nature, "Fener");
		// Direğe çarpılsın: direğin dünyadaki yerinde ayrı bir collider (modelin içindeki ölçekli node'lardan bağımsız)
		if (const Entity pole = findDescendant(lantern, "LanternPole_Body")) {
			const Vector3 base = pole.getTransform().getWorldPosition();
			const Entity blocker = scene.createEntity("Fener Direği", nature);
			blocker.getTransform().position = Vector3(base.x, position.y + 1.3f, base.z);
			CapsuleCollider& capsule = blocker.addComponent<CapsuleCollider>();
			capsule.radius = 0.2f;
			capsule.height = 2.6f;
		}
		const Entity head = findDescendant(lantern, "LanternPole_Lantern");
		const Entity light = s.pointLight("Işık", head ? head : lantern, Vector3::zero, Color(1.0f, 0.66f, 0.3f), 2.6f, 7.0f);
		if (s.script(light, "LanternFlicker"))
			s.set(light, "LanternFlicker", "baseIntensity", 2.6f);
	}
	{
		const Entity spot = scene.createEntity("Yayla Işığı");
		spot.getTransform().position = ground(7.6f, -6.8f, 7.0f);
		spot.getTransform().rotation = Quaternion::euler(-90.0f, 0.0f, 0.0f);
		Light& light = spot.addComponent<Light>();
		light.type = LightType::Spot;
		light.color = Color(0.78f, 0.55f, 1.0f);
		light.intensity = 3.0f;
		light.range = 11.0f;
		light.spotAngle = 55.0f;
	}

	// --- Tabela (dünyada duran arayüz: WorldSpace canvas) ---
	{
		const Entity sign = s.model("Models/Tabela.glb", ground(2.8f, 7.8f, -0.05f), -25.0f, 1.0f, {}, "Tabela");
		sign.addComponent<BoxCollider>().size = Vector3(2.1f, 2.0f, 0.3f);
		sign.getComponent<BoxCollider>()->center = Vector3(0.0f, 1.0f, 0.05f);
		const Entity board = scene.createEntity("Tabela Yazısı", sign);
		board.getTransform().position = Vector3(0.0f, 1.35f, 0.125f);
		Canvas& canvas = board.addComponent<Canvas>();
		canvas.renderMode = CanvasRenderMode::WorldSpace;
		canvas.pixelsPerUnit = 100.0f;
		RectTransform& rectTransform = board.addComponent<RectTransform>();
		rectTransform.size = Vector2(190.0f, 92.0f);
		const Color ink(0.32f, 0.17f, 0.07f, 1.0f);
		s.text(s.at(board, "Başlık", { 0.5f, 0.0f }, { 0.5f, 0.0f }, { 0.0f, 6.0f }, { 186.0f, 30.0f }), "KRİSTAL VADİSİ", 19.0f, ink, true).wrap = false;
		s.text(s.at(board, "Görev", { 0.5f, 0.0f }, { 0.5f, 0.0f }, { 0.0f, 38.0f }, { 186.0f, 24.0f }), "10 kristali topla!", 16.0f, ink, false).wrap = false;
		s.text(s.at(board, "Yön", { 0.5f, 0.0f }, { 0.5f, 0.0f }, { 0.0f, 66.0f }, { 186.0f, 20.0f }), "← Taşlar          Platform →", 12.0f,
			Color(0.42f, 0.25f, 0.12f, 1.0f), false).wrap = false;
	}

	// --- Arayüz sesleri, müzik, rüzgâr ---
	const Entity uiAudio = scene.createEntity("Arayüz Sesleri");
	{
		AudioSource& source = uiAudio.addComponent<AudioSource>();
		source.playOnStart = false;
		s.uiAudio = uiAudio.getID();
	}
	const Entity music = scene.createEntity("Müzik");
	{
		AudioSource& source = music.addComponent<AudioSource>();
		source.clip = s.sound("Music/Muzik.wav");
		source.group = AudioGroup::Music;
		source.loop = true;
		source.volume = 0.6f;
	}
	{
		AudioSource& source = scene.createEntity("Rüzgâr").addComponent<AudioSource>();
		source.clip = s.sound("Sounds/Ruzgar.wav");
		source.loop = true;
		source.volume = 0.22f;
	}

	// --- Prefab'lar: parçalanma efekti, "+1" yazısı, kristal ---
	UUID burstPrefab = UUID::invalid(), popupPrefab = UUID::invalid(), crystalPrefab = UUID::invalid();
	{
		const Entity burst = scene.createEntity("Kristal Parçaları");
		for (int i = 0; i < 7; ++i) {
			const Entity shard = s.model("Models/Kristal.glb", Vector3::zero, static_cast<float>(i) * 51.0f, 0.22f + 0.04f * static_cast<float>(i % 3), burst, "Parça");
			if (shard)
				shard.getTransform().rotation = Quaternion::euler(static_cast<float>(i) * 37.0f, static_cast<float>(i) * 51.0f, static_cast<float>(i) * 23.0f);
		}
		const Entity flash = s.pointLight("Parıltı", burst, Vector3::zero, Color(0.55f, 0.95f, 1.0f), 4.0f, 5.0f);
		if (s.script(burst, "ShardBurst"))
			s.set(burst, "ShardBurst", "flash", flash);
		burstPrefab = Actions::createPrefab(context, burst, prefabs);
		scene.destroy(burst);
	}
	{
		const Entity popup = scene.createEntity("Artı Bir");
		Canvas& canvas = popup.addComponent<Canvas>();
		canvas.renderMode = CanvasRenderMode::WorldSpace;
		canvas.pixelsPerUnit = 100.0f;
		popup.addComponent<RectTransform>().size = Vector2(160.0f, 90.0f);
		UIText& label = s.text(s.fill(popup, "Yazı"), "+1", 72.0f, Color(0.6f, 0.96f, 1.0f, 1.0f), true);
		label.outlineWidth = 5.0f;
		label.outlineColor = Color(0.03f, 0.18f, 0.32f, 1.0f);
		label.wrap = false;
		s.script(popup, "FloatingText");
		popupPrefab = Actions::createPrefab(context, popup, prefabs);
		scene.destroy(popup);
	}
	std::vector<Entity> crystals;
	{
		const Vector3 first = ground(-4.0f, 5.0f, 1.0f);
		const Entity crystal = scene.createEntity("Kristal");
		crystal.getTransform().position = first;
		crystal.setLayer(collectibleLayer);
		crystal.setTag("Kristal");
		SphereCollider& sphere = crystal.addComponent<SphereCollider>();
		sphere.radius = 0.75f;
		sphere.isTrigger = true;
		const Entity visual = s.model("Models/Kristal.glb", Vector3::zero, 0.0f, 0.9f, crystal, "Model");
		s.pointLight("Işık", crystal, Vector3(0.0f, 0.1f, 0.0f), Color(0.45f, 0.9f, 1.0f), 1.5f, 3.5f);
		if (s.script(crystal, "Crystal")) {
			s.set(crystal, "Crystal", "pickupSound", s.sound("Sounds/Kristal.wav"));
			s.set(crystal, "Crystal", "burstEffect", Prefab(burstPrefab));
			s.set(crystal, "Crystal", "scorePopup", Prefab(popupPrefab));
			s.set(crystal, "Crystal", "visual", visual);
		}
		crystalPrefab = Actions::createPrefab(context, crystal, prefabs);
		crystals.push_back(crystal);
		const Entity group = scene.createEntity("Kristaller");
		crystal.setParent(group);
		for (const Vector3& position : { ground(5.0f, 4.0f, 1.0f), ground(-1.5f, 1.0f, 1.0f), ground(-8.0f, -8.5f, 1.0f), ground(-11.5f, -5.0f, 1.0f),
			ground(6.5f, -5.5f, 1.0f), ground(8.5f, -8.2f, 1.0f), WestIslet + Vector3(-0.8f, 1.0f, 0.7f), EastIslet + Vector3(0.8f, 1.0f, 1.6f),
			EastIslet + Vector3(1.8f, 1.0f, -1.4f) }) {
			if (const Entity instance = Actions::instantiatePrefab(context, crystalPrefab, group, &position))
				crystals.push_back(instance);
		}
	}
	if (crystals.size() != 10)
		s.errors.push_back(std::format("kristal sayısı {} (10 olmalı)", crystals.size()));

	// --- Oyun nesneleri: dönen kütük, mantar, kontrol noktaları, boşluk, ipuçları ---
	{
		const Entity spinner = s.model("Models/DonenKutuk.glb", ground(-8.0f, -5.0f, -0.05f), 0.0f, 1.0f, {}, "Dönen Kütük");
		if (const Entity stump = findDescendant(spinner, "Gövde")) {
			BoxCollider& box = stump.addComponent<BoxCollider>();
			box.size = Vector3(1.1f, 0.55f, 1.1f);
			box.center = Vector3(0.0f, 0.27f, 0.0f);
		}
		if (const Entity arm = findDescendant(spinner, "Kol")) {
			arm.setLayer(LayerMask::IgnoreRaycast);	// kamera kola takılıp oyuncunun önüne geçmesin; çarpma temasla algılanır
			arm.addComponent<RigidBody>().type = BodyType::Kinematic;
			BoxCollider& box = arm.addComponent<BoxCollider>();
			box.size = Vector3(9.0f, 0.6f, 0.6f);
			if (s.script(arm, "Spinner"))
				s.set(arm, "Spinner", "speed", 75.0f);
			s.script(arm, "Hazard");
		}
		else {
			s.errors.push_back("dönen kütüğün kolu yok");
		}
	}
	{
		const Entity mushroom = s.model("Models/Mantar.glb", ground(2.2f, -1.9f, -0.05f), 0.0f, 1.0f, {}, "Zıplatan Mantar");
		CapsuleCollider& body = mushroom.addComponent<CapsuleCollider>();
		body.radius = 0.85f;
		body.height = 1.7f;
		body.center = Vector3(0.0f, 0.3f, 0.0f);
		const Entity pad = s.trigger("Zıplatıcı", Vector3(0.0f, 1.35f, 0.0f), Vector3(1.6f, 0.5f, 1.6f), mushroom);
		if (s.script(pad, "BouncePad")) {
			s.set(pad, "BouncePad", "bounceSound", s.sound("Sounds/Sicrama.wav"));
			s.set(pad, "BouncePad", "visual", findDescendant(mushroom, "Mantar"));
		}
	}
	const Entity checkpoints = scene.createEntity("Kontrol Noktaları");
	for (const auto& [position, yaw, flagOffset] : { std::tuple{ WestIslet + Vector3(2.0f, 0.0f, -0.8f), 90.0f, Vector3(-0.2f, 0.0f, -1.2f) },
		std::tuple{ EastIslet + Vector3(-2.2f, 0.0f, -0.6f), -90.0f, Vector3(0.2f, 0.0f, -1.2f) },
		std::tuple{ ground(5.8f, -7.0f), 135.0f, Vector3(-0.9f, 0.0f, -0.6f) } }) {
		const Entity checkpoint = s.trigger("Kontrol Noktası", position, Vector3(2.4f, 2.6f, 2.4f), checkpoints);
		checkpoint.getComponent<BoxCollider>()->center = Vector3(0.0f, 1.3f, 0.0f);
		const Entity flag = s.model("Models/Bayrak.glb", flagOffset, yaw + 180.0f, 1.0f, checkpoint, "Bayrak");
		if (s.script(checkpoint, "Checkpoint")) {
			s.set(checkpoint, "Checkpoint", "flag", findDescendant(flag, "Kumaş"));
			s.set(checkpoint, "Checkpoint", "respawnYaw", yaw);
		}
	}
	{
		const Entity voidZone = s.trigger("Boşluk", Vector3(0.0f, -26.0f, 0.0f), Vector3(300.0f, 10.0f, 300.0f));
		s.script(voidZone, "KillZone");
	}
	const Entity hints = scene.createEntity("İpuçları");
	for (const auto& [position, size, message] : {
		std::tuple{ Vector3(2.2f, 1.0f, -1.9f), Vector3(6.0f, 3.0f, 6.0f), "Kırmızı mantara zıpla: seni yaylaya fırlatır!" },
		std::tuple{ Vector3(-13.0f, 1.0f, 2.2f), Vector3(4.0f, 3.0f, 7.0f), "Taşların üstünden zıplayarak batıdaki adacığa geç." },
		std::tuple{ Vector3(14.5f, 1.0f, 0.0f), Vector3(4.0f, 3.0f, 7.0f), "Platform yanına gelince üstüne atla (Shift ile koşarak daha uzağa zıplarsın)." },
		std::tuple{ Vector3(-8.0f, 1.0f, -5.0f), Vector3(13.0f, 3.0f, 13.0f), "Dönen kütüğe dikkat! Üstünden zıplayabilirsin." } }) {
		const Entity zone = s.trigger("İpucu", position, size, hints);
		if (s.script(zone, "HintZone"))
			s.set(zone, "HintZone", "message", std::string(message));
	}

	// --- Oyuncu ---
	const Entity player = scene.createEntity("Oyuncu");
	player.getTransform().position = ground(SpawnPoint.x, SpawnPoint.z, 0.05f);
	player.setLayer(playerLayer);
	player.setTag("Oyuncu");
	{
		RigidBody& body = player.addComponent<RigidBody>();
		body.friction = 0.0f;
		body.linearDamping = 0.0f;
		body.freezeRotationX = body.freezeRotationY = body.freezeRotationZ = true;
		CapsuleCollider& capsule = player.addComponent<CapsuleCollider>();
		capsule.radius = 0.35f;
		capsule.height = 1.0f;
		capsule.center = Vector3(0.0f, 0.5f, 0.0f);
	}
	const Entity fox = s.model("Models/Fox.glb", Vector3::zero, 180.0f, 0.01f, player, "Tilki");
	// Oyuncunun hemen altındaki yardımcı gölge: güneş eğik gelse de zıplarken nereye konulacağı görünür.
	const Entity playerShadow = s.model("Models/Golge.glb", player.getTransform().position, 0.0f, 1.0f, {}, "Oyuncunun Gölgesi");
	s.noShadows(playerShadow);
	if (s.script(player, "PlayerController")) {
		s.set(player, "PlayerController", "model", fox);
		s.set(player, "PlayerController", "cameraRig", camera);
		s.set(player, "PlayerController", "shadow", playerShadow);
		s.set(player, "PlayerController", "jumpSound", s.sound("Sounds/Zipla.wav"));
		s.set(player, "PlayerController", "landSound", s.sound("Sounds/Konma.wav"));
	}
	if (s.script(camera, "CameraRig"))
		s.set(camera, "CameraRig", "target", player);

	// --- Arayüz ---
	const Entity canvasEntity = scene.createEntity("Arayüz");
	canvasEntity.addComponent<Canvas>().matchWidthOrHeight = 1.0f;	// yüksekliğe uyar: geniş ekranda da dikey yerleşim sığar
	canvasEntity.addComponent<RectTransform>();
	const Vector2 topLeft{ 0.0f, 0.0f }, topCenter{ 0.5f, 0.0f }, topRight{ 1.0f, 0.0f }, center{ 0.5f, 0.5f }, bottomCenter{ 0.5f, 1.0f };
	const Vector2 leftCenter{ 0.0f, 0.5f }, bottomLeft{ 0.0f, 1.0f }, bottomRight{ 1.0f, 1.0f };

	// Göstergeler
	const Entity hud = s.fill(canvasEntity, "Göstergeler");
	Entity crystalPanel, crystalText, crystalIcon, timerPanel, timerText, banner, toast;
	std::vector<Entity> hearts;
	{
		crystalPanel = s.panel(hud, "Kristal Paneli", topLeft, topLeft, { 36.0f, 32.0f }, { 280.0f, 92.0f }, PanelColor, 46.0f, false);
		crystalIcon = s.at(crystalPanel, "İkon", leftCenter, leftCenter, { 14.0f, 0.0f }, { 76.0f, 76.0f });
		s.image(crystalIcon, Color::white, "UI/Kristal.png").preserveAspect = true;
		crystalText = s.at(crystalPanel, "Sayı", leftCenter, leftCenter, { 100.0f, 0.0f }, { 170.0f, 80.0f });
		UIText& count = s.text(crystalText, "0 / 10", 50.0f, Color::white, true, TextAlignment::Left);
		count.outlineWidth = 2.0f;
		count.outlineColor = Color(0.0f, 0.0f, 0.0f, 0.4f);
		count.wrap = false;

		timerPanel = s.panel(hud, "Süre Paneli", topCenter, topCenter, { 0.0f, 32.0f }, { 236.0f, 92.0f }, PanelColor, 46.0f, false);
		s.image(s.at(timerPanel, "İkon", leftCenter, leftCenter, { 16.0f, 0.0f }, { 66.0f, 66.0f }), Color::white, "UI/Saat.png").preserveAspect = true;
		timerText = s.at(timerPanel, "Süre", leftCenter, leftCenter, { 94.0f, 0.0f }, { 130.0f, 80.0f });
		UIText& time = s.text(timerText, "3:00", 52.0f, Color::white, true, TextAlignment::Left);
		time.outlineWidth = 2.0f;
		time.outlineColor = Color(0.0f, 0.0f, 0.0f, 0.4f);
		time.wrap = false;

		const Entity heartPanel = s.panel(hud, "Can Paneli", topRight, topRight, { -36.0f, 32.0f }, { 252.0f, 92.0f }, PanelColor, 46.0f, false);
		for (int i = 0; i < 3; ++i) {
			const Entity heart = s.at(heartPanel, std::format("Kalp {}", i + 1), leftCenter, center, { 52.0f + 74.0f * static_cast<float>(i), 0.0f }, { 66.0f, 66.0f });
			s.image(heart, Color::white, "UI/Kalp.png").preserveAspect = true;
			hearts.push_back(heart);
		}

		banner = s.at(hud, "Duyuru", { 0.5f, 0.36f }, center, {}, { 1600.0f, 220.0f });
		UIText& bannerText = s.text(banner, "BAŞLA!", 150.0f, Gold, true);
		bannerText.outlineWidth = 8.0f;
		bannerText.outlineColor = Navy;
		bannerText.wrap = false;
		banner.setActive(false);

		toast = s.at(hud, "İpucu", bottomCenter, bottomCenter, { 0.0f, -48.0f }, { 1180.0f, 78.0f });
		s.image(toast, PanelColor, {}, 39.0f);
		s.text(s.fill(toast, "Yazı", { -60.0f, 0.0f }), "İpucu", 31.0f, Color::white, false);
		toast.setActive(false);

		const Entity pauseHint = s.at(hud, "Duraklatma Bilgisi", bottomRight, bottomRight, { -36.0f, -48.0f }, { 250.0f, 50.0f });
		s.image(pauseHint, Color(PanelColor.r, PanelColor.g, PanelColor.b, 0.6f), {}, 25.0f).raycastTarget = false;
		s.text(s.fill(pauseHint, "Yazı"), "Esc / Start: Duraklat", 22.0f, Color(1.0f, 1.0f, 1.0f, 0.85f), false).wrap = false;
	}
	if (s.script(hud, "Hud")) {
		s.set(hud, "Hud", "crystalPanel", crystalPanel);
		s.set(hud, "Hud", "crystalText", crystalText);
		s.set(hud, "Hud", "crystalIcon", crystalIcon);
		s.set(hud, "Hud", "timerPanel", timerPanel);
		s.set(hud, "Hud", "timerText", timerText);
		s.set(hud, "Hud", "hearts", hearts);
		s.set(hud, "Hud", "heartFull", s.texture("UI/Kalp.png"));
		s.set(hud, "Hud", "heartEmpty", s.texture("UI/KalpBos.png"));
		s.set(hud, "Hud", "banner", banner);
		s.set(hud, "Hud", "toast", toast);
	}
	hud.setActive(false);

	// Ana menü
	const Entity menu = s.fill(canvasEntity, "Ana Menü");
	Entity playButton;
	{
		UIImage& side = s.image(s.rect(menu, "Karartma", { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, 0.5f }, {}, { 1150.0f, 0.0f }),
			Color(0.02f, 0.04f, 0.13f, 0.88f), "UI/Gecis.png");
		side.raycastTarget = false;
		s.image(s.fill(menu, "Vinyet"), Color(0.0f, 0.0f, 0.05f, 0.55f), "UI/Vinyet.png").raycastTarget = false;

		const Entity titleCrystal = s.at(menu, "Başlık Kristali", topLeft, center, { 188.0f, 252.0f }, { 150.0f, 150.0f });
		s.image(titleCrystal, Color::white, "UI/KristalBuyuk.png").preserveAspect = true;
		const Entity title = s.at(menu, "Başlık", topLeft, { 0.0f, 0.5f }, { 280.0f, 250.0f }, { 1000.0f, 250.0f });
		const Entity titleShadowEntity = s.fill(title, "Gölge");
		titleShadowEntity.getComponent<RectTransform>()->position = Vector2(6.0f, 10.0f);
		UIText& titleShadow = s.text(titleShadowEntity, "KRİSTAL\nVADİSİ", 124.0f, Color(0.0f, 0.0f, 0.05f, 0.35f), true, TextAlignment::Left);
		titleShadow.lineSpacing = 0.88f;
		titleShadow.wrap = false;
		titleShadow.outlineWidth = 7.0f;
		titleShadow.outlineColor = Color(0.0f, 0.0f, 0.05f, 0.35f);
		UIText& titleText = s.text(s.fill(title, "Yazı"), "KRİSTAL\nVADİSİ", 124.0f, Cream, true, TextAlignment::Left);
		titleText.lineSpacing = 0.88f;
		titleText.wrap = false;
		titleText.outlineWidth = 7.0f;
		titleText.outlineColor = Navy;
		const Entity subtitle = s.at(menu, "Alt Başlık", topLeft, topLeft, { 124.0f, 402.0f }, { 820.0f, 100.0f });
		const char* subtitleText = "Tilkiyi yönet, gökyüzündeki vadide 10 kristali\nsüre dolmadan topla.";
		const Entity subtitleShadow = s.fill(subtitle, "Gölge");
		subtitleShadow.getComponent<RectTransform>()->position = Vector2(2.0f, 3.0f);
		s.text(subtitleShadow, subtitleText, 32.0f, Color(0.0f, 0.02f, 0.08f, 0.7f), false, TextAlignment::Left, TextVerticalAlignment::Top);
		s.text(s.fill(subtitle, "Yazı"), subtitleText, 32.0f, SoftBlue, false, TextAlignment::Left, TextVerticalAlignment::Top);

		const Entity buttons = s.at(menu, "Butonlar", topLeft, topLeft, { 124.0f, 530.0f }, { 480.0f, 360.0f });
		playButton = s.button(buttons, "Oyna Butonu", "OYNA", topLeft, topLeft, { 0.0f, 0.0f }, { 480.0f, 104.0f }, ButtonStyle::Primary, 48.0f);
		const Entity helpButton = s.button(buttons, "Nasıl Oynanır Butonu", "NASIL OYNANIR?", topLeft, topLeft, { 0.0f, 128.0f }, { 480.0f, 92.0f },
			ButtonStyle::Secondary, 36.0f);
		const Entity settingsButton = s.button(buttons, "Ayarlar Butonu", "AYARLAR", topLeft, topLeft, { 0.0f, 244.0f }, { 480.0f, 92.0f },
			ButtonStyle::Secondary, 36.0f);

		// Nasıl oynanır sayfası
		const Entity help = s.at(menu, "Nasıl Oynanır", topLeft, topLeft, { 124.0f, 524.0f }, { 800.0f, 500.0f });
		const Entity helpCard = s.panel(help, "Kart", topLeft, topLeft, {}, { 800.0f, 500.0f }, CardColor, 28.0f, true);
		s.text(s.at(helpCard, "Başlık", topLeft, topLeft, { 40.0f, 26.0f }, { 520.0f, 64.0f }), "NASIL OYNANIR?", 42.0f, Cream, true, TextAlignment::Left);
		const Entity helpBack = s.button(helpCard, "Geri Butonu", "GERİ", topRight, topRight, { -32.0f, 24.0f }, { 170.0f, 66.0f }, ButtonStyle::Neutral, 28.0f);
		float row = 112.0f;
		for (const auto& [key, action] : { std::pair{ "W A S D", "Yürü" }, std::pair{ "Boşluk", "Zıpla" }, std::pair{ "Shift", "Koş" },
			std::pair{ "Sağ fare", "Kamerayı döndür (tekerlek: yakınlaştır)" }, std::pair{ "Esc", "Duraklat" } }) {
			const Entity chip = s.at(helpCard, "Tuş", topLeft, topLeft, { 40.0f, row }, { 160.0f, 44.0f });
			s.image(chip, Color(0.22f, 0.27f, 0.42f, 1.0f), {}, 12.0f);
			s.text(s.fill(chip, "Yazı"), key, 24.0f, Color::white, true).wrap = false;
			s.text(s.at(helpCard, "Açıklama", topLeft, topLeft, { 222.0f, row }, { 550.0f, 44.0f }), action, 27.0f, SoftBlue, false, TextAlignment::Left);
			row += 54.0f;
		}
		s.text(s.at(helpCard, "Gamepad", topLeft, topLeft, { 40.0f, row + 4.0f }, { 720.0f, 32.0f }),
			"Gamepad: sol çubuk, A, sol çubuğa basma, sağ çubuk, Start", 21.0f, Color(0.75f, 0.8f, 0.95f, 0.7f), false, TextAlignment::Left);
		s.image(s.at(helpCard, "Çizgi", topLeft, topLeft, { 40.0f, row + 48.0f }, { 720.0f, 2.0f }), Color(1.0f, 1.0f, 1.0f, 0.1f)).raycastTarget = false;
		s.text(s.at(helpCard, "Amaç", topLeft, topLeft, { 40.0f, row + 62.0f }, { 720.0f, 64.0f }),
			"Hedef: 3 dakikada 10 kristali topla.\nDüşersen ya da dönen kütüğe çarparsan bir can gider.", 23.0f, Color(1.0f, 0.86f, 0.55f, 1.0f), false,
			TextAlignment::Left, TextVerticalAlignment::Top);

		// Ayarlar sayfası
		const Entity settings = s.at(menu, "Ayarlar", topLeft, topLeft, { 124.0f, 524.0f }, { 800.0f, 340.0f });
		const Entity settingsCard = s.panel(settings, "Kart", topLeft, topLeft, {}, { 800.0f, 340.0f }, CardColor, 28.0f, true);
		s.text(s.at(settingsCard, "Başlık", topLeft, topLeft, { 40.0f, 26.0f }, { 520.0f, 64.0f }), "AYARLAR", 42.0f, Cream, true, TextAlignment::Left);
		const Entity settingsBack = s.button(settingsCard, "Geri Butonu", "GERİ", topRight, topRight, { -32.0f, 24.0f }, { 170.0f, 66.0f },
			ButtonStyle::Neutral, 28.0f);
		Entity volumeEntities[2][5];	// azalt, artır, bar, değer
		int volumeRow = 0;
		for (const auto& [icon, name] : { std::pair{ "UI/Muzik.png", "Müzik" }, std::pair{ "UI/Ses.png", "Efektler" } }) {
			const float y = 124.0f + 100.0f * static_cast<float>(volumeRow);
			s.image(s.at(settingsCard, "İkon", topLeft, { 0.0f, 0.5f }, { 40.0f, y + 32.0f }, { 52.0f, 52.0f }), SoftBlue, icon).preserveAspect = true;
			s.text(s.at(settingsCard, "Ad", topLeft, { 0.0f, 0.5f }, { 108.0f, y + 32.0f }, { 170.0f, 50.0f }), name, 30.0f, Color::white, true,
				TextAlignment::Left);
			volumeEntities[volumeRow][0] = s.button(settingsCard, std::format("{} Azalt", name), "–", topLeft, { 0.0f, 0.5f }, { 280.0f, y + 32.0f },
				{ 64.0f, 64.0f }, ButtonStyle::Neutral, 40.0f);
			const Entity track = s.at(settingsCard, "Bar", topLeft, { 0.0f, 0.5f }, { 364.0f, y + 32.0f }, { 240.0f, 22.0f });
			s.image(track, Color(0.02f, 0.03f, 0.08f, 0.9f), {}, 11.0f);
			const Entity fillEntity = s.fill(track, "Doluluk");
			s.image(fillEntity, Color(0.38f, 0.86f, 1.0f, 1.0f), {}, 11.0f).raycastTarget = false;
			volumeEntities[volumeRow][2] = fillEntity;
			volumeEntities[volumeRow][1] = s.button(settingsCard, std::format("{} Artır", name), "+", topLeft, { 0.0f, 0.5f }, { 624.0f, y + 32.0f },
				{ 64.0f, 64.0f }, ButtonStyle::Neutral, 40.0f);
			volumeEntities[volumeRow][3] = s.at(settingsCard, "Değer", topLeft, { 0.0f, 0.5f }, { 700.0f, y + 32.0f }, { 90.0f, 50.0f });
			s.text(volumeEntities[volumeRow][3], "%100", 26.0f, SoftBlue, true, TextAlignment::Left).wrap = false;
			++volumeRow;
		}

		UIText& footer = s.text(s.at(menu, "Alt Bilgi", bottomRight, bottomRight, { -40.0f, -30.0f }, { 1000.0f, 40.0f }),
			"Catalyst ile yapıldı   ·   F3: geliştirici bilgisi", 22.0f, Color(1.0f, 1.0f, 1.0f, 0.6f), false, TextAlignment::Right);
		footer.outlineWidth = 2.0f;
		footer.outlineColor = Color(0.0f, 0.0f, 0.1f, 0.35f);
		footer.wrap = false;

		if (s.script(menu, "MainMenu")) {
			s.set(menu, "MainMenu", "buttons", buttons);
			s.set(menu, "MainMenu", "helpPage", help);
			s.set(menu, "MainMenu", "settingsPage", settings);
			s.set(menu, "MainMenu", "helpButton", helpButton);
			s.set(menu, "MainMenu", "settingsButton", settingsButton);
			s.set(menu, "MainMenu", "helpBackButton", helpBack);
			s.set(menu, "MainMenu", "settingsBackButton", settingsBack);
			s.set(menu, "MainMenu", "musicDown", volumeEntities[0][0]);
			s.set(menu, "MainMenu", "musicUp", volumeEntities[0][1]);
			s.set(menu, "MainMenu", "musicBar", volumeEntities[0][2]);
			s.set(menu, "MainMenu", "musicValue", volumeEntities[0][3]);
			s.set(menu, "MainMenu", "effectsDown", volumeEntities[1][0]);
			s.set(menu, "MainMenu", "effectsUp", volumeEntities[1][1]);
			s.set(menu, "MainMenu", "effectsBar", volumeEntities[1][2]);
			s.set(menu, "MainMenu", "effectsValue", volumeEntities[1][3]);
			s.set(menu, "MainMenu", "title", title);
			s.set(menu, "MainMenu", "titleCrystal", titleCrystal);
		}
		help.setActive(false);
		settings.setActive(false);
	}

	// Duraklatma
	const Entity pauseMenu = s.fill(canvasEntity, "Duraklatma");
	Entity resumeButton, restartButton, pauseMenuButton, pauseInfo;
	{
		s.image(s.fill(pauseMenu, "Karartma"), Color(0.02f, 0.03f, 0.08f, 0.62f));
		const Entity window = s.at(pauseMenu, "Pencere", center, center, {}, { 640.0f, 610.0f });
		const Entity card = s.panel(window, "Kart", topLeft, topLeft, {}, { 640.0f, 610.0f }, CardColor, 32.0f, true);
		UIText& heading = s.text(s.at(card, "Başlık", topCenter, topCenter, { 0.0f, 40.0f }, { 600.0f, 70.0f }), "DURAKLATILDI", 56.0f, Cream, true);
		heading.outlineWidth = 3.0f;
		heading.outlineColor = Navy;
		pauseInfo = s.at(card, "Durum", topCenter, topCenter, { 0.0f, 118.0f }, { 600.0f, 40.0f });
		s.text(pauseInfo, "", 26.0f, SoftBlue, false).wrap = false;
		resumeButton = s.button(card, "Devam Butonu", "DEVAM ET", topCenter, topCenter, { 0.0f, 188.0f }, { 440.0f, 100.0f }, ButtonStyle::Primary, 42.0f);
		restartButton = s.button(card, "Yeniden Başla Butonu", "YENİDEN BAŞLA", topCenter, topCenter, { 0.0f, 316.0f }, { 440.0f, 92.0f },
			ButtonStyle::Secondary, 34.0f);
		pauseMenuButton = s.button(card, "Ana Menü Butonu", "ANA MENÜ", topCenter, topCenter, { 0.0f, 436.0f }, { 440.0f, 92.0f }, ButtonStyle::Neutral, 34.0f);
		s.script(window, "UIPopIn");
	}
	pauseMenu.setActive(false);

	// Sonuç
	const Entity resultScreen = s.fill(canvasEntity, "Sonuç");
	Entity againButton, resultMenuButton;
	{
		s.image(s.fill(resultScreen, "Karartma"), Color(0.02f, 0.03f, 0.08f, 0.66f));
		const Entity window = s.at(resultScreen, "Pencere", center, center, { 0.0f, 30.0f }, { 760.0f, 740.0f });
		const Entity rays = s.at(window, "Işınlar", topCenter, center, { 0.0f, 30.0f }, { 720.0f, 720.0f });
		s.image(rays, Color(1.0f, 0.86f, 0.42f, 0.3f), "UI/Isinlar.png").raycastTarget = false;
		const Entity card = s.panel(window, "Kart", topLeft, topLeft, { 0.0f, 90.0f }, { 760.0f, 650.0f }, CardColor, 32.0f, true);
		const Entity starRow = s.at(window, "Yıldızlar", topCenter, center, { 0.0f, 70.0f }, { 520.0f, 180.0f });
		std::vector<Entity> stars;
		for (const auto& [x, y, size, angle] : { std::tuple{ -170.0f, 22.0f, 140.0f, -14.0f }, std::tuple{ 0.0f, 0.0f, 184.0f, 0.0f },
			std::tuple{ 170.0f, 22.0f, 140.0f, 14.0f } }) {
			const Entity star = s.at(starRow, "Yıldız", center, center, { x, y }, { size, size });
			s.image(star, Color::white, "UI/YildizBos.png").preserveAspect = true;
			star.getComponent<RectTransform>()->rotation = angle;
			stars.push_back(star);
		}
		const Entity heading = s.at(card, "Başlık", topCenter, topCenter, { 0.0f, 92.0f }, { 700.0f, 80.0f });
		UIText& headingText = s.text(heading, "TEBRİKLER!", 70.0f, Gold, true);
		headingText.outlineWidth = 5.0f;
		headingText.outlineColor = Navy;
		headingText.wrap = false;
		const Entity message = s.at(card, "Mesaj", topCenter, topCenter, { 0.0f, 176.0f }, { 660.0f, 44.0f });
		s.text(message, "", 27.0f, SoftBlue, false);
		const Entity stats = s.at(card, "İstatistikler", topCenter, topCenter, { 0.0f, 238.0f }, { 620.0f, 236.0f });
		s.image(stats, Color(1.0f, 1.0f, 1.0f, 0.06f), {}, 20.0f);
		Entity values[4];
		int statRow = 0;
		for (const char* name : { "Kristal", "Kalan süre", "Can", "Puan" }) {
			const float y = 18.0f + 52.0f * static_cast<float>(statRow);
			const bool score = statRow == 3;
			s.text(s.at(stats, "Ad", topLeft, topLeft, { 30.0f, y }, { 300.0f, 48.0f }), name, score ? 32.0f : 28.0f,
				score ? Gold : Color(0.86f, 0.9f, 1.0f, 0.85f), score, TextAlignment::Left);
			values[statRow] = s.at(stats, "Değer", topRight, topRight, { -30.0f, y }, { 300.0f, 48.0f });
			s.text(values[statRow], "0", score ? 40.0f : 32.0f, score ? Gold : Color::white, true, TextAlignment::Right).wrap = false;
			++statRow;
		}
		againButton = s.button(card, "Tekrar Oyna Butonu", "TEKRAR OYNA", bottomCenter, bottomCenter, { -137.0f, -40.0f }, { 330.0f, 92.0f },
			ButtonStyle::Primary, 36.0f);
		resultMenuButton = s.button(card, "Menü Butonu", "ANA MENÜ", bottomCenter, bottomCenter, { 177.0f, -40.0f }, { 250.0f, 92.0f },
			ButtonStyle::Neutral, 32.0f);
		s.script(window, "UIPopIn");
		if (s.script(resultScreen, "ResultScreen")) {
			s.set(resultScreen, "ResultScreen", "title", heading);
			s.set(resultScreen, "ResultScreen", "subtitle", message);
			s.set(resultScreen, "ResultScreen", "stars", stars);
			s.set(resultScreen, "ResultScreen", "starFull", s.texture("UI/Yildiz.png"));
			s.set(resultScreen, "ResultScreen", "starEmpty", s.texture("UI/YildizBos.png"));
			s.set(resultScreen, "ResultScreen", "rays", rays);
			s.set(resultScreen, "ResultScreen", "crystalsValue", values[0]);
			s.set(resultScreen, "ResultScreen", "timeValue", values[1]);
			s.set(resultScreen, "ResultScreen", "heartsValue", values[2]);
			s.set(resultScreen, "ResultScreen", "scoreValue", values[3]);
			s.set(resultScreen, "ResultScreen", "starSound", s.sound("Sounds/Yildiz.wav"));
			s.set(resultScreen, "ResultScreen", "uiAudio", uiAudio);
		}
	}
	resultScreen.setActive(false);

	// Geliştirici bilgisi (F3) ve perde (en üstte)
	const Entity debugLabel = s.at(canvasEntity, "Geliştirici Bilgisi", topRight, topRight, { -36.0f, 140.0f }, { 600.0f, 130.0f });
	{
		UIText& label = s.text(debugLabel, "", 24.0f, Color(0.75f, 1.0f, 0.75f, 1.0f), false, TextAlignment::Right, TextVerticalAlignment::Top);
		label.outlineWidth = 2.0f;
		label.outlineColor = Color(0.0f, 0.0f, 0.0f, 0.7f);
		debugLabel.setActive(false);
	}
	const Entity fader = s.fill(canvasEntity, "Perde");
	s.image(fader, Color(0.0f, 0.0f, 0.0f, 1.0f)).raycastTarget = false;
	s.script(fader, "ScreenFader");

	// --- Oyun yöneticisi ---
	const Entity game = scene.createEntity("Oyun");
	if (s.script(game, "GameManager")) {
		s.set(game, "GameManager", "crystals", crystals);
		s.set(game, "GameManager", "player", player);
		s.set(game, "GameManager", "cameraRig", camera);
		s.set(game, "GameManager", "spawnPoint", player.getTransform().position);
		s.set(game, "GameManager", "spawnYaw", 180.0f);
		s.set(game, "GameManager", "mainMenu", menu);
		s.set(game, "GameManager", "hud", hud);
		s.set(game, "GameManager", "pauseMenu", pauseMenu);
		s.set(game, "GameManager", "pauseInfo", pauseInfo);
		s.set(game, "GameManager", "resultScreen", resultScreen);
		s.set(game, "GameManager", "fader", fader);
		s.set(game, "GameManager", "playButton", playButton);
		s.set(game, "GameManager", "resumeButton", resumeButton);
		s.set(game, "GameManager", "restartButton", restartButton);
		s.set(game, "GameManager", "pauseMenuButton", pauseMenuButton);
		s.set(game, "GameManager", "againButton", againButton);
		s.set(game, "GameManager", "resultMenuButton", resultMenuButton);
		s.set(game, "GameManager", "music", music);
		s.set(game, "GameManager", "uiAudio", uiAudio);
		s.set(game, "GameManager", "hurtSound", s.sound("Sounds/Hasar.wav"));
		s.set(game, "GameManager", "fallSound", s.sound("Sounds/Dusme.wav"));
		s.set(game, "GameManager", "checkpointSound", s.sound("Sounds/KontrolNoktasi.wav"));
		s.set(game, "GameManager", "winSound", s.sound("Sounds/Kazandin.wav"));
		s.set(game, "GameManager", "loseSound", s.sound("Sounds/Kaybettin.wav"));
		s.set(game, "GameManager", "tickSound", s.sound("Sounds/Tik.wav"));
	}
	if (s.script(game, "DebugOverlay")) {
		s.set(game, "DebugOverlay", "label", debugLabel);
		s.set(game, "DebugOverlay", "player", player);
	}
	return s.errors;
}
