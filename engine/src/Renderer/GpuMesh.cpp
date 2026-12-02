#include "Renderer/GpuMesh.h"
#include "Core/Log/EngineLog.h"
#include "RHI/RHIDevice.h"

#include <mikktspace/mikktspace.h>

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>

using namespace Catalyst;

// --- AABB ---

AABB AABB::transformed(const glm::mat4& matrix) const {
	if (!isValid())
		return {};
	// Arvo'nun yöntemi: merkez dönüşür, yarı uzunluklar matrisin mutlak değeriyle.
	const glm::vec3 center = glm::vec3(matrix * glm::vec4(getCenter(), 1.0f));
	const glm::vec3 extents = getExtents();
	glm::vec3 newExtents(0.0f);
	for (int column = 0; column < 3; ++column)
		newExtents += glm::abs(glm::vec3(matrix[column])) * extents[column];
	return { center - newExtents, center + newExtents };
}

// --- MeshData ---

std::shared_ptr<const MeshSkin> MeshSkin::fromMeshData(const MeshData& data) {
	if (!data.isSkinned())
		return nullptr;
	auto skin = std::make_shared<MeshSkin>();
	skin->inverseBindMatrices = data.inverseBindMatrices;
	return skin;
}

std::shared_ptr<const CollisionMesh> CollisionMesh::fromMeshData(const MeshData& data) {
	auto mesh = std::make_shared<CollisionMesh>();
	mesh->positions.reserve(data.vertices.size());
	for (const Vertex& vertex : data.vertices)
		mesh->positions.push_back(vertex.position);
	mesh->indices = data.indices;
	return mesh;
}

void MeshData::computeBounds() {
	bounds = {};
	for (const Vertex& vertex : vertices)
		bounds.expand(vertex.position);
}

namespace {
	MeshData& meshOf(const SMikkTSpaceContext* context) { return *static_cast<MeshData*>(context->m_pUserData); }
	const Vertex& cornerOf(const SMikkTSpaceContext* context, int face, int vertex) {
		const MeshData& mesh = meshOf(context);
		return mesh.vertices[mesh.indices[static_cast<size_t>(face) * 3 + static_cast<size_t>(vertex)]];
	}
}

bool MeshData::generateTangents() {
	if (indices.size() < 3 || indices.size() % 3 != 0)
		return false;

	SMikkTSpaceInterface callbacks{};
	callbacks.m_getNumFaces = [](const SMikkTSpaceContext* context) { return static_cast<int>(meshOf(context).indices.size() / 3); };
	callbacks.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, const int) { return 3; };
	callbacks.m_getPosition = [](const SMikkTSpaceContext* context, float out[], const int face, const int vertex) {
		const glm::vec3& p = cornerOf(context, face, vertex).position;
		out[0] = p.x; out[1] = p.y; out[2] = p.z;
	};
	callbacks.m_getNormal = [](const SMikkTSpaceContext* context, float out[], const int face, const int vertex) {
		const glm::vec3& n = cornerOf(context, face, vertex).normal;
		out[0] = n.x; out[1] = n.y; out[2] = n.z;
	};
	callbacks.m_getTexCoord = [](const SMikkTSpaceContext* context, float out[], const int face, const int vertex) {
		const glm::vec2& uv = cornerOf(context, face, vertex).uv;
		out[0] = uv.x; out[1] = uv.y;
	};
	callbacks.m_setTSpaceBasic = [](const SMikkTSpaceContext* context, const float tangent[], const float sign, const int face, const int vertex) {
		MeshData& mesh = meshOf(context);
		Vertex& v = mesh.vertices[mesh.indices[static_cast<size_t>(face) * 3 + static_cast<size_t>(vertex)]];
		// MikkTSpace v'nin yukarı arttığını varsayar; bizim (glTF) UV'lerimizde v aşağı artar -> işaret ters.
		// Paylaşılan köşelerde son yazılan kazanır: dikiş (seam) köşeleri zaten ayrı olduğu için sonuç aynıdır.
		v.tangent = { tangent[0], tangent[1], tangent[2], -sign };
	};

	SMikkTSpaceContext context{};
	context.m_pInterface = &callbacks;
	context.m_pUserData = this;
	return genTangSpaceDefault(&context) != 0;
}

