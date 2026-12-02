#include "Audio/AudioEngine.h"
#include "Audio/AudioSettings.h"
#include "Audio/AudioVoice.h"
#include "Core/Log/EngineLog.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Catalyst;

namespace {
	struct EngineState {
		ma_engine engine{};
		// Oyunun grubu (Master) ve onun altında Music, Effects. Önizleme doğrudan motorun çıkışına bağlanır.
		ma_sound_group game{};
		ma_sound_group music{};
		ma_sound_group effects{};
		bool device = false;
		bool advanceInUpdate = false;
		float masterVolume = 1.0f;
		bool muted = false;
		bool paused = false;
		std::unique_ptr<AudioVoice> preview;
		double pendingFrames = 0.0;		// ses kartı yokken ilerletilecek frame'lerin kesirli kısmı
		std::vector<float> scratch;
	};

	std::unique_ptr<EngineState> s_state;

	float clampVolume(float volume) {
		return std::isfinite(volume) ? std::clamp(volume, 0.0f, 1.0f) : 1.0f;
	}

	void applyMaster(EngineState& state) {
		ma_sound_group_set_volume(&state.game, state.muted ? 0.0f : state.masterVolume);
	}
}

ma_engine* AudioInternal::getEngine() {
	return s_state ? &s_state->engine : nullptr;
}

ma_sound_group* AudioInternal::getGroup(AudioGroup group) {
	if (!s_state)
		return nullptr;
	switch (group) {
	case AudioGroup::Music: return &s_state->music;
	case AudioGroup::Effects: return &s_state->effects;
	default: return &s_state->game;
	}
}

bool AudioEngine::initialize(const Config& config) {
	if (s_state)
		return true;
	auto state = std::make_unique<EngineState>();
	const auto initEngine = [&](bool device) {
		ma_engine_config engineConfig = ma_engine_config_init();
		if (!device) {
			engineConfig.noDevice = MA_TRUE;
			engineConfig.channels = std::max<uint32_t>(config.channels, 1);
			engineConfig.sampleRate = std::max<uint32_t>(config.sampleRate, 8000);
		}
		return ma_engine_init(&engineConfig, &state->engine) == MA_SUCCESS;
	};
	state->device = config.mode == Mode::Device;
	state->advanceInUpdate = config.advanceInUpdate;
	if (state->device && !initEngine(true)) {
		CATALYST_CORE_WARN("Ses cihazı açılamadı: oyun sessiz çalışacak (sesler yine zamanında biter).");
		state->device = false;
		state->advanceInUpdate = true;
	}
	if (!state->device && !initEngine(false)) {
		CATALYST_CORE_ERROR("Ses motoru başlatılamadı: ses yok.");
		return false;
	}
	// Grupların kendisi konumlanmaz (3D yalnızca içlerindeki seslerde).
	constexpr ma_uint32 GroupFlags = MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_PITCH;
	if (ma_sound_group_init(&state->engine, GroupFlags, nullptr, &state->game) != MA_SUCCESS
		|| ma_sound_group_init(&state->engine, GroupFlags, &state->game, &state->music) != MA_SUCCESS
		|| ma_sound_group_init(&state->engine, GroupFlags, &state->game, &state->effects) != MA_SUCCESS) {
		CATALYST_CORE_ERROR("Ses grupları kurulamadı: ses yok.");
		ma_engine_uninit(&state->engine);
		return false;
	}
	s_state = std::move(state);
	CATALYST_CORE_INFO("Ses: {0} ({1} Hz, {2} kanal)", s_state->device ? "ses kartı" : "cihazsız", getSampleRate(), getChannels());
	return true;
}

void AudioEngine::shutdown() {
	if (!s_state)
		return;
	s_state->preview.reset();
	ma_sound_group_uninit(&s_state->effects);
	ma_sound_group_uninit(&s_state->music);
	ma_sound_group_uninit(&s_state->game);
	ma_engine_uninit(&s_state->engine);
	s_state.reset();
}

bool AudioEngine::isInitialized() {
	return s_state != nullptr;
}

bool AudioEngine::hasDevice() {
	return s_state && s_state->device;
}

uint32_t AudioEngine::getSampleRate() {
	return s_state ? ma_engine_get_sample_rate(&s_state->engine) : 0;
}

