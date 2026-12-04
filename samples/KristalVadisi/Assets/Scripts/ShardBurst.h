#pragma once
#include <Catalyst/Script.h>
#include <vector>
using namespace Catalyst;

// Kristal toplanınca çıkan efekt (prefab): parçalar (çocuk nesneler) dışarı savrulur, döner ve küçülür; ışık söner.
// Süresi bitince nesne kendini siler.
class ShardBurst : public Behaviour {
public:
	CATALYST_MIN(0.1)
	float lifetime = 0.8f;
	float speed = 3.5f;
	float gravity = 12.0f;
	Entity flash;			// sönen nokta ışığı

	void onStart() override {
		const std::vector<Entity> children = getEntity().getChildren();
		const float count = static_cast<float>(children.size());
		for (size_t i = 0; i < children.size(); ++i) {
			if (children[i] == flash)
				continue;
			const float angle = (static_cast<float>(i) / count) * 2.0f * Mathf::PI + 0.4f;
			Shard shard;
			shard.entity = children[i];
			shard.velocity = Vector3(Mathf::cos(angle) * speed, 3.0f + static_cast<float>(i % 3), Mathf::sin(angle) * speed);
			shard.spin = Vector3(Mathf::sin(angle * 3.0f), 1.0f, Mathf::cos(angle * 2.0f)).normalized();
			shard.scale = children[i].getTransform().scale;
			m_shards.push_back(shard);
		}
		if (const Light* light = flash ? flash.getComponent<Light>() : nullptr)
			m_flashIntensity = light->intensity;
	}

	void onUpdate(Timestep ts) override {
		m_time += ts;
		const float life = Mathf::clamp01(m_time / lifetime);
		for (Shard& shard : m_shards) {
			Transform& transform = shard.entity.getTransform();
			shard.velocity.y -= gravity * ts;
			transform.position += shard.velocity * ts;
			transform.rotate(shard.spin, 540.0f * ts);
			transform.scale = shard.scale * (1.0f - life * life);
		}
		if (Light* light = flash ? flash.getComponent<Light>() : nullptr)
			light->intensity = m_flashIntensity * (1.0f - life);
		if (m_time >= lifetime)
			getScene().destroy(getEntity());
	}

private:
	struct Shard {
		Entity entity;
		Vector3 velocity;
		Vector3 spin;
		Vector3 scale;
	};
	std::vector<Shard> m_shards;
	float m_time = 0.0f;
	float m_flashIntensity = 0.0f;
};
