#include "Audio/AudioWorld.h"
#include "Asset/AssetManager.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioVoice.h"
#include "Catalyst/Audio.h"
#include "Catalyst/Scene/AudioSource.h"
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/Transform.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Scene/SceneData.h"
#include "Scene/SceneHost.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace Catalyst;

namespace {
	AudioWorld* s_current = nullptr;

	// Bir kaynağın üst üste binen playOneShot sesleri ve playClipAtPoint sesleri için üst sınır (en eskisi kesilir).
	constexpr size_t MaxOneShotsPerSource = 32;
	constexpr size_t MaxPointVoices = 128;

	float finiteOr(float value, float fallback) {
		return std::isfinite(value) ? value : fallback;
	}

	struct SpatialSettings {
		bool spatial = false;
		float minDistance = 1.0f;
		float maxDistance = 50.0f;
		AudioRolloff rolloff = AudioRolloff::Logarithmic;
	};

	void applySpatial(ma_sound& sound, const SpatialSettings& settings, const Vector3& position) {
		ma_sound_set_spatialization_enabled(&sound, settings.spatial ? MA_TRUE : MA_FALSE);
		if (!settings.spatial)
			return;
		const float minimum = std::max(finiteOr(settings.minDistance, 1.0f), 0.01f);
		const float maximum = std::max(finiteOr(settings.maxDistance, 50.0f), minimum + 0.01f);
		ma_sound_set_position(&sound, position.x, position.y, position.z);
		ma_sound_set_min_distance(&sound, minimum);
		ma_sound_set_max_distance(&sound, maximum);
		// Logarithmic = ters orantı (OpenAL'ın "inverse distance clamped"ı): minDistance'ın iki katında yarı ses.
		ma_sound_set_attenuation_model(&sound, settings.rolloff == AudioRolloff::Linear ? ma_attenuation_model_linear : ma_attenuation_model_inverse);
		ma_sound_set_rolloff(&sound, 1.0f);
	}

	// Kaynağın o anki ayarları (çalarken de değişebilir).
	void applySource(AudioVoice& voice, const AudioSource& source, float volumeScale, bool loop, const Vector3& position) {
		ma_sound& sound = voice.getSound();
		ma_sound_set_volume(&sound, std::max(finiteOr(source.volume, 1.0f), 0.0f) * volumeScale);
		ma_sound_set_pitch(&sound, std::clamp(finiteOr(source.pitch, 1.0f), 0.01f, 8.0f));
		ma_sound_set_pan(&sound, std::clamp(finiteOr(source.pan, 0.0f), -1.0f, 1.0f));
		ma_sound_set_looping(&sound, loop ? MA_TRUE : MA_FALSE);
		applySpatial(sound, { source.spatial, source.minDistance, source.maxDistance, source.rolloff }, position);
		voice.setOutput(AudioInternal::getGroup(source.group));
	}

	struct OneShotVoice {
		std::unique_ptr<AudioVoice> voice;
		float volumeScale = 1.0f;
	};

	struct SourceVoices {
		std::unique_ptr<AudioVoice> main;	// play() ile çalan
		UUID mainClip = UUID::invalid();
		std::vector<OneShotVoice> oneShots;
		uint64_t seen = 0;
	};

	struct PointVoice {
		UUID clip;
		Vector3 position;
		float volume = 1.0f;
		std::unique_ptr<AudioVoice> voice;	// clip yüklenene kadar boş
	};
}

struct AudioWorld::Impl {
	Scene& scene;
	std::unordered_map<entt::entity, SourceVoices> sources;
	std::vector<PointVoice> points;
	std::unordered_set<UUID> warnedClips;
	uint64_t frame = 0;

	explicit Impl(Scene& owner) : scene(owner) {}

