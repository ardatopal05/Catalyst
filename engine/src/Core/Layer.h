#pragma once
#include "Core/Base.h"
#include "Catalyst/Timestep.h"

#include <string>

namespace Catalyst {
	class Event;

	// Uygulamanın bir katmanı (sandbox test sahnesi, ImGui overlay'i, ileride editör).
	// Güncellemeler alttan üste, olaylar üstten alta akar; bir layer olayı "handled" yaparsa altındakiler onu görmez.
	//
	// Not: Bu, motoru geliştirirken kullanılan bir yapıdır. Oyun kodu Faz 5'ten itibaren Behaviour bileşenleriyle yazılır.
	class CATALYST_API Layer {
	public:
		explicit Layer(std::string name = "Layer") : m_name(std::move(name)) {}
		virtual ~Layer() = default;

		Layer(const Layer&) = delete;
		Layer& operator=(const Layer&) = delete;

		virtual void onAttach() {}
		virtual void onDetach() {}
		virtual void onUpdate(Timestep /*ts*/) {}
		virtual void onImGuiRender() {}
		virtual void onEvent(Event& /*event*/) {}

		const std::string& getName() const { return m_name; }
	private:
		std::string m_name;
	};
}
