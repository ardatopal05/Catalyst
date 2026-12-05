#include "Asset/ModelImporter.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"

#include <algorithm>
#include <cstring>
#include <execution>
#include <fstream>
#include <numeric>
#include <system_error>
#include <type_traits>

using namespace Catalyst;

namespace {
	constexpr char Magic[4] = { 'C', 'M', 'D', 'L' };

	struct SourceStamp {
		uint64_t size = 0;
		int64_t writeTime = 0;
		bool operator==(const SourceStamp&) const = default;
	};

	std::optional<SourceStamp> stampOf(const std::filesystem::path& source) {
		std::error_code ec;
		const uint64_t size = std::filesystem::file_size(source, ec);
		if (ec)
			return std::nullopt;
		const auto time = std::filesystem::last_write_time(source, ec);
		if (ec)
			return std::nullopt;
		return SourceStamp{ size, static_cast<int64_t>(time.time_since_epoch().count()) };
	}

	// --- İkili yazma/okuma (little endian, yalnızca bu makinede okunan önbellek) ---

	class Writer {
	public:
		explicit Writer(std::ofstream& stream) : m_stream(stream) {}
		template<typename T>
		void value(const T& value) {
			static_assert(std::is_trivially_copyable_v<T>);
			m_stream.write(reinterpret_cast<const char*>(&value), sizeof(T));
		}
		template<typename T>
		void array(const std::vector<T>& values) {
			static_assert(std::is_trivially_copyable_v<T>);
			value(static_cast<uint64_t>(values.size()));
			if (!values.empty())
				m_stream.write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(T)));
		}
		void string(const std::string& text) {
			value(static_cast<uint64_t>(text.size()));
			m_stream.write(text.data(), static_cast<std::streamsize>(text.size()));
		}
	private:
		std::ofstream& m_stream;
	};

	class Reader {
	public:
		explicit Reader(std::ifstream& stream) : m_stream(stream) {}
		bool ok() const { return static_cast<bool>(m_stream); }
		template<typename T>
		bool value(T& out) {
			static_assert(std::is_trivially_copyable_v<T>);
			m_stream.read(reinterpret_cast<char*>(&out), sizeof(T));
			return ok();
		}
		template<typename T>
		bool array(std::vector<T>& out) {
			uint64_t count = 0;
			if (!value(count) || count > (1ull << 32))
				return false;
			out.resize(static_cast<size_t>(count));
			if (count > 0)
				m_stream.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(count * sizeof(T)));
			return ok();
		}
		bool string(std::string& out) {
			uint64_t size = 0;
			if (!value(size) || size > (1ull << 20))
				return false;
			out.resize(static_cast<size_t>(size));
			m_stream.read(out.data(), static_cast<std::streamsize>(size));
			return ok();
		}
	private:
		std::ifstream& m_stream;
	};

	// ModelMaterial'ın string dışındaki alanları.
	struct MaterialRecord {
		glm::vec4 baseColorFactor;
		glm::vec3 emissiveFactor;
		float metallicFactor, roughnessFactor, normalScale, alphaCutoff, occlusionStrength, emissiveStrength;
		uint32_t alphaMode, doubleSided;
		int32_t baseColorImage, normalImage, emissiveImage, metallicRoughnessImage, occlusionImage;
	};

	// ModelNode'un string dışındaki alanları.
	struct NodeRecord {
		int32_t parent, mesh, skin;
		glm::vec3 translation;
		glm::vec4 rotation;
		glm::vec3 scale;
	};

	struct ChannelRecord {
		uint32_t property, interpolation;
	};

	void decodeImages(ModelData& model) {
		CATALYST_PROFILE_SCOPE("ModelImporter::DecodeImages");
		model.images.resize(model.encodedImages.size());
		std::vector<size_t> indices(model.encodedImages.size());
		std::iota(indices.begin(), indices.end(), size_t{ 0 });
		std::for_each(std::execution::par, indices.begin(), indices.end(), [&](size_t i) {
			if (model.encodedImages[i].empty())
				return;
			if (std::optional<Image> image = Image::loadFromMemory(model.encodedImages[i]))
				model.images[i] = std::move(*image);
		});
	}
}

