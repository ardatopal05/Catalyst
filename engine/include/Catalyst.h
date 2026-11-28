#pragma once

// Catalyst'ın istemci (sandbox, ileride editör / player) tarafından include edilen tek başlığı.

// Core
#include "Core/Base.h"
#include "Core/Application.h"
#include "Core/Assert.h"
#include "Core/Layer.h"
#include "Core/Profiler.h"
#include "Core/Time.h"
#include "Core/Timestep.h"
#include "Core/UUID.h"
#include "Core/FileSystem/FileSystem.h"
#include "Log.h"
#include "Math/Transform.h"

// Input ve olaylar
#include "Core/Input/Input.h"
#include "Core/Input/KeyCodes.h"
#include "Core/Input/MouseCodes.h"
#include "Events/Event.h"
#include "Events/ApplicationEvent.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"

// Platform
#include "Platform/ProcessMemory.h"
#include "Platform/Window.h"

// RHI. Not: oyun kodu Faz 5'ten itibaren RHI'yi görmeyecek (MeshRenderer bileşeni + SceneRenderer);
// şimdilik sandbox motor geliştirme alanı olarak doğrudan kullanıyor.
#include "RHI/GraphicsAPI.h"
#include "RHI/RHITypes.h"
#include "RHI/RHIDevice.h"
#include "RHI/CommandList.h"

// Renderer
#include "Renderer/Camera.h"
#include "Renderer/DebugDraw.h"
#include "Renderer/FlyCamera.h"
#include "Renderer/Image.h"
#include "Renderer/Material.h"
#include "Renderer/Mesh.h"
#include "Renderer/Model.h"
#include "Renderer/ModelLoader.h"
#include "Renderer/RenderTarget.h"
#include "Renderer/SceneRenderer.h"
#include "Renderer/TextureLoader.h"

// Debug UI (Dear ImGui)
#include <imgui/imgui.h>
#include "UI/DebugPanels.h"
#include "UI/ImGuiLayer.h"
#include "UI/ImGuiTextures.h"
