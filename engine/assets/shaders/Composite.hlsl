// HDR sahne görüntüsünü ekrana uygun hale getirir: pozlama -> ton eşleme (AgX, ACES ya da kırpma) -> linear -> sRGB
// -> renk bantlaşmasına karşı titreşim (dithering). Hedef 8 bit UNorm (swapchain ya da editörde gösterilen görüntü).
#include "Fullscreen.hlsli"

// SceneRenderer::CompositeParams ile aynı düzen.
struct PushData {
	float exposure;		// sabit çarpan (otomatik pozlamada 1)
	uint toneMapping;	// 0 AgX, 1 ACES, 2 yok (Environment::toneMapping)
	float2 padding;
};
[[vk::push_constant]] ConstantBuffer<PushData> u_Push;

Texture2D u_Source : register(t0, space0);
SamplerState u_Sampler : register(s0, space0);
// Görünümün pozlaması (Exposure.hlsl): x çarpan. Sabit pozlamada değeri 1 olan buffer.
StructuredBuffer<float4> u_Exposure : register(t1, space0);

FullscreenOutput VSMain(uint vertexId : SV_VertexID) {
	return fullscreenTriangle(vertexId);
}

// AgX (Troy Sobotka; Benjamin Wrensch'in polinom uydurması), canlı ("punchy") görünümüyle. Parlak renkler
// doygunluklarını kaybederek beyaza solar, renk tonları kaymaz. Girdi linear sRGB.
float3 agxContrast(float3 x) {
	const float3 x2 = x * x;
	const float3 x4 = x2 * x2;
	return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}

float3 toneMapAgX(float3 color) {
	const float3x3 inset = float3x3(
		0.842479062253094, 0.0423282422610123, 0.0423756549057051,
		0.0784335999999992, 0.878468636469772, 0.0784336,
		0.0792237451477643, 0.0791661274605434, 0.879142973793104);
	const float3x3 outset = float3x3(
		1.19687900512017, -0.0528968517574562, -0.0529716355144438,
		-0.0980208811401368, 1.15190312990417, -0.0980434501171241,
		-0.0990297440797205, -0.0989611768448433, 1.15107367264116);
	const float minEV = -12.47393;
	const float maxEV = 4.026069;
	color = mul(max(color, 1e-10), inset);
	color = (clamp(log2(color), minEV, maxEV) - minEV) / (maxEV - minEV);
	color = agxContrast(color);
	// Canlı görünüm (ASC CDL: üs 1.35, doygunluk 1.4): temel AgX oyun sahnelerinde soluk kalır.
	color = pow(max(color, 0.0), 1.35);
	const float luma = dot(color, float3(0.2126, 0.7152, 0.0722));
	color = luma + 1.4 * (color - luma);
	color = mul(color, outset);
	return pow(saturate(color), 2.2);	// ekran değeri -> linear (sonra sRGB'ye kodlanır)
}

// ACES (Stephen Hill'in RRT + ODT uydurması). Daha kontrastlı ve doygun. Girdi 1 / 0.6 ile ölçeklenir: orta gri
// AgX'tekine yakın parlaklıkta kalır.
float3 toneMapACES(float3 color) {
	const float3x3 input = float3x3(
		0.59719, 0.35458, 0.04823,
		0.07600, 0.90834, 0.01566,
		0.02840, 0.13383, 0.83777);
	const float3x3 output = float3x3(
		1.60475, -0.53108, -0.07367,
		-0.10208, 1.10813, -0.00605,
		-0.00327, -0.07276, 1.07602);
	color = mul(input, color / 0.6);
	const float3 a = color * (color + 0.0245786) - 0.000090537;
	const float3 b = color * (0.983729 * color + 0.4329510) + 0.238081;
	return saturate(mul(output, a / b));
}

// Piksele bağlı, sabit üçgen dağılımlı gürültü [-1, 1] (PCG hash): 8 bitlik çıktının basamakları görünmez olur.
uint pcgHash(uint value) {
	const uint state = value * 747796405u + 2891336453u;
	const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

float triangularNoise(uint2 pixel) {
	const uint seed = pcgHash(pixel.x + pcgHash(pixel.y));
	const float a = (float)(seed & 0xFFFFu) / 65535.0;
	const float b = (float)(seed >> 16) / 65535.0;
	return a + b - 1.0;
}

float4 PSMain(FullscreenOutput input) : SV_Target {
	const float3 hdr = u_Source.Sample(u_Sampler, input.uv).rgb * (u_Push.exposure * u_Exposure[0].x);
	float3 color;
	if (u_Push.toneMapping == 0)
		color = toneMapAgX(hdr);
	else if (u_Push.toneMapping == 1)
		color = toneMapACES(hdr);
	else
		color = saturate(hdr);
	const float3 encoded = linearToSRGB(color) + triangularNoise((uint2)input.position.xy) / 255.0;
	return float4(encoded, 1.0);
}