bool ModelImporter::writeCache(const std::filesystem::path& cacheFile, const std::filesystem::path& source, const ModelData& model) {
	const std::optional<SourceStamp> stamp = stampOf(source);
	if (!stamp)
		return false;
	std::error_code ec;
	std::filesystem::create_directories(cacheFile.parent_path(), ec);
	std::filesystem::path temporary = cacheFile;
	temporary += ".tmp";
	{
		std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
		if (!stream)
			return false;
		Writer out(stream);
		stream.write(Magic, sizeof(Magic));
		out.value(CacheVersion);
		out.value(*stamp);

		out.value(static_cast<uint64_t>(model.meshes.size()));
		for (size_t i = 0; i < model.meshes.size(); ++i) {
			const MeshData& mesh = model.meshes[i];
			out.string(i < model.meshNames.size() ? model.meshNames[i] : std::string());
			out.array(mesh.vertices);
			out.array(mesh.indices);
			out.array(mesh.submeshes);
			out.value(mesh.bounds);
			out.array(mesh.skin);
			out.array(mesh.inverseBindMatrices);
		}
		out.value(static_cast<uint64_t>(model.materials.size()));
		for (const ModelMaterial& material : model.materials) {
			out.string(material.name);
			out.value(MaterialRecord{ material.baseColorFactor, material.emissiveFactor, material.metallicFactor, material.roughnessFactor,
				material.normalScale, material.alphaCutoff, material.occlusionStrength, material.emissiveStrength, static_cast<uint32_t>(material.alphaMode), material.doubleSided ? 1u : 0u,
				material.baseColorImage, material.normalImage, material.emissiveImage, material.metallicRoughnessImage, material.occlusionImage });
		}
		out.value(static_cast<uint64_t>(model.encodedImages.size()));
		for (size_t i = 0; i < model.encodedImages.size(); ++i) {
			out.string(i < model.imageNames.size() ? model.imageNames[i] : std::string());
			out.array(model.encodedImages[i]);
		}
		out.value(static_cast<uint64_t>(model.instances.size()));
		for (const ModelInstance& instance : model.instances) {
			out.value(instance.meshIndex);
			out.value(instance.transform);
			out.string(instance.name);
		}
		out.value(model.bounds);
		out.value(static_cast<uint64_t>(model.nodes.size()));
		for (const ModelNode& node : model.nodes) {
			out.string(node.name);
			out.value(NodeRecord{ node.parent, node.mesh, node.skin, node.translation, node.rotation, node.scale });
		}
		out.value(static_cast<uint64_t>(model.skins.size()));
		for (const ModelSkin& skin : model.skins) {
			out.string(skin.name);
			out.array(skin.joints);
		}
		out.value(static_cast<uint64_t>(model.animations.size()));
		for (const AnimationClipData& clip : model.animations) {
			out.string(clip.name);
			out.value(clip.length);
			out.value(static_cast<uint64_t>(clip.channels.size()));
			for (const AnimationChannel& channel : clip.channels) {
				out.string(channel.path);
				out.value(ChannelRecord{ static_cast<uint32_t>(channel.property), static_cast<uint32_t>(channel.interpolation) });
				out.array(channel.times);
				out.array(channel.values);
			}
		}
		if (!stream)
			return false;
	}
	std::filesystem::rename(temporary, cacheFile, ec);
	if (ec) {
		std::filesystem::remove(temporary, ec);
		return false;
	}
	return true;
}

