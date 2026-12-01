#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst {
	// Katmanlar (Unity: Layer). Her entity bir katmandadır (0..31; varsayılan 0, "Default"). Adları Proje Ayarları >
	// Katmanlar'da verilir, hangi katmanların birbiriyle çarpıştığı Proje Ayarları > Fizik'te. Sorgular katman maskesi alır:
	//
	//   if (Physics::raycast(origin, Vector3::down, hit, 2.0f, LayerMask::get("Ground"))) { ... }
	//   getEntity().setLayer(LayerMask::nameToLayer("Player"));
	class CATALYST_API LayerMask {
	public:
		static constexpr int Count = 32;
		static constexpr int Default = 0;			// "Default"
		static constexpr int IgnoreRaycast = 1;		// "Ignore Raycast": ışın sorguları varsayılan olarak görmez

		constexpr LayerMask() = default;	// bütün katmanlar
		constexpr explicit LayerMask(uint32_t bits) : m_bits(bits) {}

		static constexpr LayerMask everything() { return LayerMask(0xFFFFFFFFu); }
		static constexpr LayerMask nothing() { return LayerMask(0u); }
		// Işın sorgularının varsayılanı: "Ignore Raycast" dışındaki bütün katmanlar.
		static constexpr LayerMask defaultRaycast() { return LayerMask(~(1u << IgnoreRaycast)); }
		static constexpr LayerMask single(int layer) { return LayerMask(layer >= 0 && layer < Count ? 1u << layer : 0u); }
		// Adlarıyla: LayerMask::get("Player", "Enemy"). Bilinmeyen ad uyarı verir ve atlanır.
		template<typename... Names>
		static LayerMask get(const Names&... names) { return fromNames({ std::string_view(names)... }); }
		static LayerMask fromNames(std::initializer_list<std::string_view> names);

		// Adından katman (yoksa -1) ve katmanın adı (kullanılmıyorsa boş).
		static int nameToLayer(std::string_view name);
		static std::string layerToName(int layer);

		constexpr bool contains(int layer) const { return layer >= 0 && layer < Count && ((m_bits >> layer) & 1u) != 0; }
		constexpr uint32_t getBits() const { return m_bits; }
		constexpr LayerMask operator|(LayerMask other) const { return LayerMask(m_bits | other.m_bits); }
		constexpr LayerMask operator&(LayerMask other) const { return LayerMask(m_bits & other.m_bits); }
		constexpr LayerMask operator~() const { return LayerMask(~m_bits); }
		constexpr bool operator==(const LayerMask&) const = default;
	private:
		uint32_t m_bits = 0xFFFFFFFFu;
	};

	// Bir ışın ya da şekil sorgusunun çarptığı yer.
	struct RaycastHit {
		Entity entity;			// çarpılan nesne
		Vector3 point;			// dünyadaki çarpma noktası
		Vector3 normal;			// yüzeyin oradaki normali (yüzeyden dışarı)
		float distance = 0.0f;	// başlangıçtan uzaklık
	};

	// Behaviour::onCollisionEnter/Stay/Exit'e gelen bilgi. Exit'te nokta ve normal son temastan.
	struct Collision {
		Entity other;				// çarpışılan nesne
		Vector3 point;				// temas noktası (dünyada)
		Vector3 normal;				// temas normali: diğer nesneden bu nesneye doğru
		Vector3 relativeVelocity;	// bu nesnenin diğerine göre hızı (m/sn); çarpmanın şiddeti için boyuna bakın
	};

	// Fizik sorguları (Unity: Physics). Oyun çalışırken, çalışan sahnenin fizik dünyasında; son fizik adımının durumunu
	// görür (bu frame taşınan nesneler bir sonraki adımda yerlerine geçer). Varsayılan olarak tetikleyicilere (isTrigger)
	// çarpmaz; hitTriggers = true ile çarpar. Başlangıç noktası bir collider'ın içindeyse o collider görülmez (Unity gibi).
	//
	//   RaycastHit hit;
	//   if (Physics::raycast(getTransform().position, Vector3::down, hit, 1.1f))
	//       Debug::log("Zemin: {}", hit.entity.getName());
	class CATALYST_API Physics {
	public:
		static constexpr float MaxDistance = 100000.0f;

		// Işın: direction yönünde (boyu önemsiz) en yakın çarpma.
		static bool raycast(const Vector3& origin, const Vector3& direction, RaycastHit& hit, float maxDistance = MaxDistance,
			LayerMask layers = LayerMask::defaultRaycast(), bool hitTriggers = false);
		static bool raycast(const Vector3& origin, const Vector3& direction, float maxDistance = MaxDistance,
			LayerMask layers = LayerMask::defaultRaycast(), bool hitTriggers = false);
		// Işının çarptığı bütün nesneler (her nesne bir kez), yakından uzağa.
		static std::vector<RaycastHit> raycastAll(const Vector3& origin, const Vector3& direction, float maxDistance = MaxDistance,
			LayerMask layers = LayerMask::defaultRaycast(), bool hitTriggers = false);
		// Bir küreyi / kutuyu (size: tam boyut) direction yönünde süpürür; ilk çarpma. Başlangıçta zaten değdiği nesneler sayılmaz.
		static bool sphereCast(const Vector3& origin, float radius, const Vector3& direction, RaycastHit& hit, float maxDistance = MaxDistance,
			LayerMask layers = LayerMask::defaultRaycast(), bool hitTriggers = false);
		static bool boxCast(const Vector3& center, const Vector3& size, const Quaternion& rotation, const Vector3& direction, RaycastHit& hit,
			float maxDistance = MaxDistance, LayerMask layers = LayerMask::defaultRaycast(), bool hitTriggers = false);
		// Bir kürenin / kutunun içine giren ya da değen nesneler (her biri bir kez).
		static std::vector<Entity> overlapSphere(const Vector3& center, float radius, LayerMask layers = LayerMask::everything(),
			bool hitTriggers = false);
		static std::vector<Entity> overlapBox(const Vector3& center, const Vector3& size, const Quaternion& rotation = Quaternion::identity,
			LayerMask layers = LayerMask::everything(), bool hitTriggers = false);

		// Çalışan sahnenin yerçekimi (m/sn²). Başlangıç değeri Proje Ayarları > Fizik'ten.
		static Vector3 getGravity();
		static void setGravity(const Vector3& gravity);
	};
}