uint32_t AudioEngine::getChannels() {
	return s_state ? ma_engine_get_channels(&s_state->engine) : 0;
}

void AudioEngine::update(float deltaSeconds) {
	if (!s_state)
		return;
	EngineState& state = *s_state;
	if (state.preview && state.preview->isAtEnd())
		state.preview.reset();
	if (state.device || !state.advanceInUpdate || !std::isfinite(deltaSeconds) || deltaSeconds <= 0.0f)
		return;
	// Ses kartı yok: karışım atılır ama sesler ilerler (döngüde olmayan sesler zamanında biter, isPlaying doğru kalır).
	state.pendingFrames += std::min(deltaSeconds, 0.25f) * static_cast<double>(getSampleRate());
	const uint64_t frames = static_cast<uint64_t>(state.pendingFrames);
	state.pendingFrames -= static_cast<double>(frames);
	render(nullptr, frames);
}

void AudioEngine::render(float* output, uint64_t frameCount) {
	if (!s_state || s_state->device)
		return;
	EngineState& state = *s_state;
	const uint32_t channels = getChannels();
	constexpr uint64_t ChunkFrames = 1024;
	if (!output)
		state.scratch.resize(static_cast<size_t>(ChunkFrames) * channels);
	uint64_t done = 0;
	while (done < frameCount) {
		const uint64_t count = std::min(ChunkFrames, frameCount - done);
		float* destination = output ? output + done * channels : state.scratch.data();
		ma_uint64 read = 0;
		if (ma_engine_read_pcm_frames(&state.engine, destination, count, &read) != MA_SUCCESS || read < count)
			std::fill(destination + read * channels, destination + count * channels, 0.0f);
		done += count;
	}
}

void AudioEngine::setVolume(AudioGroup group, float volume) {
	if (!s_state)
		return;
	volume = clampVolume(volume);
	switch (group) {
	case AudioGroup::Music: ma_sound_group_set_volume(&s_state->music, volume); break;
	case AudioGroup::Effects: ma_sound_group_set_volume(&s_state->effects, volume); break;
	default:
		s_state->masterVolume = volume;
		applyMaster(*s_state);
		break;
	}
}

float AudioEngine::getVolume(AudioGroup group) {
	if (!s_state)
		return 1.0f;
	switch (group) {
	case AudioGroup::Music: return ma_sound_group_get_volume(&s_state->music);
	case AudioGroup::Effects: return ma_sound_group_get_volume(&s_state->effects);
	default: return s_state->masterVolume;
	}
}

void AudioEngine::applySettings(const AudioSettings& settings) {
	setVolume(AudioGroup::Master, settings.masterVolume);
	setVolume(AudioGroup::Music, settings.musicVolume);
	setVolume(AudioGroup::Effects, settings.effectsVolume);
}

void AudioEngine::setMuted(bool muted) {
	if (!s_state)
		return;
	s_state->muted = muted;
	applyMaster(*s_state);
}

bool AudioEngine::isMuted() {
	return s_state && s_state->muted;
}

void AudioEngine::setGamePaused(bool paused) {
	if (!s_state || s_state->paused == paused)
		return;
	s_state->paused = paused;
	// Durdurulan grup içindeki sesleri okumaz: hepsi olduğu yerde bekler.
	if (paused)
		ma_sound_group_stop(&s_state->game);
	else
		ma_sound_group_start(&s_state->game);
}

bool AudioEngine::isGamePaused() {
	return s_state && s_state->paused;
}

void AudioEngine::playPreview(std::shared_ptr<const AudioClipData> clip) {
	if (!s_state)
		return;
	s_state->preview.reset();
	s_state->preview = AudioVoice::create(s_state->engine, std::move(clip), nullptr, false);
	if (s_state->preview)
		s_state->preview->start();
}

void AudioEngine::stopPreview() {
	if (s_state)
		s_state->preview.reset();
}

bool AudioEngine::isPreviewPlaying() {
	return s_state && s_state->preview && !s_state->preview->isAtEnd();
}

float AudioEngine::getPreviewTime() {
	return s_state && s_state->preview ? s_state->preview->getTime() : 0.0f;
}

const AudioClipData* AudioEngine::getPreviewClip() {
	return s_state && s_state->preview ? s_state->preview->getClip().get() : nullptr;
}