std::optional<ModelData> ModelImporter::readCache(const std::filesystem::path& cacheFile, const std::filesystem::path& source) {
	CATALYST_PROFILE_FUNCTION();
	std::ifstream stream(cacheFile, std::ios::binary);
	if (!stream)
		return std::nullopt;
	Reader in(stream);
	char magic[4]{};
	stream.read(magic, sizeof(magic));
	uint32_t version = 0;
	SourceStamp stamp;
	if (!in.ok() || std::memcmp(magic, Magic, sizeof(Magic)) != 0 || !in.value(version) || version != CacheVersion || !in.value(stamp))
		return std::nullopt;
	if (stampOf(source) != stamp)
		return std::nullopt;	// kaynak değişmiş: yeniden import

	ModelData model;
	uint64_t count = 0;
	if (!in.value(count) || count > 100000)
		return std::nullopt;
	for (uint64_t i = 0; i < count; ++i) {
		MeshData mesh;
		std::string name;
		if (!in.string(name) || !in.array(mesh.vertices) || !in.array(mesh.indices) || !in.array(mesh.submeshes) || !in.value(mesh.bounds)
			|| !in.array(mesh.skin) || !in.array(mesh.inverseBindMatrices))
			return std::nullopt;
		model.meshNames.push_back(std::move(name));
		model.meshes.push_back(std::move(mesh));
	}
	if (!in.value(count) || count > 100000)
		return std::nullopt;
	for (uint64_t i = 0; i < count; ++i) {
		ModelMaterial material;
		MaterialRecord record{};
		if (!in.string(material.name) || !in.value(record))
			return std::nullopt;
		material.baseColorFactor = record.baseColorFactor;
		material.emissiveFactor = record.emissiveFactor;
		material.metallicFactor = record.metallicFactor;
		material.roughnessFactor = record.roughnessFactor;
		material.normalScale = record.normalScale;
		material.alphaCutoff = record.alphaCutoff;
		material.occlusionStrength = record.occlusionStrength;
		material.emissiveStrength = record.emissiveStrength;
		material.alphaMode = static_cast<AlphaMode>(record.alphaMode);
		material.doubleSided = record.doubleSided != 0;
		material.baseColorImage = record.baseColorImage;
		material.normalImage = record.normalImage;
		material.emissiveImage = record.emissiveImage;
		material.metallicRoughnessImage = record.metallicRoughnessImage;
		material.occlusionImage = record.occlusionImage;
		model.materials.push_back(std::move(material));
	}
	if (!in.value(count) || count > 100000)
		return std::nullopt;
	model.imageNames.resize(static_cast<size_t>(count));
	model.encodedImages.resize(static_cast<size_t>(count));
	for (uint64_t i = 0; i < count; ++i) {
		if (!in.string(model.imageNames[i]) || !in.array(model.encodedImages[i]))
			return std::nullopt;
	}
	if (!in.value(count) || count > 1000000)
		return std::nullopt;
	for (uint64_t i = 0; i < count; ++i) {
		ModelInstance instance;
		if (!in.value(instance.meshIndex) || !in.value(instance.transform) || !in.string(instance.name))
			return std::nullopt;
		model.instances.push_back(std::move(instance));
	}
	if (!in.value(model.bounds))
		return std::nullopt;
	if (!in.value(count) || count > 1000000)
		return std::nullopt;
	for (uint64_t i = 0; i < count; ++i) {
		ModelNode node;
		NodeRecord record{};
		if (!in.string(node.name) || !in.value(record))
			return std::nullopt;
		node.parent = record.parent;
		node.mesh = record.mesh;
		node.skin = record.skin;
		node.translation = record.translation;
		node.rotation = record.rotation;
		node.scale = record.scale;
		model.nodes.push_back(std::move(node));
	}
	if (!in.value(count) || count > 100000)
		return std::nullopt;
	for (uint64_t i = 0; i < count; ++i) {
		ModelSkin skin;
		if (!in.string(skin.name) || !in.array(skin.joints))
			return std::nullopt;
		model.skins.push_back(std::move(skin));
	}
	if (!in.value(count) || count > 100000)
		return std::nullopt;
	for (uint64_t i = 0; i < count; ++i) {
		AnimationClipData clip;
		uint64_t channels = 0;
		if (!in.string(clip.name) || !in.value(clip.length) || !in.value(channels) || channels > 1000000)
			return std::nullopt;
		for (uint64_t c = 0; c < channels; ++c) {
			AnimationChannel channel;
			ChannelRecord record{};
			if (!in.string(channel.path) || !in.value(record) || !in.array(channel.times) || !in.array(channel.values))
				return std::nullopt;
			channel.property = static_cast<AnimationProperty>(record.property);
			channel.interpolation = static_cast<AnimationInterpolation>(record.interpolation);
			clip.channels.push_back(std::move(channel));
		}
		model.animations.push_back(std::move(clip));
	}
	return model;
}

std::optional<ModelData> ModelImporter::import(const std::filesystem::path& source, const std::filesystem::path& cacheFile, std::string* error,
	bool* fromCache) {
	CATALYST_PROFILE_FUNCTION();
	if (fromCache)
		*fromCache = false;
	if (!cacheFile.empty()) {
		if (std::optional<ModelData> cached = readCache(cacheFile, source)) {
			decodeImages(*cached);
			if (fromCache)
				*fromCache = true;
			return cached;
		}
	}
	std::optional<ModelData> model = ModelLoader::loadGLTF(source, error);
	if (model && !cacheFile.empty() && !writeCache(cacheFile, source, *model))
		CATALYST_CORE_WARN("Model önbelleği yazılamadı: {0}", cacheFile.string());
	return model;
}
