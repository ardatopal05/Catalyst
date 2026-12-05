#pragma once
#include "Commands/SceneCommands.h"
#include "EditorCamera.h"
#include "Panels/Panel.h"

#include <Catalyst.h>

#include <glm/glm.hpp>
#include <imgui/imgui.h>

#include <optional>
#include <vector>

namespace Catalyst::Editor {
	// Scene görünümü (roadmap 7.3, 7.4): sahne editör kamerasıyla, debug çizimleriyle (ızgara, ışıklar, kameralar,
	// seçimin sınırları). Çizim EditorLayer::onUpdate'te, panel boyutu bir önceki frame'den.
	//   - Tıklayınca seçme: tıklanan piksel kimlik geçişiyle (SceneRenderer::renderEntityIds) çizilir ve birkaç frame
	//     sonra GPU'dan okunur (senkron okuma pipeline'ı durdururdu).
	//   - Gizmo'lar (ImGuizmo): taşı / döndür / ölçekle; bir sürükleme tek undo adımı, çoklu seçimde ortak pivot.
	//   - Sürükle-bırak: model / mesh zemine yerleşir, materyal bırakıldığı nesneye atanır, sahne açılır.
	//   - Arayüz görünümü (2D): ekran canvas'ları oyun görüntüsünün boyutunda; öğe tıklanarak seçilir, sürüklenerek taşınır,
	//     kenar ve köşelerdeki tutamaçlarla boyutlandırılır. Bir arayüz öğesi seçilince kendiliğinden açılır.
	class SceneViewPanel final : public Panel {
	public:
		SceneViewPanel();
		void onImGuiRender(EditorContext& context) override;
		void update(EditorContext& context, float deltaTime);
		void render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList);
		void destroy(RHI::Device& device);

		EditorCamera& getCamera() { return m_camera; }
		bool isHovered() const { return m_hovered; }
		void focusSelection(EditorContext& context);

		// Görünümdeki bir pikselde seçim (material geçerliyse o nesneye materyal atama). Sonuç birkaç frame sonra.
		void requestPick(const ImVec2& pixel, UUID material = UUID::invalid());
		bool isPickPending() const { return m_pick.has_value(); }
		// Dünyadaki bir noktanın görünümdeki pikseli (son çizimin kamerasıyla); görünmüyorsa boş.
		std::optional<ImVec2> worldToPixel(const Vector3& world) const;
		ImVec2 getViewSize() const { return m_size; }
		// Bir asset'i görünümdeki bir piksele bırakır (sürükle-bırak): model/mesh zemine yerleşir (oluşan entity döner),
		// materyal o pikseldeki nesneye atanır, sahne açılır.
		Entity dropAsset(EditorContext& context, UUID asset, const ImVec2& pixel);

		bool isUIMode() const { return m_uiMode; }
		void setUIMode(bool enabled);
		// Arayüz görünümünde: ekran pikseli (oyun görüntüsünde) -> görünümün pikseli ve tersi.
		glm::vec2 uiScreenToView(glm::vec2 screen) const { return m_uiPan + screen * m_uiZoom; }
		glm::vec2 uiViewToScreen(glm::vec2 view) const { return (view - m_uiPan) / m_uiZoom; }
	private:
		struct PickRequest {
			uint32_t x = 0, y = 0;
			bool additive = false;				// Ctrl: seçime ekle/çıkar
			UUID material = UUID::invalid();	// geçerliyse: tıklanan nesneye bu materyal atanır (sürükle-bırak)
			bool issued = false;
			uint64_t frame = 0;
		};
		void addSceneGizmos(EditorContext& context);
		void drawColliders(EditorContext& context, Entity entity);
		// Inspector'da "Collider'ı düzenle" açıkken: yüzlerdeki tutamaçlar, sürükleyince boyut (tek undo adımı).
		void drawColliderHandles(EditorContext& context, const ImVec2& imageMin);
		// Dünyadaki noktanın görünümdeki pikseli; görünümün dışında da (yalnızca kameranın önündeyse).
		std::optional<ImVec2> projectToPixel(const glm::vec3& world) const;
		void drawOverlay(EditorContext& context, const ImVec2& imageMin, const ImVec2& imageSize);
		void drawToolbar(EditorContext& context);
		void handleClicks(EditorContext& context, const ImVec2& imageMin);
		void drawGizmo(EditorContext& context, const ImVec2& imageMin);
		void handleDrop(EditorContext& context, const ImVec2& imageMin);
		void processPick(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList);
		void applyPick(EditorContext& context, uint32_t id, const PickRequest& request);
		glm::mat4 getViewMatrix() const;
		glm::mat4 getProjectionMatrix() const;
		// Görünümdeki bir pikselden çıkan ışının zeminle (y = 0) kesiştiği nokta; yoksa kameranın odak noktası.
		Vector3 groundPoint(const ImVec2& pixel) const;
		// Arayüz görünümü: çerçeve, seçim, tutamaçlar; tıklama, taşıma, boyutlandırma, kaydırma ve yakınlaştırma.
		void drawUIMode(EditorContext& context, const ImVec2& imageMin);
		void fitUIView(glm::vec2 screen);