	// Clip'in verisi: yükleniyorsa nullptr (failed false), bulunamaz ya da okunamazsa nullptr ve failed (bir kez uyarı).
	std::shared_ptr<const AudioClipData> getClip(UUID id, bool& failed) {
		failed = false;
		AssetManager* assets = AssetManager::getCurrent();
		if (!assets || !id.isValid()) {
			failed = true;
			return nullptr;
		}
		if (std::shared_ptr<const AudioClipData> data = assets->getAudioClip(id))
			return data;
		if (assets->isLoading(id))
			return nullptr;
		failed = true;
		if (warnedClips.insert(id).second) {
			const AssetMetadata* metadata = assets->getMetadata(id);
			CATALYST_CORE_WARN("Ses çalınamadı: AudioClip bulunamadı ya da okunamadı ({0}).",
				metadata ? metadata->path : std::format("{:016X}", id.getValue()));
		}
		return nullptr;
	}

	void updateListener(ma_engine& engine) {
		entt::registry& registry = SceneHost::getRegistry(scene);
		Entity listener;
		for (const entt::entity entity : registry.view<AudioListener>()) {
			if (isActiveInHierarchy(registry, entity)) {
				listener = SceneHost::makeEntity(scene, entity);
				break;
			}
		}
		if (!listener)
			listener = SceneHost::findMainCamera(scene);
		Vector3 position, forward = Vector3::forward, up = Vector3::up;
		if (listener) {
			const Transform& transform = listener.getTransform();
			position = transform.getWorldPosition();
			forward = transform.forward();
			up = transform.up();
		}
		ma_engine_listener_set_position(&engine, 0, position.x, position.y, position.z);
		ma_engine_listener_set_direction(&engine, 0, forward.x, forward.y, forward.z);
		ma_engine_listener_set_world_up(&engine, 0, up.x, up.y, up.z);
	}

