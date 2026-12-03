#pragma once

// Motoru çalıştıran uygulamaların (editör, oyun) include ettiği başlık: kullanıcı API'si + motorun iç sistemleri. Oyun kodu (Behaviour'lar) bunu değil yalnızca <Catalyst/Script.h>'ı include eder.

// Kullanıcı API'si (matematik, sahne, bileşenler, Time, Input, Debug)
#include "Catalyst/Script.h"

// Core
#include "Core/Base.h"
#include "Core/Application.h"
#include "Core/Assert.h"
#include "Core/Layer.h"
#include "Core/Profiler.h"
#include "Core/Time.h"
#include "Core/FileSystem/FileSystem.h"
#include "Log.h"
#include "Math/MathInterop.h"

// Input ve olaylar
#include "Core/Input/InputState.h"
#include "Events/Event.h"
#include "Events/ApplicationEvent.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"

// Platform
#include "Platform/ProcessMemory.h"
#include "Platform/Window.h"

// RHI (oyun kodu görmez: MeshRenderer bileşeni + SceneRenderer; sandbox motor geliştirme alanı olarak kullanıyor)
#include "RHI/GraphicsAPI.h"
#include "RHI/RHITypes.h"
#include "RHI/RHIDevice.h"
#include "RHI/CommandList.h"

// Asset'ler, reflection ve serialization
#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/EditorAssetManager.h"
#include "Asset/MaterialFile.h"
#include "Catalyst/Reflection.h"
#include "Core/JobSystem.h"
#include "Platform/FileWatcher.h"
#include "Serialization/SceneSerializer.h"

// Sahne (çalıştırma: Edit / Play, kopyalama; bileşen kayıt defteri)
#include "Scene/ComponentRegistry.h"
#include "Scene/SceneHost.h"

// Renderer
#include "Renderer/DebugDraw.h"
#include "Renderer/FlyCamera.h"
#include "Renderer/Image.h"
#include "Renderer/GpuMaterial.h"
#include "Renderer/GpuMesh.h"
#include "Renderer/ModelLoader.h"
#include "Renderer/RenderTarget.h"
#include "Renderer/RenderView.h"
#include "Renderer/SceneRenderer.h"
#include "Renderer/TextureLoader.h"
#include "GameUI/UIRenderer.h"
#include "GameUI/UISystem.h"

// Debug UI (Dear ImGui)
#include <imgui/imgui.h>
#include "UI/DebugPanels.h"
#include "UI/ImGuiLayer.h"
#include "UI/ImGuiTextures.h"
