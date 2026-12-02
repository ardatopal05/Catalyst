#include "Animation/AnimationSystem.h"
#include "Animation/AnimationClipData.h"
#include "Asset/AssetManager.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Renderer/GpuMesh.h"
#include "Scene/SceneData.h"
#include "Scene/SceneHost.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_set>

using namespace Catalyst;

namespace {
	constexpr uint32_t NoTarget = UINT32_MAX;

	std::shared_ptr<const AnimationClipData> clipData(UUID id) {
		AssetManager* assets = AssetManager::getCurrent();
		return assets && id.isValid() ? assets->getAnimationClip(id) : nullptr;
	}

	entt::entity findChild(const entt::registry& registry, entt::entity parent, std::string_view name) {
		for (entt::entity child = registry.get<RelationshipComponent>(parent).firstChild; child != entt::null;
			child = registry.get<RelationshipComponent>(child).nextSibling) {
			if (registry.get<NameComponent>(child).name == name)
				return child;
		}
		return entt::null;
	}

	// "Armature/Bone0" -> Animator'ın nesnesinden başlayarak alt nesneler (boş yol: kendisi).
	entt::entity resolvePath(const entt::registry& registry, entt::entity root, std::string_view path) {
		entt::entity entity = root;
		while (!path.empty() && entity != entt::null) {
			const size_t slash = path.find('/');
			entity = findChild(registry, entity, path.substr(0, slash));
			path = slash == std::string_view::npos ? std::string_view() : path.substr(slash + 1);
		}
		return entity;
	}

	void bind(const SceneData& data, entt::entity root, Detail::AnimatorLink::Track& track, const AnimationClipData& clip) {
		if (track.boundVersion == data.hierarchyVersion && track.targets.size() == clip.channels.size())
			return;
		track.targets.resize(clip.channels.size());
		for (size_t i = 0; i < clip.channels.size(); ++i) {
			const entt::entity target = resolvePath(data.registry, root, clip.channels[i].path);
			track.targets[i] = target != entt::null ? static_cast<uint32_t>(target) : NoTarget;
		}
		track.boundVersion = data.hierarchyVersion;
	}

	// Zamanı ilerletir; döngüde sarar, değilse uçta durur (false: bitti).
	bool advance(Detail::AnimatorLink::Track& track, float length, float delta) {
		track.time += delta;
		if (track.loop) {
			if (length > 0.0f) {
				track.time = std::fmod(track.time, length);
				if (track.time < 0.0f)
					track.time += length;
			}
			else {
				track.time = 0.0f;
			}
			return true;
		}
		if (track.time >= length && delta >= 0.0f) {
			track.time = length;
			return false;
		}
		if (track.time <= 0.0f && delta < 0.0f) {
			track.time = 0.0f;
			return false;
		}
		return true;
	}

	// Klibin o anki değerleri hedeflere, weight oranında (1: doğrudan).
	void apply(SceneData& data, const Detail::AnimatorLink::Track& track, const AnimationClipData& clip, float weight) {
		for (size_t i = 0; i < clip.channels.size() && i < track.targets.size(); ++i) {
			if (track.targets[i] == NoTarget)
				continue;
			const auto target = static_cast<entt::entity>(track.targets[i]);
			Transform* transform = data.registry.valid(target) ? data.registry.try_get<Transform>(target) : nullptr;
			if (!transform)
				continue;
			const AnimationChannel& channel = clip.channels[i];
			const glm::vec4 value = AnimationClipData::sample(channel, track.time);
			switch (channel.property) {
			case AnimationProperty::Position: {
				const Vector3 position(value.x, value.y, value.z);
				transform->position = weight >= 1.0f ? position : transform->position + (position - transform->position) * weight;
				break;
			}
			case AnimationProperty::Rotation: {
				const Quaternion rotation(value.x, value.y, value.z, value.w);
				transform->rotation = weight >= 1.0f ? rotation : Quaternion::slerp(transform->rotation, rotation, weight);
				break;
			}
			case AnimationProperty::Scale: {
				const Vector3 scale(value.x, value.y, value.z);
				transform->scale = weight >= 1.0f ? scale : transform->scale + (scale - transform->scale) * weight;
				break;
			}
			}
		}
	}

	void warnMissingClip(const Animator& animator, std::string_view name) {
		static std::unordered_set<std::string> warned;
		if (warned.insert(std::string(name)).second) {
			std::string available;
			for (const AnimationClip& clip : animator.clips)
				available += (available.empty() ? "" : ", ") + clip.getName();
			CATALYST_CORE_WARN("Animator.play: '{0}' adlı klip yok (Animator'ın klipleri: {1}).", name, available.empty() ? "yok" : available);
		}
	}
}

