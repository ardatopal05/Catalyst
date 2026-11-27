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

// Input ve olaylar
#include "Core/Input/Input.h"
#include "Core/Input/KeyCodes.h"
#include "Core/Input/MouseCodes.h"
#include "Events/Event.h"
#include "Events/ApplicationEvent.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"

// Platform
#include "Platform/Window.h"

// RHI. Not: oyun kodu Faz 5'ten itibaren RHI'yi görmeyecek (MeshRenderer bileşeni + SceneRenderer);
// şimdilik sandbox motor geliştirme alanı olarak doğrudan kullanıyor.
#include "RHI/GraphicsAPI.h"
#include "RHI/RHITypes.h"
#include "RHI/RHIDevice.h"
#include "RHI/CommandList.h"
#include "Renderer/Mesh.h"
