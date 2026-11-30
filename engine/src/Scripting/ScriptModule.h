#pragma once
#include "Core/Base.h"
#include "Scripting/ScriptRegistry.h"

#include <filesystem>
#include <string>

namespace Catalyst {
	namespace Detail {
		struct BehaviourType;
	}

	// Oyunun script modülü (GameModule.dll; roadmap 8.2, 8.3). Editör derler, bu sınıf yükler:
	//
	//   1) DLL'in bir kopyası benzersiz bir adla shadowDirectory'ye alınır ve kopya yüklenir: asıl dosya kilitlenmez,
	//      derleyici editör açıkken üzerine yazabilir (PDB'nin her derlemede farklı adı var, bkz. Catalyst.GameModule.props).
	//   2) Modülün tek giriş noktası çağrılır: extern "C" void catalystRegisterModule() (CatalystHeaderTool üretir;
	//      Behaviour tiplerini ve alanlarını kaydeder). Kayıtlar bu modüle aittir (Scripting::ModuleRegistrationScope).
	//   3) unload(): kayıtlar silinir, DLL boşaltılır, kopya silinir. Çağırmadan önce modülün tiplerindeki bütün
	//      Behaviour örnekleri yok edilmiş olmalı (editör: SceneSerializer::detachBehaviours).
	class CATALYST_API ScriptModule {
	public:
		static constexpr const char* RegisterFunctionName = "catalystRegisterModule";

		ScriptModule() = default;
		~ScriptModule();
		ScriptModule(const ScriptModule&) = delete;
		ScriptModule& operator=(const ScriptModule&) = delete;

		// Yüklüyse önce boşaltır. Başarısızsa false ve error (modül yüklenmemiş kalır).
		bool load(const std::filesystem::path& library, const std::filesystem::path& shadowDirectory, std::string* error = nullptr);
		void unload();

		bool isLoaded() const { return m_library != nullptr; }
		Scripting::ModuleId getId() const { return m_id; }
		// Yüklenen asıl dosya (kopyası değil) ve yüklendiği andaki değişiklik zamanı.
		const std::filesystem::path& getPath() const { return m_path; }
		std::filesystem::file_time_type getLoadedWriteTime() const { return m_writeTime; }
		// Bu modülün kaydettiği bir Behaviour tipi mi?
		bool owns(const Detail::BehaviourType& type) const;
		// Modülün kaydettiği Behaviour tipi sayısı.
		size_t getBehaviourTypeCount() const;

		// shadowDirectory'deki eski kopyaları siler (kilitli olanlar, ör. başka bir editörün yüklediği, kalır).
		static void cleanShadowDirectory(const std::filesystem::path& shadowDirectory);
	private:
		void* m_library = nullptr;
		Scripting::ModuleId m_id = 0;
		std::filesystem::path m_path;
		std::filesystem::path m_shadowCopy;
		std::filesystem::file_time_type m_writeTime{};
	};
}
