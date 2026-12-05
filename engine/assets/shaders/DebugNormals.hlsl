// Debug görünümü: yüzeylerin dünya uzayındaki normalleri (n * 0.5 + 0.5) R10G10B10A2 hedefe. Render Grafiği panelinde
// "SceneNormals" seçilince çizilir; normal haritaları ve alfa kesme hesaba katılmaz.
#include "SceneCommon.hlsli"

[[vk::push_constant]] ConstantBuffer<ObjectData> u_Object;

struct VSOutput {
	float4 position : SV_Position;
	float3 normal : NORMAL;
	float unused : TEXCOORD0;
};

VSOutput VSMain(MeshVertex input) {
	VSOutput output;
	output.position = mul(u_ViewProjection, mul(u_Object.model, float4(input.position, 1.0)));
	output.normal = mul((float3x3)u_Object.normalMatrix, input.normal);
	output.unused = input.uv.x * 0.0 + input.tangent.x * 0.0;
	return output;
}

VSOutput VSSkinned(SkinnedMeshVertex input) {
	const float3x4 skin = skinMatrix(input.joints, input.weights);
	VSOutput output;
	output.position = mul(u_ViewProjection, float4(mul(skin, float4(input.position, 1.0)), 1.0));
	output.normal = mul((float3x3)skin, input.normal);
	output.unused = input.uv.x * 0.0 + input.tangent.x * 0.0;
	return output;
}

float4 PSMain(VSOutput input, bool isFrontFace : SV_IsFrontFace) : SV_Target {
	float3 N = normalize(input.normal);
	if (!isFrontFace)
		N = -N;
	return float4(N * 0.5 + 0.5 + input.unused, 1.0);
}
