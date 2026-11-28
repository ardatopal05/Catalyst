#pragma once
#include "Core/Base.h"
#include "Core/Layer.h"

#include <memory>
#include <string>

namespace Catalyst {
	namespace RHI { class CommandList; }

	namespace UI { class ImGuiRenderer; }

	// Dear ImGui'nin motor entegrasyonu (roadmap 3.1). Application kurar ve en üste overlay olarak ekler;
	// kullanıcı layer'ları ImGui'yi onImGuiRender (ya da onUpdate) içinde doğrudan kullanır.
	//
	// Platform tarafı GLFW'ye değil motorun olaylarına ve Window'a bağlıdır: pencere grafik API'si değişince
	// yeniden oluşturulsa da ImGui etkilenmez. Çizim RHI üzerinden yapılır (UI::ImGuiRenderer).
	class CATALYST_API ImGuiLayer final : public Layer {
	public:
		ImGuiLayer();
		~ImGuiLayer() override;

		void onAttach() override;
		void onDetach() override;
		void onEvent(Event& event) override;

		// Application çağırır: frame başında (layer güncellemelerinden önce) ve sonunda (swapchain'e çizim).
		void begin(float deltaTime);
		void end(RHI::CommandList& commandList);

		// ImGui fareyi/klavyeyi kullanırken (bir pencerenin üstündeyken, metin kutusuna yazarken) olaylar alttaki
		// layer'lara iletilmez. Not: Input sorguları (Input::isKeyHeld) olaylardan bağımsızdır; oyun/sahne görünümü
		// ImGui::GetIO().WantCaptureKeyboard ya da kendi panelinin odağına bakmalı (Faz 7: input bağlamları).
		void setBlockEvents(bool block) { m_blockEvents = block; }
	private:
		void updateMouseCursor();

		std::unique_ptr<UI::ImGuiRenderer> m_renderer;
		std::string m_iniPath;
		bool m_blockEvents = true;
		bool m_frameStarted = false;
		bool m_leftCtrl = false, m_rightCtrl = false, m_leftShift = false, m_rightShift = false;
		bool m_leftAlt = false, m_rightAlt = false, m_leftSuper = false, m_rightSuper = false;
	};
}