void AnimationSystem::update(Scene& scene, float deltaTime) {
	CATALYST_PROFILE_FUNCTION();
	SceneData& data = SceneHost::getData(scene);
	entt::registry& registry = data.registry;
	for (const entt::entity entity : registry.view<Animator>()) {
		Animator& animator = registry.get<Animator>(entity);
		Detail::AnimatorLink& link = getLink(animator);
		if (!isActiveInHierarchy(registry, entity)) {
			// Pasif nesnenin animasyonu durur; etkinleşince playOnStart yeniden.
			link.wasActive = false;
			link.playing = false;
			link.fading = false;
			link.previous = {};
			link.commanded = false;
			continue;
		}
		if (!link.wasActive) {
			link.wasActive = true;
			if (animator.playOnStart && !link.commanded && !link.playing && !animator.clips.empty())
				animator.play(animator.clips.front(), 0.0f, true);
		}
		link.commanded = false;
		if (!link.playing && !link.fading)
			continue;

		const std::shared_ptr<const AnimationClipData> current = clipData(link.current.clip);
		if (link.current.clip.isValid() && !current)
			continue;	// modeli yükleniyor
		const float delta = deltaTime * (std::isfinite(animator.speed) ? animator.speed : 1.0f);
		if (current && link.playing)
			link.playing = advance(link.current, current->length, delta);

		std::shared_ptr<const AnimationClipData> previous;
		float weight = 1.0f;
		if (link.fading) {
			link.fadeElapsed += deltaTime;
			weight = link.fadeDuration > 0.0f ? std::clamp(link.fadeElapsed / link.fadeDuration, 0.0f, 1.0f) : 1.0f;
			previous = clipData(link.previous.clip);
			if (previous)
				advance(link.previous, previous->length, delta);
		}
		if (previous) {
			bind(data, entity, link.previous, *previous);
			apply(data, link.previous, *previous, 1.0f);
		}
		if (current) {
			bind(data, entity, link.current, *current);
			apply(data, link.current, *current, weight);
		}
		if (link.fading && weight >= 1.0f) {
			link.fading = false;
			link.previous = {};
		}
	}
}

void AnimationSystem::computeSkinMatrices(const Scene& scene, const SkinnedMeshRenderer& renderer, const MeshSkin& skin, const glm::mat4& fallback,
	std::vector<glm::mat4>& out) {
	const SceneData& data = SceneHost::getData(scene);
	const uint32_t count = skin.getJointCount();
	out.resize(count);
	for (uint32_t joint = 0; joint < count; ++joint) {
		const Entity bone = joint < renderer.bones.size() ? renderer.bones[joint] : Entity();
		const WorldTransformComponent* world = nullptr;
		if (bone.getScene() == &scene && bone.isValid())
			world = data.registry.try_get<WorldTransformComponent>(SceneHost::getHandle(bone));
		out[joint] = world ? world->world * skin.inverseBindMatrices[joint] : fallback;
	}
}

// --- Animator (kullanıcı API'si) ---

void Animator::play(std::string_view clipName, float fadeSeconds, bool loop) {
	for (const AnimationClip& clip : clips) {
		if (clip.getName() == clipName) {
			play(clip, fadeSeconds, loop);
			return;
		}
	}
	m_link.commanded = true;
	warnMissingClip(*this, clipName);
}

void Animator::play(const AnimationClip& clip, float fadeSeconds, bool loop) {
	m_link.commanded = true;
	if (!clip.isValid()) {
		CATALYST_CORE_WARN("Animator.play: geçersiz klip.");
		return;
	}
	if (m_link.playing && m_link.current.clip == clip.getID()) {
		m_link.current.loop = loop;	// zaten çalıyor: kesmeden sürer
		return;
	}
	const bool fade = std::isfinite(fadeSeconds) && fadeSeconds > 0.0f;
	m_link.previous = fade && m_link.playing ? std::move(m_link.current) : Detail::AnimatorLink::Track{};
	m_link.fading = fade;
	m_link.fadeDuration = fade ? fadeSeconds : 0.0f;
	m_link.fadeElapsed = 0.0f;
	m_link.current = {};
	m_link.current.clip = clip.getID();
	m_link.current.loop = loop;
	m_link.current.time = speed < 0.0f ? clip.getLength() : 0.0f;
	m_link.playing = true;
}

void Animator::stop() {
	m_link.commanded = true;
	m_link.playing = false;
	m_link.fading = false;
	m_link.previous = {};
}

bool Animator::isPlaying() const {
	return m_link.playing;
}

bool Animator::isPlaying(std::string_view clipName) const {
	return m_link.playing && AnimationClip(m_link.current.clip).getName() == clipName;
}

AnimationClip Animator::getCurrentClip() const {
	return AnimationClip(m_link.current.clip);
}

float Animator::getTime() const {
	return m_link.current.time;
}

void Animator::setTime(float seconds) {
	m_link.current.time = std::isfinite(seconds) ? std::max(seconds, 0.0f) : 0.0f;
}

float Animator::getNormalizedTime() const {
	const float length = AnimationClip(m_link.current.clip).getLength();
	return length > 0.0f ? std::clamp(m_link.current.time / length, 0.0f, 1.0f) : 0.0f;
}
