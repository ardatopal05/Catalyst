// Editör: her nesne kendi entity kimliğini yazar (fareyle seçme). Hedef R32_UInt; 0 = boş piksel.
// SceneRenderer::renderEntityIds kullanır. Vertex girdileri Lit ile aynı (aynı vertex düzeni).
#include "SceneCommon.hlsli"

struct ObjectId {
	float4x4 model;
	uint id;	// entity + 1
};
[[vk::push_constant]] ConstantBuffer<ObjectId> u_Object;

struct VSOutput {
	float4 position : SV_Position;
	float unused : TEXCOORD0;
};

// Girdiler okunmazsa derleyici atar ve vertex düzeni shader'la eşleşmez.
float touch(float3 normal, float2 uv, float4 tangent) {
	return normal.x * 0.0 + uv.x * 0.0 + tangent.x * 0.0;
}

VSOutput VSMain(MeshVertex input) {
	VSOutput output;
	output.position = mul(u_ViewProjection, mul(u_Object.model, float4(input.position, 1.0)));
	output.unused = touch(input.normal, input.uv, input.tangent);
	return output;
}

VSOutput VSSkinned(SkinnedMeshVertex input) {
	VSOutput output;
	const float3 world = mul(skinMatrix(input.joints, input.weights), float4(input.position, 1.0));
	output.position = mul(u_ViewProjection, float4(world, 1.0));
	output.unused = touch(input.normal, input.uv, input.tangent);
	return output;
}

uint PSMain(VSOutput input) : SV_Target {
	return u_Object.id + (uint)input.unused;
}