		RenderTarget m_display, m_idTarget;	// m_display: görünümün son görüntüsü (UNorm)
		RHI::BufferHandle m_readback;
		std::optional<PickRequest> m_pick;
		bool m_clickStarted = false;
		bool m_iconClicked = false;	// bu frame bir ışık/kamera ikonuna tıklandı: seçim okuması başlamaz
		ImVec2 m_clickPosition{ 0.0f, 0.0f };
		bool m_gizmoActive = false;
		std::vector<TransformsCommand::Change> m_gizmoBefore;
		struct ColliderDrag {
			int handle = 0;
			ImVec2 mouseStart{ 0.0f, 0.0f };
			ImVec2 axisPixels{ 0.0f, 0.0f };	// tutamacın ekseninde axisLength birimin ekrandaki karşılığı
			float axisLength = 1.0f;
			std::string before;					// undo için bileşenin ilk hali
			Vector3 size, center;
			float radius = 0.0f, height = 0.0f;
		};
		std::optional<ColliderDrag> m_colliderDrag;
		EditorCamera m_camera;
		glm::mat4 m_viewProjection{ 1.0f };
		ImVec2 m_size{ 0.0f, 0.0f };
		bool m_visible = false, m_hovered = false;
		bool m_showGrid = true, m_showIcons = true;

		struct UIDrag {
			UUID entity;
			int handleX = 0, handleY = 0;		// ikisi 0: taşıma; -1 / 1: sol-üst / sağ-alt kenar
			ImVec2 mouseStart{ 0.0f, 0.0f };
			RectTransform start;
			glm::vec2 startSize{ 0.0f };		// başlangıçtaki gerçek boyut
			glm::mat2 parentToScreen{ 1.0f };	// parent'ın yerel uzayı -> ekran (doğrusal kısım)
			std::string before;
			bool moved = false;
		};
		std::optional<UIDrag> m_uiDrag;
		bool m_uiMode = false;
		bool m_uiFitPending = true;
		float m_uiZoom = 1.0f;
		glm::vec2 m_uiPan{ 0.0f };
		glm::vec2 m_uiScreen{ 0.0f };			// son yerleşimin ekran boyutu
		UUID m_lastSelection = UUID::invalid();
		bool m_uiPanning = false;
	};

	// Game görünümü: sahnenin kendi kamerasından (primary), debug çizimleri olmadan. En-boy oranı seçilebilir.
	class GameViewPanel final : public Panel {
	public:
		GameViewPanel();
		void onImGuiRender(EditorContext& context) override;
		void render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList);
		void destroy(RHI::Device& device);
	private:
		RenderTarget m_display;
		ImVec2 m_size{ 0.0f, 0.0f };
		bool m_visible = false;
		bool m_focused = false;
		int m_aspect = 0;	// 0: serbest
	public:
		// Oyun girdi alıyor mu (Play'de ve bu görünüm odaktayken).
		bool isReceivingInput(const EditorContext& context) const;
	};
}
