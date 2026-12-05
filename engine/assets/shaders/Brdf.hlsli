// Fiziksel tabanlı yüzey modeli (metallic-roughness, glTF ile aynı): GGX dağılımı, yüksekliğe bağlı Smith görünürlüğü,
// Schlick Fresnel. Lit.hlsl ve BRDF tablosu (BrdfLut.hlsl) kullanır; gökyüzü ışığının (IBL) ön hesapları da bunlarla.
//
// Pürüzlülük iki biçimde: "algısal" pürüzlülük (materyaldeki Roughness, 0..1, eşit adımlar eşit görünür) ve
// alpha = algısal^2 (formüllerdeki).
#ifndef BRDF_HLSLI
#define BRDF_HLSLI

static const float PI = 3.14159265358979;
// Bunun altında parlama tek piksele sıkışır ve float hassasiyeti yetmez.
static const float MinPerceptualRoughness = 0.045;
// Metal olmayan yüzeylerin dik bakıştaki yansıması (kırılma indisi 1.5: plastik, taş, ahşap, boya).
static const float DielectricF0 = 0.04;

// GGX (Trowbridge-Reitz) normal dağılımı.
float distributionGGX(float NdotH, float alpha) {
	const float a2 = alpha * alpha;
	const float f = (NdotH * a2 - NdotH) * NdotH + 1.0;
	return a2 / (PI * f * f);
}

// Yüksekliğe bağlı Smith-GGX görünürlüğü: G / (4 NdotL NdotV) (Heitz 2014).
float visibilitySmithGGX(float NdotV, float NdotL, float alpha) {
	const float a2 = alpha * alpha;
	const float lambdaV = NdotL * sqrt((NdotV - NdotV * a2) * NdotV + a2);
	const float lambdaL = NdotV * sqrt((NdotL - NdotL * a2) * NdotL + a2);
	return 0.5 / max(lambdaV + lambdaL, 1e-7);
}

float3 fresnelSchlick(float3 f0, float VdotH) {
	const float f = pow(1.0 - VdotH, 5.0);
	return f + f0 * (1.0 - f);
}

// Düşük farklılıklı örnek dizisi (Hammersley).
float2 hammersley(uint index, uint count) {
	return float2((float)index / (float)count, (float)reversebits(index) * 2.3283064365386963e-10);
}

// GGX'e göre önem örneklemesi: normalin (0, 0, 1) olduğu uzayda yarı vektör.
float3 importanceSampleGGX(float2 u, float alpha) {
	const float phi = 2.0 * PI * u.x;
	const float cosTheta = sqrt((1.0 - u.y) / (1.0 + (alpha * alpha - 1.0) * u.y));
	const float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
	return float3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
}

#endif
