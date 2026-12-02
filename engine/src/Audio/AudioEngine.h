#pragma once
#include "Core/Base.h"
#include "Catalyst/Audio.h"

#include <cstdint>
#include <memory>

namespace Catalyst {
	struct AudioClipData;
	struct AudioSettings;

	// Sürecin ses motoru (miniaudio; yalnızca Audio/*.cpp görür). Application açılırken kurar, kapanırken kapatır.
	//
	//   ses kartı <- oyun grubu (Master: ana ses, editörde sessize alma ve duraklatma) <- Music, Effects <- sahnelerin sesleri
	//            <- editörün önizlemesi (gruplardan bağımsız: oyun sessizken de duyulur)
	//
	// Sahnelerin sesleri AudioWorld'de; burada yalnızca süreç çapındaki şeyler var.
	class CATALYST_API AudioEngine {
	public:
		enum class Mode : uint8_t {
			Device,	// ses kartına çalar; kart açılamazsa Manual'a düşer (oyun sessiz çalışır, sesler yine zamanında biter)
			Manual,	// ses kartı yok: karışım render() ile alınır (testler)
		};
		struct Config {
			Mode mode = Mode::Device;
			uint32_t sampleRate = 48000;	// Manual'da (Device'ta kartın kendi hızı)
			uint32_t channels = 2;			// Manual'da
			// Manual'da update() zamanı ilerletir (karışım atılır). Testler kapalı tutar ve render() ile ilerletir.
			bool advanceInUpdate = false;
		};

		static bool initialize(const Config& config = {});
		static void shutdown();
		static bool isInitialized();
		static bool hasDevice();
		static uint32_t getSampleRate();
		static uint32_t getChannels();

		// Her frame (Application): biten önizleme kapanır; ses kartı yoksa zaman ilerletilir.
		static void update(float deltaSeconds);
		// Manual: frameCount frame'lik karışım (kanallar iç içe, getChannels() kadar). Ses kartı varken bir şey yapmaz.
		static void render(float* output, uint64_t frameCount);

		// Grupların ses seviyesi (0..1).
		static void setVolume(AudioGroup group, float volume);
		static float getVolume(AudioGroup group);
		// Projenin ses ayarlarındaki seviyeler (açılışta; editörde her Play'de).
		static void applySettings(const AudioSettings& settings);
		// Editör: oyunun sesini kapatır (oyunun kendi ana ses seviyesinden ayrı; önizleme etkilenmez).
		static void setMuted(bool muted);
		static bool isMuted();
		// Editör: duraklatınca oyunun sesleri olduğu yerde durur, devam edince sürer.
		static void setGamePaused(bool paused);
		static bool isGamePaused();

		// Editörün önizlemesi (Inspector'da ses dosyası): tek ses, gruplardan bağımsız.
		static void playPreview(std::shared_ptr<const AudioClipData> clip);
		static void stopPreview();
		static bool isPreviewPlaying();
		static float getPreviewTime();
		// Çalan önizlemenin verisi (yoksa nullptr): Inspector çalma çizgisini doğru asset'te göstersin.
		static const AudioClipData* getPreviewClip();
	};
}
