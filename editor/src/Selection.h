#pragma once
#include <Catalyst/UUID.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace Catalyst::Editor {
	// Seçili entity'ler (çoklu seçim) ya da seçili asset (roadmap 7.2). Entity'ler kimlikleriyle tutulur: sahne Play'de
	// kopyalansa ya da silinip undo ile geri gelse de seçim aynı nesneyi gösterir. Paneller değişikliği getVersion() ile fark eder.
	class Selection {
	public:
		const std::vector<UUID>& getEntities() const { return m_entities; }
		// Inspector'ın gösterdiği: en son seçilen entity.
		UUID getPrimary() const { return m_entities.empty() ? UUID::invalid() : m_entities.back(); }
		bool isSelected(UUID id) const { return std::find(m_entities.begin(), m_entities.end(), id) != m_entities.end(); }
		bool hasEntities() const { return !m_entities.empty(); }

		void select(UUID id) {
			m_entities.assign(1, id);
			m_asset = UUID::invalid();
			++m_version;
		}
		void setEntities(std::vector<UUID> ids) {
			m_entities = std::move(ids);
			m_asset = UUID::invalid();
			++m_version;
		}
		// Ctrl+tık: varsa çıkarır, yoksa ekler.
		void toggle(UUID id) {
			const auto it = std::find(m_entities.begin(), m_entities.end(), id);
			if (it != m_entities.end())
				m_entities.erase(it);
			else
				m_entities.push_back(id);
			m_asset = UUID::invalid();
			++m_version;
		}
		void remove(UUID id) {
			const auto it = std::find(m_entities.begin(), m_entities.end(), id);
			if (it != m_entities.end()) {
				m_entities.erase(it);
				++m_version;
			}
		}

		// Content Browser'da seçili asset (Inspector import ayarlarını / materyali gösterir). Entity seçimini temizler.
		UUID getAsset() const { return m_asset; }
		void selectAsset(UUID id) {
			m_asset = id;
			m_entities.clear();
			++m_version;
		}

		void clear() {
			if (m_entities.empty() && !m_asset.isValid())
				return;
			m_entities.clear();
			m_asset = UUID::invalid();
			++m_version;
		}
		uint64_t getVersion() const { return m_version; }
	private:
		std::vector<UUID> m_entities;
		UUID m_asset = UUID::invalid();
		uint64_t m_version = 1;
	};
}
