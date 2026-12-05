// Gölgelerin okunması (Lit.hlsl): directional ışığın 4 kaskatı ve spot/point ışıkların gölge atlası (ShadowRenderer).
// Haritalar standart derinlikte (yakın 0, uzak 1); karşılaştırma sampler'ı LessOrEqual: 1 = aydınlık.
//
// Yumuşak kenar: 7x7 texel'lik çadır filtresi, donanımın 2x2 karşılaştırmalı filtresiyle 16 örnekte (Castaño 2013,
// "Shadow Mapping Summary"). Gölge sivilcesine (acne) karşı alıcı nokta yüzeyin normali boyunca ve ışığa doğru, bir texel'in
// dünya boyutuyla orantılı kaydırılır (normal offset); ayrıca haritalar eğime göre derinlik kaydırmasıyla çizilir.
#ifndef SHADOWS_HLSLI
#define SHADOWS_HLSLI
#include "SceneCommon.hlsli"

Texture2DArray<float> u_CascadeShadowMaps : register(t3, space0);
Texture2D<float> u_ShadowAtlas : register(t4, space0);
SamplerComparisonState u_ShadowSampler : register(s1, space0);

// Filtrenin 16 örneği: texel koordinatında taban (base), eksen başına 4 ofset ve ağırlık. Ağırlıkların toplamı 52 x 52.
struct ShadowTaps {
	float2 base;
	float4 offsetU, offsetV;
	float4 weightU, weightV;
};

ShadowTaps shadowTaps(float2 texel) {
	ShadowTaps taps;
	const float2 base = floor(texel + 0.5);
	const float s = texel.x + 0.5 - base.x;
	const float t = texel.y + 0.5 - base.y;
	taps.base = base - 0.5;
	taps.weightU = float4(5.0 * s - 6.0, 11.0 * s - 28.0, -(11.0 * s + 17.0), -(5.0 * s + 1.0));
	taps.weightV = float4(5.0 * t - 6.0, 11.0 * t - 28.0, -(11.0 * t + 17.0), -(5.0 * t + 1.0));
	taps.offsetU = float4((4.0 * s - 5.0) / taps.weightU.x - 3.0, (4.0 * s - 16.0) / taps.weightU.y - 1.0,
		-(7.0 * s + 5.0) / taps.weightU.z + 1.0, -s / taps.weightU.w + 3.0);
	taps.offsetV = float4((4.0 * t - 5.0) / taps.weightV.x - 3.0, (4.0 * t - 16.0) / taps.weightV.y - 1.0,
		-(7.0 * t + 5.0) / taps.weightV.z + 1.0, -t / taps.weightV.w + 3.0);
	return taps;
}

// Alıcının kaydırılmış konumu. texelSize: haritanın o noktadaki bir texel'inin dünya boyutu; L: yüzeyden ışığa.
float3 shadowReceiver(float3 position, float3 normal, float3 L, float texelSize, float bias, float normalBias) {
	const float NdotL = saturate(dot(normal, L));
	const float sinTheta = sqrt(saturate(1.0 - NdotL * NdotL));
	// Eğik yüzeyde filtrenin kapladığı alan ışıktan daha çok uzaklaşır: kaydırma eğimle büyür.
	return position + normal * (texelSize * normalBias * (0.5 + 2.0 * sinTheta)) + L * (texelSize * bias);
}

// Kırpma uzayı -> haritanın uv'si (üst satır 0) ve derinliği.
float3 shadowCoordinates(float4 clip) {
	const float3 ndc = clip.xyz / clip.w;
	return float3(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5, ndc.z);
}

float sampleCascade(uint cascade, float3 position, float3 normal, float3 L) {
	const float3 receiver = shadowReceiver(position, normal, L, u_CascadeTexelSizes[cascade], u_DirectionalShadow.y, u_DirectionalShadow.z);
	const float3 coordinates = shadowCoordinates(mul(u_CascadeMatrices[cascade], float4(receiver, 1.0)));
	const float size = u_DirectionalShadow.w;
	const ShadowTaps taps = shadowTaps(coordinates.xy * size);
	float sum = 0.0;
	[unroll] for (uint y = 0; y < 4; ++y) {
		[unroll] for (uint x = 0; x < 4; ++x) {
			const float2 uv = (taps.base + float2(taps.offsetU[x], taps.offsetV[y])) / size;
			// SampleCmp (örtük LOD): haritanın tek mip'i var, sonuç SampleCmpLevelZero ile aynı. GLSL'de dizi gölge
			// haritasının textureLod'u yok; LevelZero yavaş textureGrad'e çevrilir.
			sum += taps.weightU[x] * taps.weightV[y] * u_CascadeShadowMaps.SampleCmp(u_ShadowSampler, float3(uv, (float)cascade), coordinates.z);
		}
	}
	return sum / 2704.0;
}

