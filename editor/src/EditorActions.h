#pragma once
#include "EditorContext.h"

namespace Catalyst::Editor::Actions {
	enum class CreateKind : uint8_t { Empty, Cube, Sphere, Capsule, Plane, Quad, DirectionalLight, PointLight, SpotLight, Camera };

	// Menülerden ve kısayollardan çağrılan editör işlemleri. Hepsi komutla yapılır (undo'lu); Play'de yapı değişiklikleri
	// (oluştur, sil, taşı) kapalıdır.
	Entity createEntity(EditorContext& context, CreateKind kind, Entity parent = {});
	// Yeni sahnenin içeriği (Unity'deki gibi): bir kamera ve bir güneş.
	void populateDefaultScene(Scene& scene);
	// "Oluştur" menüsünün öğeleri (Hierarchy'nin sağ tık menüsü ve ana menü).
	void drawCreateMenuItems(EditorContext& context, Entity parent = {});

	void deleteSelection(EditorContext& context);
	void duplicateSelection(EditorContext& context);
	void copySelection(EditorContext& context);
	void paste(EditorContext& context);
	bool canPaste(const EditorContext& context);
}
