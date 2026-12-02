#pragma once
#include "Core/Base.h"
#include "Asset/AssetTypes.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Catalyst {
	// Bir ses dosyasının bellekteki hali (AudioClip asset'i). Değişmez ve paylaşılır: çalan sesler kendi işaretçilerini tutar;
	// dosya değişince yeni veri gelir, eskisini çalanlar sonuna kadar onu kullanır.
	struct AudioClipData {
		uint32_t channels = 0;
		uint32_t sampleRate = 0;
		uint64_t frameCount = 0;		// kanal başına örnek sayısı
		bool compressed = false;
		std::vector<float> samples;		// açılmış ses: kanallar iç içe (LRLR...)
		std::vector<uint8_t> encoded;	// sıkıştırılmış ses: dosyanın kendisi, çalınırken açılır
		std::vector<float> waveform;	// önizleme için: WaveformResolution parça, her parçanın en yüksek genliği (0..1)

		static constexpr uint32_t WaveformResolution = 256;
		// AudioLoadType::Auto: bundan uzun sesler sıkıştırılmış tutulur.
		static constexpr float AutoCompressSeconds = 10.0f;

		float getLength() const { return sampleRate > 0 ? static_cast<float>(static_cast<double>(frameCount) / sampleRate) : 0.0f; }
		size_t getMemorySize() const { return samples.size() * sizeof(float) + encoded.size(); }

		// Dosya içeriğinden (wav, mp3, ogg, flac). Çözülemezse nullptr ve error.
		CATALYST_API static std::shared_ptr<const AudioClipData> decode(std::vector<uint8_t> bytes, AudioLoadType loadType, std::string* error);
		// Kodda oluşturulan ses (testler): kanallar iç içe.
		CATALYST_API static std::shared_ptr<const AudioClipData> fromSamples(std::vector<float> samples, uint32_t channels, uint32_t sampleRate);
	};
}
