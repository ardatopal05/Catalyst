#pragma once
#include "EditorContext.h"

namespace Catalyst::Editor::Actions {
	// Ses dosyasını çalan bir nesne (adı dosyanın adı, AudioSource'u o sesle); undo'lanır. Sahneye / Hiyerarşi'ye bırakınca.
	Entity createAudioSource(EditorContext& context, UUID clip, Entity parent = {});

	enum class CreateKind : uint8_t {
		Empty, Cube, Sphere, Capsule, Plane, Quad, DirectionalLight, PointLight, SpotLight, Camera, AudioSource,
		Canvas, UIPanel, UIImage, UIText, UIButton,	// arayüz: öğeler bir canvas'ın altına (yoksa canvas da oluşturulur)
	};

	// Menülerden ve kısayollardan çağrılan editör işlemleri. Hepsi komutla yapılır (undo'lu); Play'de yapı değişiklikleri
	// (oluştur, sil, taşı) kapalıdır.
	Entity createEntity(EditorContext& context, CreateKind kind, Entity parent = {});
	// Resmi gösteren bir arayüz öğesi (UIImage), ekran canvas'ında bırakılan noktada (ekran pikseli). Canvas yoksa oluşturulur.
	Entity createUIImage(EditorContext& context, UUID texture, Vector2 screenPoint);
	// Yeni sahnenin içeriği (Unity'deki gibi): bir kamera ve bir güneş.
	void populateDefaultScene(Scene& scene);
	// "Oluştur" menüsünün öğeleri (Hierarchy'nin sağ tık menüsü ve ana menü).
	void drawCreateMenuItems(EditorContext& context, Entity parent = {});

	// Prefab'lar (Unity'deki gibi). createPrefab: entity'den (alt ağacıyla) prefab asset'i, Proje panelinin açık klasörüne
	// (folder verilmezse); entity onun örneği olur. Kimliği (başarısızsa geçersiz).
	UUID createPrefab(EditorContext& context, Entity entity, const std::filesystem::path& folder = {});
	// Yeni örnek (undo'lu). position verilirse dünyada oraya konur. Prefab modunda parent verilmezse prefab'ın kökü.
	Entity instantiatePrefab(EditorContext& context, UUID prefab, Entity parent = {}, const Vector3* position = nullptr);
	// Örneğin değişikliklerini prefab'a yazar (bütün örnekler güncellenir) / atar (undo'lu) / bağlantıyı koparır (undo'lu).
	void applyPrefab(EditorContext& context, Entity entity);
	void revertPrefab(EditorContext& context, Entity entity);
	void unpackPrefab(EditorContext& context, Entity entity);
	// Prefab dosyasını yazar; asset hemen yeniden yüklenir.
	bool writePrefabFile(EditorContext& context, UUID prefab, const std::string& text);

	void deleteSelection(EditorContext& context);
	void duplicateSelection(EditorContext& context);
	void copySelection(EditorContext& context);
	void paste(EditorContext& context);
	bool canPaste(const EditorContext& context);
}
