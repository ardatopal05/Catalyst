#pragma once
#include "Renderer/GraphicsContext.h"

namespace Catalyst {
	class OpenGL_Context : public GraphicsContext {
	public:
		// OpenGL 4.6 core; Dist dışında debug context.
		void applyWindowHints() override;
		// Context'i current yapar, GL fonksiyonlarını (GLAD) yükler, debug output'u açar.
		bool attach(GLFWwindow* window) override;
		void setVSync(bool enabled) override;
		void swapBuffers() override;
	private:
		GLFWwindow* m_window = nullptr;
	};
}
