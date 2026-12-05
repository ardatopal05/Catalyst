// Gökyüzünden gelen ışık (IBL): gökyüzü küpünden (SkyCapture) iki ön hesap. Yalnızca gökyüzü değişince çalışır.
//   SpecularFilterMain : pürüzlülüğe göre bulanıklaştırılmış yansıma küpü; mip m = pürüzlülük m / (mip sayısı - 1)
//                        (GGX önem örneklemesi, örneğin kapladığı açıya göre kaynağın mip'inden: filtreli önem örneklemesi)
//   DiffuseSHMain      : yayılan ışık için küresel harmonikler (L2, 9 katsayı), kosinüsle evrişilmiş ve π'ye bölünmüş:
//                        Lit.hlsl'de normal yönünde değerlendirilince "1 = beyaz" ölçeğinde ortam ışığı verir.
#include "Brdf.hlsli"
#include "Cubemap.hlsli"

// SkyRenderer::FilterPush ile aynı düzen.
struct FilterPush {
	uint outputSize;	// çıktı mip'inin kenarı
	uint sourceSize;	// kaynağın mip 0 kenarı
	float roughness;	// algısal pürüzlülük
	uint sampleCount;
	float shLod;		// küresel harmonikler için kaynağın okunan mip'i
	uint shSize;		// o mip'in kenarı
	float2 padding;
};
[[vk::push_constant]] ConstantBuffer<FilterPush> u_Push;

TextureCube<float4> u_Source : register(t0, space0);
SamplerState u_Sampler : register(s0, space0);
[[vk::image_format("rgba16f")]] RWTexture2DArray<float4> u_Output : register(u0, space0);
RWStructuredBuffer<float4> u_SH : register(u1, space0);

// Normalin etrafında dik iki eksen.
void tangentFrame(float3 N, out float3 T, out float3 B) {
	const float3 up = abs(N.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
	T = normalize(cross(up, N));
	B = cross(N, T);
}

[numthreads(8, 8, 1)]
void SpecularFilterMain(uint3 id : SV_DispatchThreadID) {
	const uint size = u_Push.outputSize;
	if (any(id.xy >= size))
		return;
	const float3 N = normalize(cubeDirection(id.z, ((float2)id.xy + 0.5) / (float)size));
	if (u_Push.sampleCount <= 1) {
		u_Output[id] = float4(u_Source.SampleLevel(u_Sampler, N, 0.0).rgb, 1.0);
		return;
	}
	float3 T, B;
	tangentFrame(N, T, B);
	const float alpha = max(u_Push.roughness * u_Push.roughness, 1e-3);
	// Kaynağın bir texel'inin katı açısı (mip 0).
	const float texelSolidAngle = 4.0 * PI / (6.0 * (float)u_Push.sourceSize * (float)u_Push.sourceSize);
	float3 sum = 0.0;
	float weight = 0.0;
	for (uint i = 0; i < u_Push.sampleCount; ++i) {
		// Bakış = normal = yansıma varsayımı (Karis 2013).
		const float3 h = importanceSampleGGX(hammersley(i, u_Push.sampleCount), alpha);
		const float3 H = T * h.x + B * h.y + N * h.z;
		const float NdotH = h.z;
		const float3 L = 2.0 * NdotH * H - N;
		const float NdotL = dot(N, L);
		if (NdotL <= 0.0)
			continue;
		// pdf (L için) = D * NdotH / (4 VdotH) = D / 4; örneğin kapladığı açı 1 / (N pdf).
		const float pdf = distributionGGX(NdotH, alpha) * 0.25;
		const float sampleSolidAngle = 1.0 / ((float)u_Push.sampleCount * pdf + 1e-6);
		const float lod = max(0.5 * log2(sampleSolidAngle / texelSolidAngle) + 1.0, 0.0);
		sum += u_Source.SampleLevel(u_Sampler, L, lod).rgb * NdotL;
		weight += NdotL;
	}
	u_Output[id] = float4(sum / max(weight, 1e-6), 1.0);
}

// Gerçel küresel harmonikler (L2) ve kosinüs evrişiminin π'ye bölünmüş katsayıları (1, 2/3, 1/4).
void shBasis(float3 d, out float basis[9]) {
	basis[0] = 0.282095;
	basis[1] = 0.488603 * d.y;
	basis[2] = 0.488603 * d.z;
	basis[3] = 0.488603 * d.x;
	basis[4] = 1.092548 * d.x * d.y;
	basis[5] = 1.092548 * d.y * d.z;
	basis[6] = 0.315392 * (3.0 * d.z * d.z - 1.0);
	basis[7] = 1.092548 * d.x * d.z;
	basis[8] = 0.546274 * (d.x * d.x - d.y * d.y);
}

static const uint SHThreads = 64;
groupshared float3 g_SH[SHThreads][9];
groupshared float g_Weight[SHThreads];

[numthreads(64, 1, 1)]
void DiffuseSHMain(uint index : SV_GroupIndex) {
	const uint size = u_Push.shSize;
	const uint texels = size * size * 6;
	float3 coefficients[9];
	for (uint c = 0; c < 9; ++c)
		coefficients[c] = 0.0;
	float weightSum = 0.0;
	for (uint t = index; t < texels; t += SHThreads) {
		const uint face = t / (size * size);
		const uint local = t % (size * size);
		const float2 uv = (float2((float)(local % size), (float)(local / size)) + 0.5) / (float)size;
		const float3 direction = normalize(cubeDirection(face, uv));
		const float weight = cubeTexelSolidAngle(uv, (float)size);
		const float3 radiance = u_Source.SampleLevel(u_Sampler, direction, u_Push.shLod).rgb;
		float basis[9];
		shBasis(direction, basis);
		for (uint k = 0; k < 9; ++k)
			coefficients[k] += radiance * (basis[k] * weight);
		weightSum += weight;
	}
	for (uint k = 0; k < 9; ++k)
		g_SH[index][k] = coefficients[k];
	g_Weight[index] = weightSum;
	GroupMemoryBarrierWithGroupSync();
	for (uint stride = SHThreads / 2; stride > 0; stride >>= 1) {
		if (index < stride) {
			for (uint k = 0; k < 9; ++k)
				g_SH[index][k] += g_SH[index + stride][k];
			g_Weight[index] += g_Weight[index + stride];
		}
		GroupMemoryBarrierWithGroupSync();
	}
	if (index != 0)
		return;
	// Ayrık katı açıların toplamı 4π'ye düzeltilir; kosinüs evrişimi / π.
	const float normalization = 4.0 * PI / max(g_Weight[0], 1e-6);
	static const float band[9] = { 1.0, 2.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0, 0.25, 0.25, 0.25, 0.25, 0.25 };
	for (uint k = 0; k < 9; ++k)
		u_SH[k] = float4(g_SH[0][k] * (normalization * band[k]), 0.0);
}
