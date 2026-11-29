#include "UI/ImGuiLayer.h"
#include "UI/ImGuiRenderer.h"
#include "Core/Application.h"
#include "Core/FileSystem/FileSystem.h"
#include "Catalyst/KeyCodes.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Events/ApplicationEvent.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"
#include "Platform/Window.h"
#include "RHI/RHIDevice.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cfloat>
#include <filesystem>

using namespace Catalyst;

namespace {
	ImGuiKey toImGuiKey(KeyCode key) {
		switch (key) {
		case Key::Space:        return ImGuiKey_Space;
		case Key::Apostrophe:   return ImGuiKey_Apostrophe;
		case Key::Comma:        return ImGuiKey_Comma;
		case Key::Minus:        return ImGuiKey_Minus;
		case Key::Period:       return ImGuiKey_Period;
		case Key::Slash:        return ImGuiKey_Slash;
		case Key::Semicolon:    return ImGuiKey_Semicolon;
		case Key::Equal:        return ImGuiKey_Equal;
		case Key::LeftBracket:  return ImGuiKey_LeftBracket;
		case Key::Backslash:    return ImGuiKey_Backslash;
		case Key::RightBracket: return ImGuiKey_RightBracket;
		case Key::GraveAccent:  return ImGuiKey_GraveAccent;
		case Key::World1:       return ImGuiKey_Oem102;
		case Key::World2:       return ImGuiKey_Oem102;
		case Key::Escape:       return ImGuiKey_Escape;
		case Key::Enter:        return ImGuiKey_Enter;
		case Key::Tab:          return ImGuiKey_Tab;
		case Key::Backspace:    return ImGuiKey_Backspace;
		case Key::Insert:       return ImGuiKey_Insert;
		case Key::Delete:       return ImGuiKey_Delete;
		case Key::Right:        return ImGuiKey_RightArrow;
		case Key::Left:         return ImGuiKey_LeftArrow;
		case Key::Down:         return ImGuiKey_DownArrow;
		case Key::Up:           return ImGuiKey_UpArrow;
		case Key::PageUp:       return ImGuiKey_PageUp;
		case Key::PageDown:     return ImGuiKey_PageDown;
		case Key::Home:         return ImGuiKey_Home;
		case Key::End:          return ImGuiKey_End;
		case Key::CapsLock:     return ImGuiKey_CapsLock;
		case Key::ScrollLock:   return ImGuiKey_ScrollLock;
		case Key::NumLock:      return ImGuiKey_NumLock;
		case Key::PrintScreen:  return ImGuiKey_PrintScreen;
		case Key::Pause:        return ImGuiKey_Pause;
		case Key::KPDecimal:    return ImGuiKey_KeypadDecimal;
		case Key::KPDivide:     return ImGuiKey_KeypadDivide;
		case Key::KPMultiply:   return ImGuiKey_KeypadMultiply;
		case Key::KPSubtract:   return ImGuiKey_KeypadSubtract;
		case Key::KPAdd:        return ImGuiKey_KeypadAdd;
		case Key::KPEnter:      return ImGuiKey_KeypadEnter;
		case Key::KPEqual:      return ImGuiKey_KeypadEqual;
		case Key::LeftShift:    return ImGuiKey_LeftShift;
		case Key::LeftControl:  return ImGuiKey_LeftCtrl;
		case Key::LeftAlt:      return ImGuiKey_LeftAlt;
		case Key::LeftSuper:    return ImGuiKey_LeftSuper;
		case Key::RightShift:   return ImGuiKey_RightShift;
		case Key::RightControl: return ImGuiKey_RightCtrl;
		case Key::RightAlt:     return ImGuiKey_RightAlt;
		case Key::RightSuper:   return ImGuiKey_RightSuper;
		case Key::Menu:         return ImGuiKey_Menu;
		default: break;
		}
		// Sıralı aralıklar
		if (key >= Key::D0 && key <= Key::D9)
			return static_cast<ImGuiKey>(ImGuiKey_0 + (key - Key::D0));
		if (key >= Key::A && key <= Key::Z)
			return static_cast<ImGuiKey>(ImGuiKey_A + (key - Key::A));
		if (key >= Key::F1 && key <= Key::F24)
			return static_cast<ImGuiKey>(ImGuiKey_F1 + (key - Key::F1));
		if (key >= Key::KP0 && key <= Key::KP9)
			return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + (key - Key::KP0));
		return ImGuiKey_None;
	}

	CursorShape toCursorShape(ImGuiMouseCursor cursor) {
		switch (cursor) {
		case ImGuiMouseCursor_TextInput:  return CursorShape::TextInput;
		case ImGuiMouseCursor_ResizeAll:  return CursorShape::ResizeAll;
		case ImGuiMouseCursor_ResizeNS:   return CursorShape::ResizeNS;
		case ImGuiMouseCursor_ResizeEW:   return CursorShape::ResizeEW;
		case ImGuiMouseCursor_ResizeNESW: return CursorShape::ResizeNESW;
		case ImGuiMouseCursor_ResizeNWSE: return CursorShape::ResizeNWSE;
		case ImGuiMouseCursor_Hand:       return CursorShape::Hand;
		case ImGuiMouseCursor_NotAllowed: return CursorShape::NotAllowed;
		default:                          return CursorShape::Arrow;
		}
	}

	void applyStyle() {
		ImGui::StyleColorsDark();
		ImGuiStyle& style = ImGui::GetStyle();
		style.WindowRounding = 4.0f;
		style.FrameRounding = 3.0f;
		style.GrabRounding = 3.0f;
		style.TabRounding = 3.0f;
		style.ScrollbarRounding = 4.0f;
		style.WindowBorderSize = 1.0f;
		style.FramePadding = { 6.0f, 4.0f };
		style.ItemSpacing = { 8.0f, 5.0f };
	}

	// Türkçe karakterleri de içeren bir yazı tipi. Motorla dağıtılan bir yazı tipi Faz 6'da (built-in asset) gelecek;
	// o zamana kadar Windows'un yazı tipi, yoksa ImGui'nin gömülü yazı tipi.
	void loadFonts() {
		ImGuiIO& io = ImGui::GetIO();
		const std::filesystem::path systemFont = "C:/Windows/Fonts/segoeui.ttf";
		std::error_code ec;
		if (std::filesystem::exists(systemFont, ec) && io.Fonts->AddFontFromFileTTF(systemFont.string().c_str(), 17.0f))
			return;
		CATALYST_CORE_WARN("ImGui: sistem yazı tipi bulunamadı, gömülü yazı tipi kullanılıyor (Türkçe karakterler eksik olabilir).");
		io.Fonts->AddFontDefault();
	}
}

