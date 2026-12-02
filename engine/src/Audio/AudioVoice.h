#pragma once
#include "Core/Base.h"
#include "Audio/AudioClipData.h"
#include "Audio/Miniaudio.h"

#include "Catalyst/Audio.h"

#include <memory>

namespace Catalyst {
	// Ses motorunun miniaudio tarafı (AudioEngine.cpp): AudioWorld ve önizleme sesleri buradan kurar.
	namespace AudioInternal {
		// Motor kurulmadıysa nullptr.
		ma_engine* getEngine();
		// Grubun düğümü (Master: oyunun bütün seslerinin geçtiği grup).
		ma_sound_group* getGroup(AudioGroup group);
	}

	// Çalan tek bir ses: paylaşılan bir AudioClipData'yı okuyan veri kaynağı (açılmışsa bellekten, sıkıştırılmışsa kendi
	// çözücüsüyle) ve miniaudio'nun sesi (ses grafiğinde bir düğüm). miniaudio içindeki işaretçiler yüzünden adresi
	// değişmemeli: unique_ptr ile tutulur. Yalnızca ses kodu (Audio/*.cpp) kullanır.
	class AudioVoice {
	public:
		// output: bağlanacağı grup (nullptr: motorun çıkışı). Başlamamış halde döner.
		static std::unique_ptr<AudioVoice> create(ma_engine& engine, std::shared_ptr<const AudioClipData> clip, ma_sound_group* output, bool spatial);
		~AudioVoice();
		AudioVoice(const AudioVoice&) = delete;
		AudioVoice& operator=(const AudioVoice&) = delete;

		ma_sound& getSound() { return m_sound; }
		const std::shared_ptr<const AudioClipData>& getClip() const { return m_clip; }

		void start() { ma_sound_start(&m_sound); }
		void stop() { ma_sound_stop(&m_sound); }
		bool isPlaying() const { return ma_sound_is_playing(&m_sound) != MA_FALSE; }
		// Döngüde olmayan ses sona geldi.
		bool isAtEnd() const { return ma_sound_at_end(&m_sound) != MA_FALSE; }
		float getTime() const;
		void seek(float seconds);
		// Bağlı olduğu grubu değiştirir (çalarken de).
		void setOutput(ma_sound_group* output);
		ma_sound_group* getOutput() const { return m_output; }
	private:
		AudioVoice() = default;

		std::shared_ptr<const AudioClipData> m_clip;
		ma_audio_buffer_ref m_buffer{};
		ma_decoder m_decoder{};
		ma_sound m_sound{};
		ma_sound_group* m_output = nullptr;
		bool m_hasBuffer = false;
		bool m_hasDecoder = false;
		bool m_hasSound = false;
	};
}
