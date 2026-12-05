#include "Reflection/BuiltinTypes.h"
#include "Catalyst/Reflection.h"
#include "Catalyst/Scene/Animator.h"
#include "Catalyst/Scene/AudioSource.h"
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/Colliders.h"
#include "Catalyst/Scene/Light.h"
#include "Catalyst/Scene/MeshRenderer.h"
#include "Catalyst/Scene/RigidBody.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Scene/SkinnedMeshRenderer.h"
#include "Catalyst/Scene/Transform.h"
#include "Catalyst/Scene/UI.h"
#include "Serialization/SceneSerializer.h"

#include <yaml-cpp/yaml.h>

using namespace Catalyst;

void Reflection::registerBuiltinTypes() {
	reflectEnum<ProjectionType>({ { "Perspective", ProjectionType::Perspective }, { "Orthographic", ProjectionType::Orthographic } });
	reflectEnum<LightType>({ { "Directional", LightType::Directional }, { "Point", LightType::Point }, { "Spot", LightType::Spot } });
	reflectEnum<ShadowResolution>({ { "Low", ShadowResolution::Low }, { "Medium", ShadowResolution::Medium }, { "High", ShadowResolution::High } });

	reflect<Transform>("Transform")
		.field("position", &Transform::position)
		.field("rotation", &Transform::rotation)
		.field("scale", &Transform::scale);

	reflect<Camera>("Camera")
		.field("projection", &Camera::projection)
		.field("fieldOfView", &Camera::fieldOfView, { .rangeMin = 1.0f, .rangeMax = 179.0f, .hasRange = true, .tooltip = "Dikey görüş açısı (derece)" })
		.field("orthographicSize", &Camera::orthographicSize, { .minimum = 0.01f, .hasMinimum = true, .tooltip = "Görünen yüksekliğin yarısı (birim)" })
		.field("nearClip", &Camera::nearClip, { .minimum = 0.01f, .hasMinimum = true, .tooltip = "Bundan yakını çizilmez (birim)" })
		.field("farClip", &Camera::farClip, { .minimum = 0.02f, .hasMinimum = true, .tooltip = "Bundan uzağı çizilmez (birim)" })
		.field("primary", &Camera::primary, { .tooltip = "Oyun görüntüsünü bu kamera çizer" })
		.field("backgroundColor", &Camera::backgroundColor, { .tooltip = "Arka planın rengi (Işıklandırma panelinde gökyüzü Renk iken)" });

	reflect<Light>("Light")
		.field("type", &Light::type)
		.field("color", &Light::color)
		.field("intensity", &Light::intensity, { .minimum = 0.0f, .hasMinimum = true })
		.field("range", &Light::range, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Nokta / spot: ışığın ulaştığı mesafe (birim)" })
		.field("spotAngle", &Light::spotAngle, { .rangeMin = 1.0f, .rangeMax = 179.0f, .hasRange = true, .tooltip = "Spot: koninin tam açısı (derece)" })
		.field("shadows", &Light::shadows, { .tooltip = "Işığın önündeki nesneler gölge düşürür" })
		.field("shadowResolution", &Light::shadowResolution, { .tooltip = "Gölgenin keskinliği: yüksek daha ince ayrıntı, daha fazla GPU süresi ve belleği" })
		.field("shadowStrength", &Light::shadowStrength, { .rangeMin = 0.0f, .rangeMax = 1.0f, .hasRange = true, .tooltip = "0: gölge yok, 1: tam gölge" })
		.field("shadowDistance", &Light::shadowDistance, { .minimum = 1.0f, .hasMinimum = true, .tooltip = "Directional: kameradan bu uzaklığa kadar gölge (birim). Küçük değer daha keskin gölge verir" })
		.field("shadowBias", &Light::shadowBias, { .rangeMin = 0.0f, .rangeMax = 10.0f, .hasRange = true,
			.tooltip = "Yüzeylerde çizgili lekeler varsa artırın; gölge nesneden kopuk görünüyorsa azaltın (1: otomatik)" })
		.field("shadowNormalBias", &Light::shadowNormalBias, { .rangeMin = 0.0f, .rangeMax = 10.0f, .hasRange = true,
			.tooltip = "Eğik yüzeylerdeki lekelere karşı; çok büyükse ince nesnelerin gölgesi incelir (1: otomatik)" });

	// Fizik (roadmap 9.1)
	reflectEnum<BodyType>({ { "Static", BodyType::Static }, { "Kinematic", BodyType::Kinematic }, { "Dynamic", BodyType::Dynamic } });
	reflect<RigidBody>("RigidBody")
		.field("type", &RigidBody::type, { .tooltip = "Static: hareket etmez. Kinematic: script hareket ettirir, diğerlerini iter. Dynamic: fizik hareket ettirir." })
		.field("mass", &RigidBody::mass, { .minimum = 0.001f, .hasMinimum = true, .tooltip = "Kütle (kg)" })
		.field("friction", &RigidBody::friction, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Sürtünme: 0 buz, 1 lastik" })
		.field("bounciness", &RigidBody::bounciness, { .rangeMin = 0.0f, .rangeMax = 1.0f, .hasRange = true, .tooltip = "Sekme: 0 sekmez, 1 enerji kaybetmez" })
		.field("linearDamping", &RigidBody::linearDamping, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Hareketin yavaşlaması (hava direnci gibi)" })
		.field("angularDamping", &RigidBody::angularDamping, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Dönmenin yavaşlaması" })
		.field("useGravity", &RigidBody::useGravity)
		.field("freezeRotationX", &RigidBody::freezeRotationX, { .tooltip = "X ekseni etrafında dönmesin" })
		.field("freezeRotationY", &RigidBody::freezeRotationY, { .tooltip = "Y ekseni etrafında dönmesin" })
		.field("freezeRotationZ", &RigidBody::freezeRotationZ, { .tooltip = "Z ekseni etrafında dönmesin" });
	reflect<BoxCollider>("BoxCollider")
		.field("size", &BoxCollider::size, { .tooltip = "Kenar uzunlukları (ölçekle çarpılır)" })
		.field("center", &BoxCollider::center, { .tooltip = "Nesnenin merkezine göre kaydırma" })
		.field("isTrigger", &BoxCollider::isTrigger, { .tooltip = "Çarpışmaz, yalnızca içine girildiğini bildirir" });
	reflect<SphereCollider>("SphereCollider")
		.field("radius", &SphereCollider::radius, { .minimum = 0.001f, .hasMinimum = true })
		.field("center", &SphereCollider::center)
		.field("isTrigger", &SphereCollider::isTrigger, { .tooltip = "Çarpışmaz, yalnızca içine girildiğini bildirir" });
	reflect<CapsuleCollider>("CapsuleCollider")
		.field("radius", &CapsuleCollider::radius, { .minimum = 0.001f, .hasMinimum = true })
		.field("height", &CapsuleCollider::height, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Uçlar dahil toplam boy (Y ekseni)" })
		.field("center", &CapsuleCollider::center)
		.field("isTrigger", &CapsuleCollider::isTrigger, { .tooltip = "Çarpışmaz, yalnızca içine girildiğini bildirir" });
	reflect<MeshCollider>("MeshCollider")
		.field("mesh", &MeshCollider::mesh, { .tooltip = "Boşsa nesnenin MeshRenderer'ındaki mesh" })
		.field("convex", &MeshCollider::convex, { .tooltip = "Mesh'i saran dışbükey şekil: Dynamic RigidBody ile gerekir, daha hızlı" })
		.field("isTrigger", &MeshCollider::isTrigger, { .tooltip = "Çarpışmaz, yalnızca içine girildiğini bildirir" });

	reflectEnum<AudioGroup>({ { "Master", AudioGroup::Master }, { "Music", AudioGroup::Music }, { "Effects", AudioGroup::Effects } });
	reflectEnum<AudioRolloff>({ { "Logarithmic", AudioRolloff::Logarithmic }, { "Linear", AudioRolloff::Linear } });
	reflect<AudioSource>("AudioSource")
		.field("clip", &AudioSource::clip, { .tooltip = "Çalınan ses dosyası" })
		.field("group", &AudioSource::group, { .tooltip = "Ses grubu: Music ya da Effects (seviyeleri Proje Ayarları > Ses'te ve Audio::setVolume ile)" })
		.field("volume", &AudioSource::volume, { .rangeMin = 0.0f, .rangeMax = 1.0f, .hasRange = true })
		.field("pitch", &AudioSource::pitch, { .rangeMin = 0.1f, .rangeMax = 3.0f, .hasRange = true,
			.tooltip = "Çalma hızı: 2 bir oktav ince ve iki kat hızlı, 0.5 bir oktav kalın" })
		.field("pan", &AudioSource::pan, { .rangeMin = -1.0f, .rangeMax = 1.0f, .hasRange = true, .tooltip = "-1 sol, 1 sağ" })
		.field("loop", &AudioSource::loop, { .tooltip = "Bitince baştan çalar" })
		.field("playOnStart", &AudioSource::playOnStart, { .tooltip = "Oyun başlayınca (ya da nesne oluşunca / etkinleşince) çalar" })
		.field("spatial", &AudioSource::spatial, { .tooltip = "3D ses: nesnenin konumundan gelir, uzaklaştıkça azalır. Müzik ve arayüz seslerinde kapalı." })
		.field("minDistance", &AudioSource::minDistance, { .minimum = 0.01f, .hasMinimum = true, .tooltip = "3D: bu mesafeye kadar tam ses (birim)" })
		.field("maxDistance", &AudioSource::maxDistance, { .minimum = 0.01f, .hasMinimum = true, .tooltip = "3D: azalmanın bittiği mesafe (birim)" })
		.field("rolloff", &AudioSource::rolloff, { .tooltip = "Logarithmic: gerçekçi azalma. Linear: maxDistance'ta sessiz." });
	reflect<AudioListener>("AudioListener");

	reflectEnum<ExposureMode>({ { "Automatic", ExposureMode::Automatic }, { "Fixed", ExposureMode::Fixed } });
	reflectEnum<ToneMapping>({ { "AgX", ToneMapping::AgX }, { "ACES", ToneMapping::ACES }, { "None", ToneMapping::None } });
	reflectEnum<SkyMode>({ { "Color", SkyMode::Color }, { "Atmosphere", SkyMode::Atmosphere }, { "Texture", SkyMode::Texture } });
	// Sürüm 2: gökyüzü. Önceki sahneler tek renkli arka planla kalır (görünüşleri değişmesin).
	reflect<Environment>("Environment", TypeKind::Struct, 2)
		.field("sky", &Environment::sky)
		.field("skyTexture", &Environment::skyTexture)
		.field("skyRotation", &Environment::skyRotation, { .rangeMin = -180.0f, .rangeMax = 180.0f, .hasRange = true })
		.field("skyIntensity", &Environment::skyIntensity, { .minimum = 0.0f, .hasMinimum = true })
		.field("atmosphereHaze", &Environment::atmosphereHaze, { .rangeMin = 0.0f, .rangeMax = 10.0f, .hasRange = true })
		.field("sunSize", &Environment::sunSize, { .rangeMin = 0.1f, .rangeMax = 10.0f, .hasRange = true })
		.field("aerialPerspective", &Environment::aerialPerspective, { .rangeMin = 0.0f, .rangeMax = 1000.0f, .hasRange = true })
		.field("fog", &Environment::fog)
		.field("fogDensity", &Environment::fogDensity, { .rangeMin = 0.0f, .rangeMax = 10.0f, .hasRange = true })
		.field("fogHeight", &Environment::fogHeight)
		.field("fogFalloff", &Environment::fogFalloff, { .minimum = 0.01f, .hasMinimum = true })
		.field("fogColor", &Environment::fogColor)
		.field("fogSunGlow", &Environment::fogSunGlow, { .rangeMin = 0.0f, .rangeMax = 0.95f, .hasRange = true })
		.field("fogLightShafts", &Environment::fogLightShafts)
		.field("ambientColor", &Environment::ambientColor)
		.field("ambientIntensity", &Environment::ambientIntensity, { .minimum = 0.0f, .hasMinimum = true })
		.field("exposureMode", &Environment::exposureMode)
		.field("exposure", &Environment::exposure, { .rangeMin = -10.0f, .rangeMax = 10.0f, .hasRange = true })
		.field("autoExposureMin", &Environment::autoExposureMin, { .rangeMin = -10.0f, .rangeMax = 0.0f, .hasRange = true })
		.field("autoExposureMax", &Environment::autoExposureMax, { .rangeMin = 0.0f, .rangeMax = 10.0f, .hasRange = true })
		.field("brightAdaptationSpeed", &Environment::brightAdaptationSpeed, { .minimum = 0.0f, .hasMinimum = true })
		.field("darkAdaptationSpeed", &Environment::darkAdaptationSpeed, { .minimum = 0.0f, .hasMinimum = true })
		.field("toneMapping", &Environment::toneMapping);
	SceneSerializer::registerMigration("Environment", [](YAML::Node& data, uint32_t fromVersion) {
		if (fromVersion == 1 && !data["sky"])
			data["sky"] = "Color";
	});

	reflect<MeshRenderer>("MeshRenderer")
		.field("mesh", &MeshRenderer::mesh)
		.field("materials", &MeshRenderer::materials)
		.field("enabled", &MeshRenderer::enabled)
		.field("castShadows", &MeshRenderer::castShadows, { .tooltip = "Işıkların önündeyse gölge düşürür" });

	reflect<SkinnedMeshRenderer>("SkinnedMeshRenderer")
		.field("mesh", &SkinnedMeshRenderer::mesh)
		.field("materials", &SkinnedMeshRenderer::materials)
		.field("bones", &SkinnedMeshRenderer::bones, { .hideInInspector = true, .tooltip = "Mesh'in eklem sırasıyla kemik nesneleri" })
		.field("enabled", &SkinnedMeshRenderer::enabled)
		.field("castShadows", &SkinnedMeshRenderer::castShadows, { .tooltip = "Işıkların önündeyse gölge düşürür" });

	reflect<Animator>("Animator")
		.field("clips", &Animator::clips, { .tooltip = "Adıyla oynatılabilen klipler (animator->play(\"Walk\")). İlki oyun başında çalar." })
		.field("playOnStart", &Animator::playOnStart, { .tooltip = "Oyun başlayınca (ya da nesne oluşunca / etkinleşince) ilk klibi döngüde oynatır" })
		.field("speed", &Animator::speed, { .rangeMin = -2.0f, .rangeMax = 3.0f, .hasRange = true, .tooltip = "1 normal, 2 iki kat hızlı, 0 durur, negatif geriye" });

	// Oyun arayüzü
	reflectEnum<CanvasRenderMode>({ { "ScreenSpace", CanvasRenderMode::ScreenSpace }, { "WorldSpace", CanvasRenderMode::WorldSpace } });
	reflectEnum<CanvasScaleMode>({ { "ScaleWithScreenSize", CanvasScaleMode::ScaleWithScreenSize }, { "ConstantPixelSize", CanvasScaleMode::ConstantPixelSize } });
	reflectEnum<TextAlignment>({ { "Left", TextAlignment::Left }, { "Center", TextAlignment::Center }, { "Right", TextAlignment::Right } });
	reflectEnum<TextVerticalAlignment>({ { "Top", TextVerticalAlignment::Top }, { "Middle", TextVerticalAlignment::Middle }, { "Bottom", TextVerticalAlignment::Bottom } });

	reflect<Canvas>("Canvas")
		.field("renderMode", &Canvas::renderMode, { .tooltip = "ScreenSpace: ekranın üstünde. WorldSpace: sahnede, nesnenin konumunda bir yüzey." })
		.field("scaleMode", &Canvas::scaleMode, { .tooltip = "ScaleWithScreenSize: ekranla birlikte ölçeklenir. ConstantPixelSize: sabit piksel boyutu." })
		.field("referenceResolution", &Canvas::referenceResolution, { .tooltip = "Arayüzün tasarlandığı ekran boyutu (piksel)" })
		.field("matchWidthOrHeight", &Canvas::matchWidthOrHeight, { .rangeMin = 0.0f, .rangeMax = 1.0f, .hasRange = true,
			.tooltip = "0: genişliğe uyar, 1: yüksekliğe uyar" })
		.field("scaleFactor", &Canvas::scaleFactor, { .minimum = 0.01f, .hasMinimum = true, .tooltip = "ConstantPixelSize: bir UI pikseli kaç ekran pikseli" })
		.field("sortOrder", &Canvas::sortOrder, { .tooltip = "Büyük olan üstte çizilir ve tıklamayı önce alır" })
		.field("pixelsPerUnit", &Canvas::pixelsPerUnit, { .minimum = 0.01f, .hasMinimum = true, .tooltip = "WorldSpace: bir dünya birimi kaç UI pikseli" });
	reflect<RectTransform>("RectTransform")
		.field("anchorMin", &RectTransform::anchorMin, { .tooltip = "Parent'ın hangi noktasına yapışık: (0, 0) sol üst, (1, 1) sağ alt" })
		.field("anchorMax", &RectTransform::anchorMax, { .tooltip = "anchorMin'den farklıysa öğe o eksende parent'la birlikte esner" })
		.field("pivot", &RectTransform::pivot, { .tooltip = "Öğenin dayanak noktası (0..1): konum, döndürme ve ölçek buna göre" })
		.field("position", &RectTransform::position, { .tooltip = "Pivot'un anchor noktasından uzaklığı (UI pikseli, +Y aşağı)" })
		.field("size", &RectTransform::size, { .tooltip = "Boyut (UI pikseli). Esneyen eksende esneyen alana eklenir: 0 tam kaplar, -20 kenarlardan 10'ar boşluk." })
		.field("rotation", &RectTransform::rotation, { .tooltip = "Derece, saat yönünde" })
		.field("scale", &RectTransform::scale);
	reflect<UIImage>("UIImage")
		.field("color", &UIImage::color)
		.field("texture", &UIImage::texture, { .tooltip = "Boşsa düz renk" })
		.field("preserveAspect", &UIImage::preserveAspect, { .tooltip = "Resim oranı bozulmadan sığdırılır" })
		.field("cornerRadius", &UIImage::cornerRadius, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Yuvarlak köşeler (UI pikseli)" })
		.field("fillAmount", &UIImage::fillAmount, { .rangeMin = 0.0f, .rangeMax = 1.0f, .hasRange = true, .tooltip = "Soldan sağa ne kadarı çizilir (can barı)" })
		.field("raycastTarget", &UIImage::raycastTarget, { .tooltip = "Fareyi yakalar: arkasındaki butonlara tıklanmaz" });
	reflect<UIText>("UIText")
		.field("text", &UIText::text, { .multiline = true })
		.field("font", &UIText::font, { .tooltip = "Boşsa hazır yazı tipi (Inter)" })
		.field("fontSize", &UIText::fontSize, { .minimum = 1.0f, .hasMinimum = true, .tooltip = "UI pikseli" })
		.field("color", &UIText::color)
		.field("alignment", &UIText::alignment)
		.field("verticalAlignment", &UIText::verticalAlignment)
		.field("wrap", &UIText::wrap, { .tooltip = "Genişliğe sığmayan satırlar alta kayar" })
		.field("lineSpacing", &UIText::lineSpacing, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Satır aralığı çarpanı" })
		.field("outlineWidth", &UIText::outlineWidth, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Dış çizgi kalınlığı (UI pikseli; en fazla yazı boyunun ~%8'i)" })
		.field("outlineColor", &UIText::outlineColor)
		.field("raycastTarget", &UIText::raycastTarget, { .tooltip = "Fareyi yakalar" });
	reflect<UIButton>("UIButton")
		.field("interactable", &UIButton::interactable, { .tooltip = "Kapalıysa tıklanmaz ve disabledColor ile çizilir" })
		.field("normalColor", &UIButton::normalColor, { .tooltip = "Bu renkler aynı nesnedeki UIImage'ın rengiyle çarpılır" })
		.field("hoverColor", &UIButton::hoverColor, { .tooltip = "Fare üstünde ya da klavye / gamepad ile seçili" })
		.field("pressedColor", &UIButton::pressedColor)
		.field("disabledColor", &UIButton::disabledColor);
}
