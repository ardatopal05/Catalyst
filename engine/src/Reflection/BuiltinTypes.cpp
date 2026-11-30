#include "Reflection/BuiltinTypes.h"
#include "Catalyst/Reflection.h"
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/Light.h"
#include "Catalyst/Scene/MeshRenderer.h"
#include "Catalyst/Scene/Scene.h"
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

	reflect<Environment>("Environment", TypeKind::Struct)
		.field("ambientColor", &Environment::ambientColor)
		.field("ambientIntensity", &Environment::ambientIntensity, { .minimum = 0.0f, .hasMinimum = true });

	reflect<MeshRenderer>("MeshRenderer")
		.field("mesh", &MeshRenderer::mesh)
		.field("materials", &MeshRenderer::materials)
		.field("enabled", &MeshRenderer::enabled);
}