void MeshData::generateFlatNormals() {
	std::vector<Vertex> flat;
	flat.reserve(indices.size());
	for (size_t i = 0; i + 2 < indices.size(); i += 3) {
		Vertex a = vertices[indices[i]], b = vertices[indices[i + 1]], c = vertices[indices[i + 2]];
		const glm::vec3 cross = glm::cross(b.position - a.position, c.position - a.position);
		const float length = glm::length(cross);
		const glm::vec3 normal = length > 0.0f ? cross / length : glm::vec3(0.0f, 1.0f, 0.0f);
		a.normal = b.normal = c.normal = normal;
		flat.push_back(a);
		flat.push_back(b);
		flat.push_back(c);
	}
	vertices = std::move(flat);
	for (uint32_t i = 0; i < indices.size(); ++i)
		indices[i] = i;
}

// --- Primitive'ler ---

namespace {
	// Tek submesh'li veriyi tamamlar: sınırlar ve tangent'lar.
	MeshData finish(MeshData mesh) {
		mesh.submeshes = { { 0, static_cast<uint32_t>(mesh.indices.size()), 0 } };
		mesh.computeBounds();
		mesh.generateTangents();
		return mesh;
	}

	// (ring x segment) ızgarası için indeksler. Satır uzunluğu columns + 1 köşe. Kutup satırlarındaki dejenere
	// üçgenler atlanır.
	void gridIndices(MeshData& mesh, uint32_t rows, uint32_t columns, uint32_t baseVertex, bool topIsPole, bool bottomIsPole) {
		for (uint32_t row = 0; row < rows; ++row) {
			for (uint32_t column = 0; column < columns; ++column) {
				const uint32_t a = baseVertex + row * (columns + 1) + column;	// sol üst
				const uint32_t b = a + 1;										// sağ üst
				const uint32_t c = a + columns + 1;								// sol alt
				const uint32_t d = c + 1;										// sağ alt
				if (!(bottomIsPole && row == rows - 1))
					mesh.indices.insert(mesh.indices.end(), { c, d, b });
				if (!(topIsPole && row == 0))
					mesh.indices.insert(mesh.indices.end(), { b, a, c });
			}
		}
	}
}

MeshData Primitives::triangle() {
	MeshData mesh;
	const glm::vec3 normal(0.0f, 0.0f, 1.0f);
	mesh.vertices = {
		{ { -0.5f, -0.5f, 0.0f }, normal, { 0.0f, 1.0f } },
		{ {  0.5f, -0.5f, 0.0f }, normal, { 1.0f, 1.0f } },
		{ {  0.0f,  0.5f, 0.0f }, normal, { 0.5f, 0.0f } },
	};
	mesh.indices = { 0, 1, 2 };
	return finish(std::move(mesh));
}

MeshData Primitives::quad() {
	MeshData mesh;
	const glm::vec3 normal(0.0f, 0.0f, 1.0f);
	mesh.vertices = {
		{ { -0.5f, -0.5f, 0.0f }, normal, { 0.0f, 1.0f } },
		{ {  0.5f, -0.5f, 0.0f }, normal, { 1.0f, 1.0f } },
		{ {  0.5f,  0.5f, 0.0f }, normal, { 1.0f, 0.0f } },
		{ { -0.5f,  0.5f, 0.0f }, normal, { 0.0f, 0.0f } },
	};
	mesh.indices = { 0, 1, 2, 2, 3, 0 };
	return finish(std::move(mesh));
}