ImGuiLayer::ImGuiLayer() : Layer("ImGuiLayer") {}
ImGuiLayer::~ImGuiLayer() = default;

void ImGuiLayer::onAttach() {
	CATALYST_PROFILE_FUNCTION();
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
	io.ConfigWindowsMoveFromTitleBarOnly = true;
	io.BackendPlatformName = "Catalyst";
	io.BackendRendererName = "Catalyst RHI";
	io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors | ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;

	// Pencere düzeni projeyle birlikte saklanır (git'e girmez; editörün varsayılan düzeni Faz 7'de).
	m_iniPath = FileSystem::resolve(Application::get().getSpecification().imguiIniFile).string();
	io.IniFilename = m_iniPath.c_str();

	// Pano: pencere grafik API'si değişince yeniden oluşturulduğu için her çağrıda güncel pencere kullanılır.
	ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
	platform.Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char* {
		static std::string text;
		text = Application::get().getWindow().getClipboardText();
		return text.c_str();
	};
	platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
		Application::get().getWindow().setClipboardText(text ? text : "");
	};

	applyStyle();
	loadFonts();
	m_renderer = std::make_unique<UI::ImGuiRenderer>(Application::get().getGraphicsDevice());
}

void ImGuiLayer::onDetach() {
	// Renderer ImGui'nin texture listesine eriştiği için context'ten önce yıkılır.
	m_renderer.reset();
	ImGui::DestroyContext();
}

void ImGuiLayer::begin(float deltaTime) {
	CATALYST_PROFILE_FUNCTION();
	Window& window = Application::get().getWindow();
	ImGuiIO& io = ImGui::GetIO();

	const float width = static_cast<float>(window.getWidth());
	const float height = static_cast<float>(window.getHeight());
	io.DisplaySize = { width, height };
	if (width > 0.0f && height > 0.0f)
		io.DisplayFramebufferScale = { static_cast<float>(window.getFramebufferWidth()) / width, static_cast<float>(window.getFramebufferHeight()) / height };
	io.DeltaTime = std::max(deltaTime, 1.0e-5f);

	// İmleç kilitliyken (fly kamera) fare ImGui'ye ait değil.
	if (window.getCursorMode() == CursorMode::Locked)
		io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
	updateMouseCursor();

	ImGui::NewFrame();
	m_frameStarted = true;
}

