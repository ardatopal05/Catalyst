// BRDF tablosu (128x128, RG16F): x bakış açısı (NdotV), y algısal pürüzlülük. Bir kez üretilir (SceneRenderer).
//   r: Σ G_vis * (1 - VdotH)^5    g: Σ G_vis      (G_vis = 4 V NdotL VdotH / NdotH, GGX önem örneklemesiyle)
// Yüzeyin bütün yönlerden yansıttığı oran (directional albedo): E = lerp(r, g, F0). g, F0 = 1'deki tek saçılmalı
// yansıma: 1 / g, mikro yüzeyler arasında birden çok kez sekerek kaybolan enerjiyi geri koyar (çok saçılma düzeltmesi).
#include "Brdf.hlsli"

static const uint Size = 128;
static const uint SampleCount = 1024;

[[vk::image_format("rg16f")]] RWTexture2D<float2> u_Lut : register(u0, space0);

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID) {
	if (any(id.xy >= Size))
		return;
	const float NdotV = ((float)id.x + 0.5) / (float)Size;
	const float perceptualRoughness = ((float)id.y + 0.5) / (float)Size;
	const float alpha = perceptualRoughness * perceptualRoughness;
	const float3 V = float3(sqrt(1.0 - NdotV * NdotV), 0.0, NdotV);

	float2 sum = 0.0;
	for (uint i = 0; i < SampleCount; ++i) {
		const float3 H = importanceSampleGGX(hammersley(i, SampleCount), alpha);
		const float VdotH = dot(V, H);
		const float3 L = 2.0 * VdotH * H - V;
		const float NdotL = saturate(L.z);
		if (NdotL <= 0.0)
			continue;
		const float NdotH = saturate(H.z);
		const float visibility = visibilitySmithGGX(NdotV, NdotL, alpha) * 4.0 * NdotL * saturate(VdotH) / max(NdotH, 1e-7);
		const float fresnel = pow(1.0 - saturate(VdotH), 5.0);
		sum += float2(visibility * fresnel, visibility);
	}
	u_Lut[id.xy] = sum / (float)SampleCount;
}