MeshData Primitives::cube() {
	// Her yüz: normal n, dışarıdan bakınca sağ (u) ve yukarı (v) eksenleri; u x v = n.
	struct Face { glm::vec3 n, u, v; };
	constexpr std::array<Face, 6> faces = { {
		{ {  1, 0, 0 }, { 0, 0, -1 }, { 0, 1,  0 } },
		{ { -1, 0, 0 }, { 0, 0,  1 }, { 0, 1,  0 } },
		{ { 0,  1, 0 }, { 1, 0,  0 }, { 0, 0, -1 } },
		{ { 0, -1, 0 }, { 1, 0,  0 }, { 0, 0,  1 } },
		{ { 0, 0,  1 }, { 1, 0,  0 }, { 0, 1,  0 } },
		{ { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1,  0 } },
	} };
	MeshData mesh;
	for (const Face& face : faces) {
		const auto base = static_cast<uint32_t>(mesh.vertices.size());
		const glm::vec3 center = face.n * 0.5f;
		mesh.vertices.push_back({ center - face.u * 0.5f - face.v * 0.5f, face.n, { 0.0f, 1.0f } });
		mesh.vertices.push_back({ center + face.u * 0.5f - face.v * 0.5f, face.n, { 1.0f, 1.0f } });
		mesh.vertices.push_back({ center + face.u * 0.5f + face.v * 0.5f, face.n, { 1.0f, 0.0f } });
		mesh.vertices.push_back({ center - face.u * 0.5f + face.v * 0.5f, face.n, { 0.0f, 0.0f } });
		mesh.indices.insert(mesh.indices.end(), { base, base + 1, base + 2, base + 2, base + 3, base });
	}
	return finish(std::move(mesh));
}

MeshData Primitives::plane(float size, uint32_t subdivisions, float uvTiling) {
	const uint32_t cells = std::max(subdivisions, 1u);
	MeshData mesh;
	mesh.vertices.reserve(static_cast<size_t>(cells + 1) * (cells + 1));
	// Satır 0 uzak kenar (-Z): yukarıdan bakınca görüntünün üstü.
	for (uint32_t row = 0; row <= cells; ++row) {
		for (uint32_t column = 0; column <= cells; ++column) {
			const float s = static_cast<float>(column) / static_cast<float>(cells);
			const float t = static_cast<float>(row) / static_cast<float>(cells);
			mesh.vertices.push_back({ { (s - 0.5f) * size, 0.0f, (t - 0.5f) * size }, { 0.0f, 1.0f, 0.0f }, { s * uvTiling, t * uvTiling } });
		}
	}
	gridIndices(mesh, cells, cells, 0, false, false);
	return finish(std::move(mesh));
}

MeshData Primitives::sphere(float radius, uint32_t segments, uint32_t rings) {
	segments = std::max(segments, 3u);
	rings = std::max(rings, 2u);
	MeshData mesh;
	for (uint32_t ring = 0; ring <= rings; ++ring) {
		const float v = static_cast<float>(ring) / static_cast<float>(rings);
		const float phi = glm::pi<float>() * v;	// 0: üst kutup
		for (uint32_t segment = 0; segment <= segments; ++segment) {
			const float u = static_cast<float>(segment) / static_cast<float>(segments);
			const float theta = glm::two_pi<float>() * u;	// 0: +Z, artınca +X'e doğru (dışarıdan bakınca sağa)
			const glm::vec3 normal(std::sin(phi) * std::sin(theta), std::cos(phi), std::sin(phi) * std::cos(theta));
			mesh.vertices.push_back({ normal * radius, normal, { u, v } });
		}
	}
	gridIndices(mesh, rings, segments, 0, true, true);
	return finish(std::move(mesh));
}

MeshData Primitives::capsule(float radius, float height, uint32_t segments, uint32_t hemisphereRings) {
	segments = std::max(segments, 3u);
	hemisphereRings = std::max(hemisphereRings, 1u);
	const float cylinder = std::max(height - 2.0f * radius, 0.0f);
	const float profileLength = glm::pi<float>() * radius + cylinder;	// üstten alta yay + silindir boyu

	MeshData mesh;
	// Satırlar: üst yarım küre (kutuptan ekvatora), sonra alt yarım küre (ekvatordan kutba). Ekvator iki kez yazılır:
	// aralarındaki şerit silindirdir.
	const uint32_t rows = 2 * hemisphereRings + 1;
	for (uint32_t row = 0; row <= rows; ++row) {
		const bool top = row <= hemisphereRings;
		const float local = top ? static_cast<float>(row) / static_cast<float>(hemisphereRings)
			: static_cast<float>(row - hemisphereRings - 1) / static_cast<float>(hemisphereRings);
		const float phi = top ? local * glm::half_pi<float>() : glm::half_pi<float>() + local * glm::half_pi<float>();
		const float yOffset = (top ? 0.5f : -0.5f) * cylinder;
		const float arc = radius * phi + (top ? 0.0f : cylinder);
		const float v = arc / profileLength;
		for (uint32_t segment = 0; segment <= segments; ++segment) {
			const float u = static_cast<float>(segment) / static_cast<float>(segments);
			const float theta = glm::two_pi<float>() * u;
			const glm::vec3 normal(std::sin(phi) * std::sin(theta), std::cos(phi), std::sin(phi) * std::cos(theta));
			mesh.vertices.push_back({ normal * radius + glm::vec3(0.0f, yOffset, 0.0f), normal, { u, v } });
		}
	}
	gridIndices(mesh, rows, segments, 0, true, true);
	return finish(std::move(mesh));
}

