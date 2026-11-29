#pragma once
#include "UI/IconsFontAwesome6.h"

#include <string>

namespace Catalyst {
	class Event;
}

namespace Catalyst::Editor {
	struct EditorContext;

	// Editör paneli (roadmap 7.2): her panel bağımsızdır ve diğer panelleri tanımaz; ortak durum (EditorContext)
	// üzerinden konuşur. Pencere kimliği (dock düzeni dosyası için) sabit; görünen başlık ikonlu ve Türkçe.
	class Panel {
	public:
		Panel(std::string id, const std::string& title, const char* icon)
			: m_id(std::move(id)), m_title(std::string(icon) + "  " + title + "###" + m_id) {}
		virtual ~Panel() = default;
		Panel(const Panel&) = delete;
		Panel& operator=(const Panel&) = delete;

		virtual void onImGuiRender(EditorContext& context) = 0;
		virtual void onEvent(EditorContext& /*context*/, Event& /*event*/) {}

		// Dock düzeninde kullanılan sabit pencere kimliği ("Hierarchy").
		const std::string& getId() const { return m_id; }
		// ImGui::Begin'e verilen başlık ("<ikon>  Hiyerarşi###Hierarchy").
		const char* getTitle() const { return m_title.c_str(); }

		bool open = true;
	private:
		std::string m_id;
		std::string m_title;
	};
}
