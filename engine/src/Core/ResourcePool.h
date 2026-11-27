#pragma once
#include "Core/Handle.h"
#include <vector>
#include <memory>
#include <cstdint>

namespace Catalyst {
	// Handle ile erişilen kaynak havuzu. Silinen kaynağın slot'u yeniden kullanılır ve generation artar;
	// eski (stale) handle'lar yeni kaynağa erişemez.
	template<typename T>
	class ResourcePool {
	public:
		using HandleType = Handle<T>;

		HandleType add(std::unique_ptr<T> resource) {
			if (!m_freeSlots.empty()) {
				uint32_t index = m_freeSlots.back();
				m_freeSlots.pop_back();
				m_slots[index].resource = std::move(resource);
				m_slots[index].occupied = true;
				return HandleType{ index, m_slots[index].generation };
			}
			m_slots.push_back(Slot{ std::move(resource), 0, true });
			return HandleType{ static_cast<uint32_t>(m_slots.size() - 1), 0 };
		}

		// Bütün kaynakları yok eder. Var olan handle'lar geçersiz kalır (slot'lar da silindiği için).
		void clear() {
			m_slots.clear();
			m_freeSlots.clear();
		}

		size_t size() const { return m_slots.size() - m_freeSlots.size(); }

		void remove(HandleType handle) {
			take(handle);
		}

		// Kaynağı havuzdan çıkarır ve sahipliğini döner (ör. ertelenmiş silme kuyruğuna koymak için).
		// Handle bu andan itibaren geçersizdir. Geçersiz handle için nullptr.
		std::unique_ptr<T> take(HandleType handle) {
			if (!isValid(handle)) return nullptr;
			Slot& slot = m_slots[handle.index];
			std::unique_ptr<T> owned = std::move(slot.resource);
			slot.occupied = false;
			slot.generation++;
			m_freeSlots.push_back(handle.index);
			return owned;
		}

		T* resolve(HandleType handle) const {
			if (!isValid(handle)) return nullptr;
			return m_slots[handle.index].resource.get();
		}

		bool isValid(HandleType handle) const {
			return handle.isValid()
				&& handle.index < m_slots.size()
				&& m_slots[handle.index].occupied
				&& m_slots[handle.index].generation == handle.generation;
		}

		// Yaşayan her kaynak için func(handle, kaynak) çağırır (slot sırasıyla). func içinde havuza ekleme/silme yapılmamalı.
		template<typename F>
		void forEach(F&& func) const {
			for (uint32_t i = 0; i < m_slots.size(); ++i) {
				const Slot& slot = m_slots[i];
				if (slot.occupied && slot.resource)
					func(HandleType{ i, slot.generation }, *slot.resource);
			}
		}
	private:
		struct Slot {
			std::unique_ptr<T> resource;
			uint32_t generation = 0;
			bool occupied = false;
		};
		std::vector<Slot> m_slots;
		std::vector<uint32_t> m_freeSlots;
	};
}
