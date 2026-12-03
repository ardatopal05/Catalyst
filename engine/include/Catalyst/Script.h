#pragma once

// Oyun kodunun (Behaviour'ların) include ettiği tek başlık:
//
//   #include <Catalyst/Script.h>
//   using namespace Catalyst;
//
//   class Rotator : public Behaviour {
//   public:
//       float speed = 90.0f;   // derece/saniye
//       void onUpdate(Timestep ts) override { getTransform().rotate(Vector3::up, speed * ts); }
//   };
//
// Buradaki her tip motorundur; grafik API'si, matematik ya da ECS kütüphanesi bilmek gerekmez.
// Koordinatlar: +X sağ, +Y yukarı, -Z ileri. Açılar derece (Mathf::sin/cos gibi trigonometri radyan). Renkler 0..1.

// Matematik
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Mathf.h"
#include "Catalyst/Math/Matrix4.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector2.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Math/Vector4.h"

// Zamana bağlı değerler (AnimationCurve)
#include "Catalyst/AnimationCurve.h"

// Asset'ler (Mesh, Material, Texture, Font...) ve script alanlarının özellikleri (CATALYST_RANGE...)
#include "Catalyst/Asset.h"
#include "Catalyst/ScriptAttributes.h"

// Fizik sorguları ve katmanlar (Physics::raycast, LayerMask, Collision)
#include "Catalyst/Physics.h"

// Ses grupları ve Audio::playClipAtPoint
#include "Catalyst/Audio.h"

// Sahne ve bileşenler
#include "Catalyst/Scene/Animator.h"
#include "Catalyst/Scene/AudioSource.h"
#include "Catalyst/Scene/Behaviour.h"
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/Colliders.h"
#include "Catalyst/Scene/Entity.h"
#include "Catalyst/Scene/Light.h"
#include "Catalyst/Scene/MeshRenderer.h"
#include "Catalyst/Scene/RigidBody.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Scene/SkinnedMeshRenderer.h"
#include "Catalyst/Scene/Transform.h"
#include "Catalyst/Scene/UI.h"

// Zaman, girdi, ekran boyutu, log ve debug çizimi
#include "Catalyst/Debug.h"
#include "Catalyst/Input.h"
#include "Catalyst/KeyCodes.h"
#include "Catalyst/MouseCodes.h"
#include "Catalyst/Screen.h"
#include "Catalyst/Time.h"
#include "Catalyst/Timestep.h"
#include "Catalyst/UUID.h"
