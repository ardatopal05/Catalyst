#pragma once
#include <cstdint>
#include <filesystem>

namespace Catalyst::Editor {
	// Bir projeyle açık editörün süreçler arası adresi (Visual Studio'da F5). Editör açıkken projesiyle çalıştığını duyurur
	// ve "oynat" isteklerini dinler; F5'in başlattığı kısa ömürlü süreç (DebugLauncher) açık editörü bulur ve ona istek
	// gönderir. Windows'ta adlandırılmış nesneler (adları proje klasörünün yolundan); editör kapanınca kendiliğinden
	// kaybolurlar (geride bayat dosya kalmaz).
	class EditorInstance {
	public:
		explicit EditorInstance(const std::filesystem::path& projectRoot);
		~EditorInstance();
		EditorInstance(const EditorInstance&) = delete;
		EditorInstance& operator=(const EditorInstance&) = delete;

		// Her frame: bir "oynat" isteği geldiyse true (istek başına bir kez).
		bool takePlayRequest();

		// Başka bir süreçten: projeyle açık editörün süreç kimliği (yoksa 0).
		static uint32_t findRunning(const std::filesystem::path& projectRoot);
		static bool requestPlay(const std::filesystem::path& projectRoot);
	private:
		void* m_event = nullptr;	// HANDLE
		void* m_mapping = nullptr;	// HANDLE
		void* m_view = nullptr;
	};

	// Visual Studio'da F5 (GameModule.vcxproj.user: CatalystEditor --project <proje> --debug-play). Yeni bir editör açmak
	// yerine: projeyle açık editörü bulur, Visual Studio'nun hata ayıklayıcısını ona bağlar (F5'le başlatıldıysa), editörü
	// öne getirip Play'e aldırır ve çıkar; hata ayıklama oturumu açık editörle sürer. Açık editör yoksa editörü bu projeyle
	// açar ve aynısını yapar. Mesajlar Visual Studio'nun Çıktı penceresine (OutputDebugString).
	namespace DebugLauncher {
		int run(const std::filesystem::path& project);
	}
}
