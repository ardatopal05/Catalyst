// Gölge haritalarının çizimi (ShadowRenderer): yalnızca derinlik. Haritalar standart derinlikte (yakın 0, uzak 1).
//   VSMain / VSSkinned : normal ve skin'li mesh'ler (vertex düzeni Lit ile aynı: SceneCommon.hlsli)
//   PSMain             : boş (opak)
//   PSAlphaMask        : kesik saydamlık (AlphaMode::Mask): Lit materyalinin taban rengi texture'ının alfası
#include "SceneCommon.hlsli"

// Lit.hlsl'deki Material ile aynı düzen (materyalin kendi set'i bağlanır).
cbuffer Material : register(b0, space1) {
	float4 u_BaseColor;
	float4 u_EmissiveColor;
	float u_Metallic;
	float u_Roughness;
	float u_NormalScale;
	float u_OcclusionStrength;
	float u_EmissiveIntensity;
	float u_AlphaCutoff;
	float2 u_Tiling;
	uint u_Flags;
};
Texture2D u_AlbedoMap : register(t0, space1);
SamplerState u_Sampler : register(s0, space1);

struct ShadowObject {
	float4x4 model;				// skin'li çizimde kullanılmaz
	float4x4 viewProjection;	// haritanın (kaskat ya da atlas karesi)
};
[[vk::push_constant]] ConstantBuffer<ShadowObject> u_Shadow;

struct VSOutput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

// Girdiler okunmazsa derleyici atar ve vertex düzeni shader'la eşleşmez.
float touch(float3 normal, float4 tangent) {
	return normal.x * 0.0 + tangent.x * 0.0;
}

VSOutput VSMain(MeshVertex input) {
	VSOutput output;
	output.position = mul(u_Shadow.viewProjection, mul(u_Shadow.model, float4(input.position, 1.0)));
	output.uv = input.uv + touch(input.normal, input.tangent);
	return output;
}

VSOutput VSSkinned(SkinnedMeshVertex input) {
	VSOutput output;
	const float3 world = mul(skinMatrix(input.joints, input.weights), float4(input.position, 1.0));
	output.position = mul(u_Shadow.viewProjection, float4(world, 1.0));
	output.uv = input.uv + touch(input.normal, input.tangent);
	return output;
}

void PSMain(VSOutput input) {
}

void PSAlphaMask(VSOutput input) {
	const float alpha = u_AlbedoMap.Sample(u_Sampler, input.uv * u_Tiling).a * u_BaseColor.a;
	clip(alpha - u_AlphaCutoff);
}
