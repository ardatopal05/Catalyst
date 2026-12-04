#pragma once
#include "EditorContext.h"

#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace Catalyst::Editor {
	class ContentBrowserPanel;
	class SceneViewPanel;
	class ExternalEditor;
	class ScriptingSystem;

	// Geliştirme: editörün gerçek kod yollarını (GPU'dan seçme, sürükle-bırakla materyal atama, komutlar ve undo)
	// arayüze dokunmadan, frame frame çalıştıran test. `CatalystEditor --self-test`; sonuç log'a ve çıkış koduna
	// (başarısız adım sayısı) yazılır. Kullanıcı görmez (Dist'te derlenmez).
	class EditorSelfTest {
	public:
		// basic: seçme, materyal bırakma, komutlar, önizlemeler (herhangi bir projede).
		// workflow: roadmap 7 bitti kriterinin ilk yarısı (şablondan yeni projede): model sürükle, ışık/kamera ekle,
		//   yerleştir, Inspector'dan değiştir + undo, Rotator script'ini yaz (editör derleyip yükler) ve ekle, kaydet.
		//   reopen: ikinci yarısı (editör yeniden açılınca):
		//   aynı sahne, Play'de Rotator çalışır, Stop'ta sahne Play öncesi halinde.
		// scripting: hot reload (roadmap 8.3), workflow'un oluşturduğu projede: Rotator'ın Inspector'daki değeri kod
		//   değişip yeniden yüklenince korunur, yeni alan varsayılanını alır; derleme hatası Console'a düşer ve eski modül
		//   yüklü kalır; düzeltilince yeniden yüklenir.
		// ide: Rotator.h'yi seçilen düzenleyicide 7. satırda açtırır ve işin bitmesini bekler (açılan pencereyi test eden
		//   betik denetler ve kapatır; günlük testlerde çalıştırılmaz: Visual Studio / VS Code penceresi açar).
		// criteria: roadmap 8 bitti kriteri, şablondan yeni projede: PlayerController yazılır ve derlenir, entity'ye eklenir,
		//   speed Inspector'dan ayarlanır; kod değişince değer korunur; Play'de WASD ile hareket eder; derleme hatası
		//   Console'da dosya:satır ile (tıklanınca açılacak konum) görünür; düzeltilince yeniden yüklenir.
		// input: roadmap 9.2, şablondan yeni projede: bir script action'ları (Move, Jump, Fire) okur; klavye ve simüle edilen
		//   gamepad action'ları tetikler; Oyun görünümü odakta değilken oyun girdi görmez.
		// physics: roadmap 9.1, şablondan yeni projede: menüden küp (collider'ıyla), RigidBody; Simulate'te ve Play'de zemine
		//   düşüp oturur; düzenlenen sahne değişmez.
		// prefab: şablondan yeni projede: küp + ışıklı çocuğundan prefab, ikinci örnek ve override, prefab modunda değişiklik
		//   ve kaydetme (örnekler güncellenir, override kalır), Apply, Revert (undo/redo), Unpack, kaydedilen sahne.
		// audio: şablondan yeni projede: WAV dosyası asset olur ve yüklenir, önizleme, sesten nesne (undo), menüden ses kaynağı,
		//   AudioClip alanlı ve ses API'sini kullanan script, Play'de çalar ve ilerler, duraklatma, sessize alma, kaydedilen sahne.
		// animation: şablondan yeni projede (test eden betik Models/Worm.gltf'i kopyalar): model sahneye bırakılır (node ağacı,
		//   kemikli SkinnedMeshRenderer, klipli Animator; undo/redo), kemik döndürülünce GPU'daki skin'li çizim seçmeyle doğrulanır,
		//   Animator API'sini kullanan script Play'de klipler arasında geçer, bir kez oynatılan klip biter, kaydedilen sahne.
		// tour: kullanım kılavuzunun ekran görüntüleri için örnek sahne (test eden betik Models/Lantern.glb ve Models/Worm.gltf'i
		//   kopyalar): script'ler (Spinner, Coin: eğri ve ses alanlı), ses, iki materyal, model, skin'li model, fizikli kutu ve top,
		//   nokta ışık, ses kaynağı, prefab ve iki örneği; sahne kaydedilir.
		// ui: şablondan yeni projede: menüden buton (canvas'ıyla; undo/redo), yazı, bileşenle gelen RectTransform, projeye
		//   kopyalanan yazı tipi (Font asset'i ve atlası), Font alanlı ve butonu dinleyen script, arayüz öğesi seçilince 2D
		//   görünüm; Play'de fare, klavye ve gamepad ile tıklama, etkileşime kapalı buton, Stop'ta düzenlenen sahne değişmez.
		// sample-build: örnek oyunu (samples/KristalVadisi) şablondan yeni projede kurar (test eden betik asset'leri ve script'leri
		//   kopyalar): proje ayarları, materyaller, prefab'lar, sahne ve arayüz (SampleGame.cpp); kaydeder, sonra sample gibi oynar.
		// sample: örnek oyunun projesinde: Play'de ana menü, Oyna butonuna tıklama, W ile yürüme, kristal toplama (trigger, prefab
		//   efektleri, gösterge), Esc ile duraklatma (zaman ölçeği 0), Devam, Stop'ta sahne değişmez.
		// sample-tour: örnek oyunun projesinde ekran görüntüleri için tur: menü, yardım, ayarlar, göstergeler, koşu, kristal
		//   toplama, tabela, hasar, duraklatma, sonuç ekranı. Her çekimde Library/Shots/istek.txt'ye çekimin adı yazılır ve
		//   test eden betik pencerenin görüntüsünü alıp dosyayı silene kadar beklenir.
		// sample-bench: örnek oyunun projesinde performans ölçümü: VSync kapalı, sabit kamera açılarında birkaç saniye; her açı için
		//   ortalama frame süresi ve aşamaları (bekleme, CPU, gönderme) log'a yazılır. API'leri karşılaştırmak için.
		enum class Mode : uint8_t { Basic, Workflow, Reopen, Scripting, Ide, Criteria, Input, Physics, Prefab, Audio, Animation, Tour, UI, SampleBuild, Sample,
			SampleTour, SampleBench };
		struct Hooks {
			std::function<bool()> save;
			std::function<void()> play, stop, simulate;
			std::function<void(UUID)> openPrefab;
			std::function<void()> closePrefab;
			const ScriptingSystem* scripting = nullptr;
			const ExternalEditor* externalEditor = nullptr;
		};
		EditorSelfTest(EditorContext& context, SceneViewPanel& sceneView, ContentBrowserPanel& contentBrowser, Mode mode, Hooks hooks)
			: m_context(context), m_sceneView(sceneView), m_contentBrowser(contentBrowser), m_hooks(std::move(hooks)),
			m_step(mode == Mode::Workflow ? 200 : mode == Mode::Reopen ? 300 : mode == Mode::Scripting ? 400 : mode == Mode::Ide ? 500
				: mode == Mode::Criteria ? 600 : mode == Mode::Input ? 700 : mode == Mode::Physics ? 800 : mode == Mode::Prefab ? 900
				: mode == Mode::Audio ? 1000 : mode == Mode::Animation ? 1100 : mode == Mode::Tour ? 1200 : mode == Mode::UI ? 1300
				: mode == Mode::SampleBuild ? 1400 : mode == Mode::Sample ? 1500 : (mode == Mode::SampleTour || mode == Mode::SampleBench) ? 1600 : 0),
			m_bench(mode == Mode::SampleBench) {}
		// Her frame, oyun sahnesi güncellenmeden önce: bir önceki update'in sıraya koyduğu simüle girdi (tuşun ve fare
		// tuşunun "bu frame basıldı" bayrakları frame başında sıfırlanır; oyunun görmesi için aynı frame'de basılmalı).
		void beforeRuntimeUpdate();
		// Her frame, sahne çizilmeden önce.
		void update();
		bool isFinished() const { return m_finished; }
		int getFailures() const { return m_failures; }
	private:
		void check(bool condition, const std::string& name);
		bool findTarget();
		// Script testleri: Rotator'lı entity'nin Rotator'ı ve bir float alanı (reflection'la, Inspector gibi).
		Behaviour* findRotator();
		float* rotatorField(const char* name);
		bool waitForScripts(uint32_t reloadsBefore);
		void writeRotator(const std::string& extra);
		void writePlayerController(const std::string& extra);
		float* playerSpeed();
		// Çalışan sahnedeki bir Behaviour alanı (reflection'la).
		void* runtimeField(UUID entity, std::string_view type, std::string_view field);
		Vector3 pointOf(Entity entity) const;
		// sample-tour: sırayla çalışan adımlar (true dönen adım biter, sonraki frame'de sıradaki başlar).
		void buildSampleTour();
		float tourElapsed() const;

		EditorContext& m_context;
		SceneViewPanel& m_sceneView;
		ContentBrowserPanel& m_contentBrowser;
		Hooks m_hooks;
		std::vector<UUID> m_thumbnailAssets;
		int m_stepFrames = 0;
		UUID m_prefab = UUID::invalid(), m_second = UUID::invalid();
		UUID m_clip = UUID::invalid();
		UUID m_body = UUID::invalid(), m_bone = UUID::invalid();
		Vector3 m_bindTip, m_bentTip;
		bool m_mutedBefore = false;
		std::string m_prefabName;
		int m_step = 0;
		UUID m_root = UUID::invalid();
		Quaternion m_rotationBefore;
		std::string m_sceneText;
		int m_frames = 0;
		int m_failures = 0;
		int m_passes = 0;
		bool m_finished = false;
		Entity m_target;
		UUID m_material = UUID::invalid();
		UUID m_created = UUID::invalid();
		std::string m_before;
		std::chrono::steady_clock::time_point m_scriptsStarted{};
		uint32_t m_reloadsBefore = 0;
		std::string m_rotatorSource;
		Vector3 m_startPosition;
		float m_playSeconds = 0.0f;
		UUID m_font = UUID::invalid();
		Vector2 m_buttonPoint;
		std::function<void()> m_beforeRuntime;
		std::vector<std::function<bool()>> m_tour;
		size_t m_tourIndex = 0;
		std::chrono::steady_clock::time_point m_tourStepStarted{};
		bool m_bench = false;
	};
}
