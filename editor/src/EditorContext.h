#pragma once
#include <Catalyst.h>
#include "Commands/CommandHistory.h"
#include "Project/Project.h"
#include "Selection.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace Catalyst::Editor {
	class ThumbnailRenderer;

	// Simulate: yalnızca fizik çalışır (script'ler çalışmaz), sahnenin kopyasında; Stop'ta atılır (roadmap 9.1).
	enum class PlayState : uint8_t { Edit, Play, Paused, Simulate };
	enum class GizmoMode : uint8_t { None, Translate, Rotate, Scale };

	// Editörün paylaşılan durumu (roadmap 7.2). Paneller birbirini tanımaz; seçim, aktif sahne, undo geçmişi ve Play
	// durumu üzerinden konuşur. Değişiklikler yalnızca komutlarla (history) yapılır.
	struct EditorContext {
		Project project;
		AssetManager* assets = nullptr;
		SceneRenderer* renderer = nullptr;
		ThumbnailRenderer* thumbnails = nullptr;	// asset önizlemeleri (Proje paneli, materyal Inspector'ı)

		std::unique_ptr<Scene> editScene;		// düzenlenen sahne (script'ler çalışmaz)
		std::unique_ptr<Scene> runtimeScene;	// Play/Pause'dayken düzenlenen sahnenin kopyası
		UUID sceneAsset = UUID::invalid();		// açık sahnenin dosyası; kaydedilmemiş yeni sahnede geçersiz
		PlayState playState = PlayState::Edit;
		bool stepRequested = false;				// Pause'dayken tek frame ilerlet

		Selection selection;
		CommandHistory history;
		std::string clipboard;					// kopyalanan entity'ler (SceneSerializer::serializeEntities)

		// Viewport araçları (Toolbar ve Scene görünümü paylaşır)
		GizmoMode gizmoMode = GizmoMode::Translate;
		bool gizmoLocal = false;				// false: dünya ekseninde
		bool snap = false;						// Ctrl basılıyken de açık
		float snapTranslate = 0.5f, snapRotate = 15.0f, snapScale = 0.1f;

		// Scene görünümüne "seçili nesneye odaklan" isteği (Hierarchy'de çift tık, F)
		bool focusRequested = false;
		// Collider'ı sahnede tutamaçlarla düzenleme (Inspector'daki "Düzenle"; Unity: Edit Collider): birincil seçimin
		// bu tipteki collider'ı ("BoxCollider"...). Boşsa kapalı; seçim değişince kapanır.
		std::string colliderEdit;
		UUID colliderEditEntity = UUID::invalid();
		// Proje Ayarları'nın açılması istenen sekmesi ("Katmanlar"...); pencere açılınca boşalır.
		std::string projectSettingsTab;
		// Prefab düzenleme modunda düzenlenen prefab (editScene onun içeriği); değilse geçersiz.
		UUID editingPrefab = UUID::invalid();
		// Açılması istenen prefab (Proje'de çift tık, Inspector'da "Aç"); EditorLayer işler.
		UUID requestedPrefab = UUID::invalid();
		// Proje panelinin açık klasörü (mutlak yol): "Prefab oluştur" oraya yazar.
		std::filesystem::path assetFolder;
		// Bir panelin açılmasını istediği sahne (Project'te çift tık, Inspector'da "Aç"); EditorLayer işler.
		UUID requestedScene = UUID::invalid();
		// Bir script'i (line > 0 ise o satırda) tercih edilen düzenleyicide açar (Project'te çift tık, Konsol'daki
		// derleme hatası); EditorLayer bağlar.
		std::function<void(const std::filesystem::path& file, int line, int column)> openScript;
		// Render Grafiği paneli: görünüm adı ("Sahne", "Oyun") -> çıktısında gösterilen ara texture ("SceneDepth"...).
		std::unordered_map<std::string, std::string> debugTextures;
		const char* getDebugTexture(const char* view) const {
			const auto it = debugTextures.find(view);
			return it != debugTextures.end() && !it->second.empty() ? it->second.c_str() : nullptr;
		}

		Scene& getActiveScene() { return runtimeScene ? *runtimeScene : *editScene; }
		bool isPlaying() const { return playState != PlayState::Edit; }
		// Undo'lu düzenleme yalnızca düzenlenen sahnede. Play'de yapılan değişiklikler doğrudan uygulanır ve Stop'ta
		// atılır (Unity'deki gibi).
		bool isEditing() const { return playState == PlayState::Edit; }

		void execute(std::unique_ptr<Command> command) { history.execute(*this, std::move(command)); }

		// Seçili entity'ler (aktif sahnede bulunanlar, seçim sırasıyla).
		std::vector<Entity> getSelectedEntities() {
			std::vector<Entity> result;
			Scene& scene = getActiveScene();
			for (const UUID id : selection.getEntities()) {
				if (const Entity entity = scene.findByID(id))
					result.push_back(entity);
			}
			return result;
		}
		Entity getPrimarySelection() { return getActiveScene().findByID(selection.getPrimary()); }
	};
}
