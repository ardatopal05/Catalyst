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

using namespace Catalyst;

void Reflection::registerBuiltinTypes() {
	reflectEnum<ProjectionType>({ { "Perspective", ProjectionType::Perspective }, { "Orthographic", ProjectionType::Orthographic } });
	reflectEnum<LightType>({ { "Directional", LightType::Directional }, { "Point", LightType::Point }, { "Spot", LightType::Spot } });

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
		.field("backgroundColor", &Camera::backgroundColor);

	reflect<Light>("Light")
		.field("type", &Light::type)
		.field("color", &Light::color)
		.field("intensity", &Light::intensity, { .minimum = 0.0f, .hasMinimum = true })
		.field("range", &Light::range, { .minimum = 0.0f, .hasMinimum = true, .tooltip = "Nokta / spot: ışığın ulaştığı mesafe (birim)" })
		.field("spotAngle", &Light::spotAngle, { .rangeMin = 1.0f, .rangeMax = 179.0f, .hasRange = true, .tooltip = "Spot: koninin tam açısı (derece)" });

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

	reflect<Environment>("Environment", TypeKind::Struct)
		.field("ambientColor", &Environment::ambientColor)
		.field("ambientIntensity", &Environment::ambientIntensity, { .minimum = 0.0f, .hasMinimum = true });

	reflect<MeshRenderer>("MeshRenderer")
		.field("mesh", &MeshRenderer::mesh)
		.field("materials", &MeshRenderer::materials)
		.field("enabled", &MeshRenderer::enabled);

	reflect<SkinnedMeshRenderer>("SkinnedMeshRenderer")
		.field("mesh", &SkinnedMeshRenderer::mesh)
		.field("materials", &SkinnedMeshRenderer::materials)
		.field("bones", &SkinnedMeshRenderer::bones, { .hideInInspector = true, .tooltip = "Mesh'in eklem sırasıyla kemik nesneleri" })
		.field("enabled", &SkinnedMeshRenderer::enabled);

	reflect<Animator>("Animator")
		.field("clips", &Animator::clips, { .tooltip = "Adıyla oynatılabilen klipler (animator->play(\"Walk\")). İlki oyun başında çalar." })
		.field("playOnStart", &Animator::playOnStart, { .tooltip = "Oyun başlayınca (ya da nesne oluşunca / etkinleşince) ilk klibi döngüde oynatır" })
		.field("speed", &Animator::speed, { .rangeMin = -2.0f, .rangeMax = 3.0f, .hasRange = true, .tooltip = "1 normal, 2 iki kat hızlı, 0 durur, negatif geriye" });
}
