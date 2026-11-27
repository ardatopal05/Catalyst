#pragma once
#include "Core/Base.h"
#include "Renderer/GraphicsAPI.h"

#include <memory>

struct GLFWwindow;

namespace Catalyst {
	// Pencere ile grafik API'si arasındaki köprü. Window API'yi bilmez; API'ye özel her şey
	// (pencere hint'leri, context oluşturma, vsync, present) bu sınıfın backend'lerindedir.
	//
	// Sıra: applyWindowHints() -> glfwCreateWindow -> attach(window) -> ... -> pencere yok edilir.
	//
	// Faz 2'de RHI'nin Device/Swapchain'i bu sınıfın yerini alacak.
	class CATALYST_API GraphicsContext {
	public:
		virtual ~GraphicsContext() = default;

		// Pencere oluşturulmadan ÖNCE: API'ye özel GLFW hint'leri (GL sürümü/profili ya da GLFW_NO_API).
		virtual void applyWindowHints() = 0;
		// Pencere oluşturulduktan SONRA: context'i bu pencereye bağlar. Başarısızsa false.
		virtual bool attach(GLFWwindow* window) = 0;
		virtual void setVSync(bool enabled) = 0;
		virtual void swapBuffers() = 0;

		static std::unique_ptr<GraphicsContext> create(GraphicsAPI api);
	};
}