// --- GpuMesh (GPU) ---

const RHI::VertexLayout& GpuMesh::getVertexLayout() {
	static const RHI::VertexLayout layout = {
		{ RHI::ShaderDataType::Float3, "POSITION" },
		{ RHI::ShaderDataType::Float3, "NORMAL" },
		{ RHI::ShaderDataType::Float2, "TEXCOORD0" },
		{ RHI::ShaderDataType::Float4, "TANGENT" },
	};
	return layout;
}

const RHI::VertexLayout& GpuMesh::getSkinVertexLayout() {
	static const RHI::VertexLayout layout{
		{ RHI::ShaderDataType::UInt4, "BLENDINDICES" },
		{ RHI::ShaderDataType::Float4, "BLENDWEIGHT" },
	};
	return layout;
}

GpuMesh GpuMesh::create(RHI::Device& device, const MeshData& data, const std::string& name, RHI::RecreatePolicy recreatePolicy) {
	GpuMesh mesh;
	if (data.vertices.empty() || data.indices.empty()) {
		CATALYST_CORE_ERROR("Mesh '{0}': boş veri.", name);
		return mesh;
	}
	mesh.vertexBuffer = device.createBuffer(
		{ .size = data.vertices.size() * sizeof(Vertex), .usage = RHI::BufferUsage::Vertex, .recreatePolicy = recreatePolicy, .debugName = name + ".Vertices" },
		std::span<const Vertex>(data.vertices));
	mesh.indexBuffer = device.createBuffer(
		{ .size = data.indices.size() * sizeof(uint32_t), .usage = RHI::BufferUsage::Index, .recreatePolicy = recreatePolicy, .debugName = name + ".Indices" },
		std::span<const uint32_t>(data.indices));
	if (data.isSkinned()) {
		mesh.skinBuffer = device.createBuffer(
			{ .size = data.skin.size() * sizeof(SkinVertex), .usage = RHI::BufferUsage::Vertex, .recreatePolicy = recreatePolicy, .debugName = name + ".Skin" },
			std::span<const SkinVertex>(data.skin));
		mesh.skin = MeshSkin::fromMeshData(data);
	}
	mesh.vertexCount = static_cast<uint32_t>(data.vertices.size());
	mesh.indexCount = static_cast<uint32_t>(data.indices.size());
	mesh.indexType = RHI::IndexType::U32;
	mesh.submeshes = data.submeshes;
	if (mesh.submeshes.empty())
		mesh.submeshes = { { 0, mesh.indexCount, 0 } };
	mesh.bounds = data.bounds;
	if (!mesh.bounds.isValid()) {
		for (const Vertex& vertex : data.vertices)
			mesh.bounds.expand(vertex.position);
	}
	return mesh;
}

bool GpuMesh::upload(RHI::Device& device, const MeshData& data) const {
	if (data.vertices.size() != vertexCount || data.indices.size() != indexCount)
		return false;
	device.updateBuffer(vertexBuffer, std::as_bytes(std::span(data.vertices)));
	device.updateBuffer(indexBuffer, std::as_bytes(std::span(data.indices)));
	if (skinBuffer.isValid() && data.skin.size() == vertexCount)
		device.updateBuffer(skinBuffer, std::as_bytes(std::span(data.skin)));
	return true;
}

void GpuMesh::destroy(RHI::Device& device) {
	device.destroyBuffer(vertexBuffer);
	device.destroyBuffer(indexBuffer);
	device.destroyBuffer(skinBuffer);
	*this = {};
}
