#include "Audio/AudioClipData.h"
#include "Audio/Miniaudio.h"

#include <algorithm>
#include <cmath>

using namespace Catalyst;

namespace {
	// Dalga formu iki aşamada: çözerken her BlockFrames örneklik bloğun en yüksek genliği, sonunda WaveformResolution parçaya.
	constexpr uint64_t BlockFrames = 512;

	struct PeakCollector {
		uint32_t channels = 1;
		std::vector<float> blocks;
		float current = 0.0f;
		uint64_t inBlock = 0;

		void add(const float* frames, uint64_t count) {
			for (uint64_t frame = 0; frame < count; ++frame) {
				for (uint32_t channel = 0; channel < channels; ++channel) {
					const float value = std::abs(frames[frame * channels + channel]);
					if (std::isfinite(value))
						current = std::max(current, value);
				}
				if (++inBlock == BlockFrames) {
					blocks.push_back(current);
					current = 0.0f;
					inBlock = 0;
				}
			}
		}

		std::vector<float> finish() {
			if (inBlock > 0)
				blocks.push_back(current);
			std::vector<float> waveform(AudioClipData::WaveformResolution, 0.0f);
			if (blocks.empty())
				return waveform;
			const size_t count = blocks.size();
			for (size_t i = 0; i < waveform.size(); ++i) {
				const size_t begin = i * count / waveform.size();
				const size_t end = std::max(begin + 1, (i + 1) * count / waveform.size());
				float peak = 0.0f;
				for (size_t block = begin; block < std::min(end, count); ++block)
					peak = std::max(peak, blocks[block]);
				waveform[i] = std::min(peak, 1.0f);
			}
			return waveform;
		}
	};
}

std::shared_ptr<const AudioClipData> AudioClipData::decode(std::vector<uint8_t> bytes, AudioLoadType loadType, std::string* error) {
	const auto fail = [&](const char* message) -> std::shared_ptr<const AudioClipData> {
		if (error)
			*error = message;
		return nullptr;
	};
	if (bytes.empty())
		return fail("dosya boş");
	// Dosyanın kendi kanal sayısı ve örnekleme hızıyla, float olarak (ses motoru çalarken dönüştürür).
	const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
	ma_decoder decoder;
	if (ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder) != MA_SUCCESS)
		return fail("desteklenmeyen ya da bozuk ses dosyası (wav, mp3, ogg ve flac okunabilir)");

	auto data = std::make_shared<AudioClipData>();
	data->channels = decoder.outputChannels;
	data->sampleRate = decoder.outputSampleRate;
	if (data->channels == 0 || data->sampleRate == 0) {
		ma_decoder_uninit(&decoder);
		return fail("ses dosyasının biçimi okunamadı");
	}
	ma_uint64 knownLength = 0;
	if (ma_decoder_get_length_in_pcm_frames(&decoder, &knownLength) != MA_SUCCESS)
		knownLength = 0;
	data->compressed = loadType == AudioLoadType::Compressed
		|| (loadType == AudioLoadType::Auto && static_cast<double>(knownLength) > AutoCompressSeconds * data->sampleRate);

	// Sıkıştırılmış tutulacak olsa da bir kez baştan sona çözülür: süre (bazı biçimlerde başlıkta yok) ve dalga formu için.
	PeakCollector peaks;
	peaks.channels = data->channels;
	std::vector<float> samples;
	if (!data->compressed && knownLength > 0)
		samples.reserve(static_cast<size_t>(knownLength) * data->channels);
	constexpr ma_uint64 ChunkFrames = 4096;
	std::vector<float> chunk(static_cast<size_t>(ChunkFrames) * data->channels);
	uint64_t total = 0;
	for (;;) {
		ma_uint64 read = 0;
		const ma_result result = ma_decoder_read_pcm_frames(&decoder, chunk.data(), ChunkFrames, &read);
		if (read > 0) {
			peaks.add(chunk.data(), read);
			if (!data->compressed)
				samples.insert(samples.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(read * data->channels));
			total += read;
		}
		if (result != MA_SUCCESS || read == 0)
			break;
	}
	ma_decoder_uninit(&decoder);
	if (total == 0)
		return fail("ses dosyasında örnek yok");

	data->frameCount = total;
	data->waveform = peaks.finish();
	if (data->compressed)
		data->encoded = std::move(bytes);
	else
		data->samples = std::move(samples);
	return data;
}

std::shared_ptr<const AudioClipData> AudioClipData::fromSamples(std::vector<float> samples, uint32_t channels, uint32_t sampleRate) {
	if (channels == 0 || sampleRate == 0 || samples.size() < channels)
		return nullptr;
	auto data = std::make_shared<AudioClipData>();
	data->channels = channels;
	data->sampleRate = sampleRate;
	data->frameCount = samples.size() / channels;
	samples.resize(static_cast<size_t>(data->frameCount) * channels);
	PeakCollector peaks;
	peaks.channels = channels;
	peaks.add(samples.data(), data->frameCount);
	data->waveform = peaks.finish();
	data->samples = std::move(samples);
	return data;
}