void ImGuiLayer::end(RHI::CommandList& commandList) {
	CATALYST_PROFILE_FUNCTION();
	if (!m_frameStarted)
		return;
	m_frameStarted = false;
	ImGui::Render();
	m_renderer->render(commandList, ImGui::GetDrawData());
}

void ImGuiLayer::updateMouseCursor() {
	Window& window = Application::get().getWindow();
	const ImGuiIO& io = ImGui::GetIO();
	if ((io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) || window.getCursorMode() == CursorMode::Locked)
		return;
	window.setCursorShape(toCursorShape(ImGui::GetMouseCursor()));
}

void ImGuiLayer::onEvent(Event& event) {
	ImGuiIO& io = ImGui::GetIO();
	const bool cursorLocked = Application::get().getWindow().getCursorMode() == CursorMode::Locked;

	switch (event.getEventType()) {
	case EventType::KeyPressed:
	case EventType::KeyReleased: {
		const KeyCode key = static_cast<KeyEvent&>(event).getKeyCode();
		const bool down = event.getEventType() == EventType::KeyPressed;
		switch (key) {
		case Key::LeftControl:  m_leftCtrl = down; break;
		case Key::RightControl: m_rightCtrl = down; break;
		case Key::LeftShift:    m_leftShift = down; break;
		case Key::RightShift:   m_rightShift = down; break;
		case Key::LeftAlt:      m_leftAlt = down; break;
		case Key::RightAlt:     m_rightAlt = down; break;
		case Key::LeftSuper:    m_leftSuper = down; break;
		case Key::RightSuper:   m_rightSuper = down; break;
		default: break;
		}
		io.AddKeyEvent(ImGuiMod_Ctrl, m_leftCtrl || m_rightCtrl);
		io.AddKeyEvent(ImGuiMod_Shift, m_leftShift || m_rightShift);
		io.AddKeyEvent(ImGuiMod_Alt, m_leftAlt || m_rightAlt);
		io.AddKeyEvent(ImGuiMod_Super, m_leftSuper || m_rightSuper);
		if (const ImGuiKey imguiKey = toImGuiKey(key); imguiKey != ImGuiKey_None)
			io.AddKeyEvent(imguiKey, down);
		break;
	}
	case EventType::KeyTyped:
		io.AddInputCharacter(static_cast<KeyTypedEvent&>(event).getCodepoint());
		break;
	case EventType::MouseMoved:
		if (!cursorLocked) {
			const auto& moved = static_cast<MouseMovedEvent&>(event);
			io.AddMousePosEvent(moved.getX(), moved.getY());
		}
		break;
	case EventType::MouseButtonPressed:
	case EventType::MouseButtonReleased: {
		const MouseCode button = static_cast<MouseButtonEvent&>(event).getMouseButton();
		if (button < ImGuiMouseButton_COUNT && !cursorLocked)
			io.AddMouseButtonEvent(button, event.getEventType() == EventType::MouseButtonPressed);
		break;
	}
	case EventType::MouseScrolled:
		if (!cursorLocked) {
			const auto& scrolled = static_cast<MouseScrolledEvent&>(event);
			io.AddMouseWheelEvent(scrolled.getXOffset(), scrolled.getYOffset());
		}
		break;
	case EventType::WindowFocus:
		io.AddFocusEvent(true);
		break;
	case EventType::WindowLostFocus:
		io.AddFocusEvent(false);
		// Alt+Tab'da bırakılan tuşların olayı gelmez.
		m_leftCtrl = m_rightCtrl = m_leftShift = m_rightShift = m_leftAlt = m_rightAlt = m_leftSuper = m_rightSuper = false;
		break;
	default:
		break;
	}

	if (m_blockEvents) {
		if (event.isInCategory(EventCategoryMouse) && io.WantCaptureMouse)
			event.handled = true;
		if (event.isInCategory(EventCategoryKeyboard) && io.WantCaptureKeyboard)
			event.handled = true;
	}
}