	void updateSource(ma_engine* engine, entt::registry& registry, entt::entity entity, AudioSource& source, SourceVoices& voices) {
		Detail::AudioSourceLink& link = AudioWorld::getLink(source);
		if (!isActiveInHierarchy(registry, entity)) {
			// Pasif nesnenin sesi yok (Unity: devre dışı AudioSource çalamaz); etkinleşince playOnStart yeniden.
			voices.main.reset();
			voices.oneShots.clear();
			link.state = Detail::AudioSourceLink::State::Stopped;
			link.restart = false;
			link.stopOneShots = false;
			link.oneShots.clear();
			link.seek = -1.0f;
			link.time = 0.0f;
			link.wasActive = false;
			link.commanded = false;
			return;
		}
		if (!link.wasActive) {
			link.wasActive = true;
			if (source.playOnStart && !link.commanded) {
				link.state = Detail::AudioSourceLink::State::Playing;
				link.restart = true;
			}
		}
		link.commanded = false;
		if (link.stopOneShots) {
			voices.oneShots.clear();
			link.stopOneShots = false;
		}

		const Vector3 position = SceneHost::makeEntity(scene, entity).getTransform().getWorldPosition();
		const UUID clip = source.clip.getID();
		using State = Detail::AudioSourceLink::State;
		// Çalarken clip değişti: ses durur (Unity'deki gibi; yenisi play() ile).
		if (voices.main && voices.mainClip != clip && !link.restart) {
			voices.main.reset();
			link.state = State::Stopped;
		}
		if (link.state == State::Stopped) {
			voices.main.reset();
			link.restart = false;
		}
		else if (link.restart) {
			voices.main.reset();
			bool failed = engine == nullptr;
			const std::shared_ptr<const AudioClipData> data = engine ? getClip(clip, failed) : nullptr;
			if (data) {
				voices.main = AudioVoice::create(*engine, data, AudioInternal::getGroup(source.group), source.spatial);
				failed = !voices.main;
				if (voices.main) {
					voices.mainClip = clip;
					applySource(*voices.main, source, 1.0f, source.loop, position);
					if (link.seek >= 0.0f) {
						voices.main->seek(link.seek);
						link.seek = -1.0f;
					}
					if (link.state == State::Playing)
						voices.main->start();
				}
				link.restart = false;
			}
			if (failed) {
				// Clip yok ya da okunamadı (ya da ses motoru yok): çalmadan biter.
				link.state = State::Stopped;
				link.restart = false;
				link.seek = -1.0f;
			}
		}
		if (voices.main) {
			if (voices.main->isAtEnd()) {
				voices.main.reset();
				link.state = State::Stopped;
			}
			else {
				applySource(*voices.main, source, 1.0f, source.loop, position);
				if (link.seek >= 0.0f) {
					voices.main->seek(link.seek);
					link.seek = -1.0f;
				}
				const bool playing = voices.main->isPlaying();
				if (link.state == State::Playing && !playing)
					voices.main->start();
				else if (link.state == State::Paused && playing)
					voices.main->stop();
				link.time = voices.main->getTime();
			}
		}
		if (!voices.main && !link.restart)
			link.time = 0.0f;

		// playOneShot: kaynağın ayarlarıyla ayrı sesler; clip yükleniyorsa bir sonraki frame'e kalır.
		if (!link.oneShots.empty()) {
			std::vector<Detail::AudioSourceLink::OneShot> waiting;
			for (const Detail::AudioSourceLink::OneShot& shot : link.oneShots) {
				bool failed = engine == nullptr;
				const std::shared_ptr<const AudioClipData> data = engine ? getClip(shot.clip.getID(), failed) : nullptr;
				if (data) {
					std::unique_ptr<AudioVoice> voice = AudioVoice::create(*engine, data, AudioInternal::getGroup(source.group), source.spatial);
					if (voice) {
						const float scale = std::max(finiteOr(shot.volume, 1.0f), 0.0f);
						applySource(*voice, source, scale, false, position);
						voice->start();
						if (voices.oneShots.size() >= MaxOneShotsPerSource)
							voices.oneShots.erase(voices.oneShots.begin());
						voices.oneShots.push_back({ std::move(voice), scale });
					}
				}
				else if (!failed) {
					waiting.push_back(shot);
				}
			}
			link.oneShots = std::move(waiting);
		}
		std::erase_if(voices.oneShots, [](const OneShotVoice& shot) { return shot.voice->isAtEnd(); });
		for (OneShotVoice& shot : voices.oneShots)
			applySource(*shot.voice, source, shot.volumeScale, false, position);
	}

	void updatePoints(ma_engine* engine) {
		for (auto it = points.begin(); it != points.end();) {
			PointVoice& point = *it;
			if (!point.voice) {
				bool failed = engine == nullptr;
				const std::shared_ptr<const AudioClipData> data = engine ? getClip(point.clip, failed) : nullptr;
				if (data) {
					point.voice = AudioVoice::create(*engine, data, AudioInternal::getGroup(AudioGroup::Effects), true);
					if (point.voice) {
						ma_sound& sound = point.voice->getSound();
						ma_sound_set_volume(&sound, point.volume);
						applySpatial(sound, { true, 1.0f, 50.0f, AudioRolloff::Logarithmic }, point.position);
						point.voice->start();
					}
					else {
						failed = true;
					}
				}
				if (failed) {
					it = points.erase(it);
					continue;
				}
			}
			else if (point.voice->isAtEnd()) {
				it = points.erase(it);
				continue;
			}
			++it;
		}
	}
};

AudioWorld::AudioWorld(Scene& scene) : m_impl(std::make_unique<Impl>(scene)) {}

Detail::AudioSourceLink& AudioWorld::getLink(AudioSource& source) {
	return source.m_link;
}

AudioWorld::~AudioWorld() {
	if (s_current == this)
		s_current = nullptr;
}

