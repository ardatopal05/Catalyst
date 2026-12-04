#pragma once
#include "EditorContext.h"

#include <string>
#include <string_view>
#include <vector>

namespace Catalyst::Editor::SampleGame {
	// Geliştirme: örnek oyunun (samples/KristalVadisi) editörün kendi işlemleriyle kurulumu (`--self-test=sample-build`).
	// Üretilen asset'ler (tools/SampleAssets), indirilen modeller, yazı tipi ve script'ler projeye önceden kopyalanır.

	// Henüz hazır olmayan asset'lerin ve script tiplerinin adları (boşsa hepsi hazır).
	std::vector<std::string> findMissing(EditorContext& context);
	// Proje ayarları (girdi action'ları, katmanlar, fizik, ses), materyaller ve başlık yazı tipinin kalınlığı. Hatalar.
	std::vector<std::string> writeSettings(EditorContext& context);
	// Materyaller ve kalın yazı tipi yüklendi mi.
	bool settingsReady(EditorContext& context);
	// Prefab'lar ve sahne (düzenlenen sahneye). Hatalar.
	std::vector<std::string> buildScene(EditorContext& context);
	// Nesnedeki script'in bir alanının adresi (yoksa nullptr). Test turu kamerayı oyuncudan ayırırken kullanır.
	void* findScriptField(Entity entity, std::string_view type, std::string_view field);
}
