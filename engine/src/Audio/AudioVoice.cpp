#include "Audio/AudioVoice.h"

#include <algorithm>
#include <cmath>

using namespace Catalyst;

std::unique_ptr<AudioVoice> AudioVoice::create(ma_engine& engine, std::shared_ptr<const AudioClipData> clip, ma_sound_group* output, bool spatial) {
	if (!clip || clip->frameCount == 0)
		return nullptr;
	std::unique_ptr<AudioVoice> voice(new AudioVoice());
	voice->m_clip = std::move(clip);
	const AudioClipData& data = *voice->m_clip;
	ma_data_source* source = nullptr;
	if (data.compressed) {
		// Her ses kendi çözücüsüyle (konumu kendisinin); dosyanın baytları paylaşılır.
		const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
		if (ma_decoder_init_memory(data.encoded.data(), data.encoded.size(), &config, &voice->m_decoder) != MA_SUCCESS)
			return nullptr;
		voice->m_hasDecoder = true;
		source = &voice->m_decoder;
	}
	else {
		if (ma_audio_buffer_ref_init(ma_format_f32, data.channels, data.samples.data(), data.frameCount, &voice->m_buffer) != MA_SUCCESS)
			return nullptr;
		voice->m_buffer.sampleRate = data.sampleRate;	// ses motoru kendi hızına dönüştürür
		voice->m_hasBuffer = true;
		source = &voice->m_buffer;
	}
	const ma_uint32 flags = spatial ? 0u : static_cast<ma_uint32>(MA_SOUND_FLAG_NO_SPATIALIZATION);
	if (ma_sound_init_from_data_source(&engine, source, flags, output, &voice->m_sound) != MA_SUCCESS)
		return nullptr;
	voice->m_hasSound = true;
	voice->m_output = output;
	// Hız vermiyoruz: Doppler kapalı.
	ma_sound_set_doppler_factor(&voice->m_sound, 0.0f);
	return voice;
}

AudioVoice::~AudioVoice() {
	// Önce ses (grafikten ayrılır), sonra okuduğu kaynak.
	if (m_hasSound)
		ma_sound_uninit(&m_sound);
	if (m_hasDecoder)
		ma_decoder_uninit(&m_decoder);
	if (m_hasBuffer)
		ma_audio_buffer_ref_uninit(&m_buffer);
}

float AudioVoice::getTime() const {
	float seconds = 0.0f;
	if (ma_sound_get_cursor_in_seconds(&m_sound, &seconds) != MA_SUCCESS || !std::isfinite(seconds))
		return 0.0f;
	return seconds;
}

void AudioVoice::seek(float seconds) {
	const AudioClipData& data = *m_clip;
	const double clamped = std::clamp(static_cast<double>(seconds), 0.0, static_cast<double>(data.getLength()));
	const ma_uint64 frame = std::min<ma_uint64>(static_cast<ma_uint64>(clamped * data.sampleRate), data.frameCount > 0 ? data.frameCount - 1 : 0);
	ma_sound_seek_to_pcm_frame(&m_sound, frame);
}

void AudioVoice::setOutput(ma_sound_group* output) {
	if (output == m_output)
		return;
	ma_node* destination = output ? static_cast<ma_node*>(output) : ma_engine_get_endpoint(ma_sound_get_engine(&m_sound));
	ma_node_attach_output_bus(&m_sound, 0, destination, 0);
	m_output = output;
}