// Görüş derinliğine göre kaskat (son kaskatın ötesi: ShadowCascadeCount).
uint shadowCascade(float viewDepth) {
	uint cascade = 0;
	[unroll] for (uint i = 0; i < ShadowCascadeCount; ++i) {
		if (viewDepth > u_CascadeSplits[i])
			cascade = i + 1;
	}
	return cascade;
}

// Directional ışığın görünürlüğü (1 aydınlık, 0 gölgede). normal: yüzeyin geometrik normali; L: ışığa doğru.
float directionalShadow(float3 position, float3 normal, float3 L) {
	const float strength = u_DirectionalShadow.x;
	if (strength <= 0.0)
		return 1.0;
	const float viewDepth = dot(position - u_CameraPosition.xyz, u_CameraForward.xyz);
	if (viewDepth >= u_ShadowOptions.x)
		return 1.0;
	const uint cascade = min(shadowCascade(viewDepth), ShadowCascadeCount - 1);
	float visibility = sampleCascade(cascade, position, normal, L);
	// Kaskatın son kısmında bir sonrakine yumuşak geçiş (sınır çizgisi görünmesin).
	if (cascade + 1 < ShadowCascadeCount) {
		const float start = cascade == 0 ? 0.0 : u_CascadeSplits[cascade - 1];
		const float end = u_CascadeSplits[cascade];
		const float band = (end - start) * u_ShadowOptions.z;
		const float blend = saturate((viewDepth - (end - band)) / max(band, 1e-4));
		if (blend > 0.0)
			visibility = lerp(visibility, sampleCascade(cascade + 1, position, normal, L), blend);
	}
	// Gölge mesafesinin sonunda söner.
	visibility = lerp(visibility, 1.0, saturate((viewDepth - u_ShadowOptions.y) / max(u_ShadowOptions.x - u_ShadowOptions.y, 1e-4)));
	return lerp(1.0, visibility, strength);
}

// Debug (Işıklandırma > Gölge kaskatları): pikselin kaskatının rengi; kaskatların dışında 1.
float3 shadowCascadeTint(float3 position) {
	if (u_ShadowOptions.w < 0.5 || u_DirectionalShadow.x <= 0.0)
		return 1.0;
	const float viewDepth = dot(position - u_CameraPosition.xyz, u_CameraForward.xyz);
	if (viewDepth >= u_ShadowOptions.x)
		return 1.0;
	static const float3 tints[ShadowCascadeCount] = { float3(1.0, 0.35, 0.35), float3(0.35, 1.0, 0.35), float3(0.4, 0.55, 1.0), float3(1.0, 0.9, 0.3) };
	return tints[min(shadowCascade(viewDepth), ShadowCascadeCount - 1)];
}

// Spot/point ışığın görünürlüğü. index: u_LocalShadows'taki sırası; lightPosition: ışığın konumu; L: ışığa doğru.
float localShadow(uint index, float3 position, float3 normal, float3 lightPosition, float3 L, float distance) {
	const float4 params = u_LocalShadows[index].params;
	const float3 receiver = shadowReceiver(position, normal, L, params.w * distance, params.y, params.z);
	uint face = 0;
	if (u_LocalShadows[index].extra.x > 0.5) {
		// Point: ışıktan alıcıya yönün baskın ekseni küpün yüzünü seçer.
		const float3 d = receiver - lightPosition;
		const float3 a = abs(d);
		if (a.x >= a.y && a.x >= a.z)
			face = d.x >= 0.0 ? 0 : 1;
		else if (a.y >= a.z)
			face = d.y >= 0.0 ? 2 : 3;
		else
			face = d.z >= 0.0 ? 4 : 5;
	}
	const float3 coordinates = shadowCoordinates(mul(u_LocalShadows[index].matrices[face], float4(receiver, 1.0)));
	const float4 rect = u_LocalShadows[index].rects[face];
	const float size = u_ShadowAtlasSize.x;
	const float inverseSize = u_ShadowAtlasSize.y;
	// Filtre haritanın içinde kalsın (komşu haritalara taşmasın): kenardan bir texel içeride sınırlanır.
	const float2 low = rect.xy + inverseSize;
	const float2 high = rect.xy + rect.zw - inverseSize;
	const ShadowTaps taps = shadowTaps((rect.xy + saturate(coordinates.xy) * rect.zw) * size);
	float sum = 0.0;
	[unroll] for (uint y = 0; y < 4; ++y) {
		[unroll] for (uint x = 0; x < 4; ++x) {
			const float2 uv = clamp((taps.base + float2(taps.offsetU[x], taps.offsetV[y])) * inverseSize, low, high);
			sum += taps.weightU[x] * taps.weightV[y] * u_ShadowAtlas.SampleCmpLevelZero(u_ShadowSampler, uv, coordinates.z);
		}
	}
	return lerp(1.0, sum / 2704.0, params.x);
}

#endif