void AudioWorld::update() {
	CATALYST_PROFILE_FUNCTION();
	Impl& impl = *m_impl;
	ma_engine* engine = AudioInternal::getEngine();
	++impl.frame;
	if (engine)
		impl.updateListener(*engine);
	entt::registry& registry = SceneHost::getRegistry(impl.scene);
	for (const entt::entity entity : registry.view<AudioSource>()) {
		SourceVoices& voices = impl.sources[entity];
		voices.seen = impl.frame;
		impl.updateSource(engine, registry, entity, registry.get<AudioSource>(entity), voices);
	}
	// Silinen nesnelerin ve kaldırılan bileşenlerin sesleri.
	std::erase_if(impl.sources, [&](const auto& entry) { return entry.second.seen != impl.frame; });
	impl.updatePoints(engine);
}

void AudioWorld::playClipAtPoint(UUID clip, const Vector3& position, float volume) {
	if (!clip.isValid())
		return;
	if (m_impl->points.size() >= MaxPointVoices)
		m_impl->points.erase(m_impl->points.begin());
	m_impl->points.push_back({ clip, position, std::max(finiteOr(volume, 1.0f), 0.0f), nullptr });
}

size_t AudioWorld::getVoiceCount() const {
	size_t count = 0;
	for (const auto& [entity, voices] : m_impl->sources)
		count += (voices.main ? 1 : 0) + voices.oneShots.size();
	for (const PointVoice& point : m_impl->points)
		count += point.voice ? 1 : 0;
	return count;
}

AudioWorld* AudioWorld::getCurrent() {
	return s_current;
}

AudioWorld::CurrentScope::CurrentScope(AudioWorld* world) : m_previous(s_current) {
	s_current = world;
}

AudioWorld::CurrentScope::~CurrentScope() {
	s_current = m_previous;
}

// --- AudioSource (kullanıcı API'si): yalnızca istek bırakır, ses dünyası frame sonunda uygular ---

void AudioSource::play() {
	m_link.state = Detail::AudioSourceLink::State::Playing;
	m_link.restart = true;
	m_link.commanded = true;
}

void AudioSource::stop() {
	m_link.state = Detail::AudioSourceLink::State::Stopped;
	m_link.restart = false;
	m_link.stopOneShots = true;
	m_link.oneShots.clear();
	m_link.seek = -1.0f;
	m_link.time = 0.0f;
	m_link.commanded = true;
}

void AudioSource::pause() {
	if (m_link.state == Detail::AudioSourceLink::State::Playing)
		m_link.state = Detail::AudioSourceLink::State::Paused;
	m_link.commanded = true;
}

void AudioSource::resume() {
	if (m_link.state == Detail::AudioSourceLink::State::Paused)
		m_link.state = Detail::AudioSourceLink::State::Playing;
	m_link.commanded = true;
}

bool AudioSource::isPlaying() const {
	return m_link.state == Detail::AudioSourceLink::State::Playing;
}

void AudioSource::playOneShot(const AudioClip& oneShot, float volumeScale) {
	if (oneShot.getID().isValid())
		m_link.oneShots.push_back({ oneShot, volumeScale });
}

float AudioSource::getTime() const {
	return m_link.seek >= 0.0f ? m_link.seek : m_link.time;
}

void AudioSource::setTime(float seconds) {
	m_link.seek = std::max(finiteOr(seconds, 0.0f), 0.0f);
}

// --- Audio:: ---

void Audio::playClipAtPoint(const AudioClip& clip, const Vector3& position, float volume) {
	AudioWorld* world = AudioWorld::getCurrent();
	if (!world) {
		static bool warned = false;
		if (!warned) {
			warned = true;
			CATALYST_CORE_WARN("Audio::playClipAtPoint yalnızca oyun çalışırken (script'lerden) çalışır.");
		}
		return;
	}
	world->playClipAtPoint(clip.getID(), position, volume);
}

void Audio::setVolume(AudioGroup group, float volume) {
	AudioEngine::setVolume(group, volume);
}

float Audio::getVolume(AudioGroup group) {
	return AudioEngine::getVolume(group);
}
