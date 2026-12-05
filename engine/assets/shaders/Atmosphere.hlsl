// Fiziksel atmosferin compute geçişleri (SkyRenderer'ın render graph'ında):
//   TransmittanceMain     : geçirgenlik LUT'u (atmosfer değişince)
//   MultiScatteringMain   : çoklu saçılma LUT'u (atmosfer değişince)
//   SkyViewMain           : kameranın yüksekliğinden görülen gökyüzü (frame başına)
//   SkyCaptureMain        : gökyüzü ışığının kaynağı olan küp (güneş değişince; mip'ler ayrı ayrı): yer seviyesinden
//                           hesaplanmış gökyüzü görünümü LUT'undan (SkyViewMain, yükseklik 0)
//   SkyCaptureTextureMain : HDR görüntüden (equirectangular) aynı küp
// Gökyüzünün parlaklığı güneşinkine bağlı: sonuçlar sunIlluminance ile çarpılır (güneşin atmosfer dışındaki ışığı).
#include "Atmosphere.hlsli"
#include "Cubemap.hlsli"

// SkyRenderer::AtmospherePush ile aynı düzen (128 bayt).
struct AtmospherePush {
	AtmosphereParams atmosphere;
	float4 sunDirection;	// xyz: güneşe doğru (normalize), w: gözlemcinin yüksekliği (km)
	float4 sunIlluminance;	// rgb: güneşin ışığı (π x "1 = beyaz" yoğunluk) x gökyüzü parlaklığı; HDR görüntüde parlaklık
	float4 output;			// x: çıktının kenarı (texel), y: HDR görüntünün dönüşü (radyan), z: HDR görüntünün mip'i
};
[[vk::push_constant]] ConstantBuffer<AtmospherePush> u_Push;

Texture2D<float4> u_Transmittance : register(t0, space0);
Texture2D<float4> u_MultiScattering : register(t1, space0);
Texture2D<float4> u_Equirect : register(t2, space0);
Texture2D<float4> u_SkyViewLut : register(t3, space0);	// SkyCaptureMain
SamplerState u_LinearClamp : register(s0, space0);
SamplerState u_EquirectSampler : register(s1, space0);	// yatayda tekrar, dikeyde kırpma
[[vk::image_format("rgba16f")]] RWTexture2D<float4> u_Lut : register(u0, space0);
[[vk::image_format("rgba16f")]] RWTexture2DArray<float4> u_Cube : register(u1, space0);

static const float IsotropicPhase = 1.0 / (4.0 * AtmospherePI);

float3 sampleTransmittance(float r, float mu) {
	return u_Transmittance.SampleLevel(u_LinearClamp, transmittanceUv(u_Push.atmosphere, r, mu), 0.0).rgb;
}

struct Scattering {
	float3 luminance;		// güneşin ışığı 1 iken saçılan ışık
	float3 multiScatterAs1;	// çoklu saçılma LUT'u için: ışığın 1 olduğu saçılmanın toplamı
};

// Işın boyunca saçılan ışık (enerjiyi koruyan adım integrali). multiScatterPass: çoklu saçılma LUT'unu üretirken
// (her yöne eşit faz, LUT'un kendisi okunmaz). groundLit: ışın yere çarparsa yerden yansıyan güneş ışığı eklenir.
Scattering integrate(float3 origin, float3 direction, float3 sunDirection, uint steps, bool multiScatterPass, bool groundLit) {
	const AtmosphereParams atmosphere = u_Push.atmosphere;
	Scattering result = (Scattering)0;
	const float bottom = atmosphere.radii.x;
	const float tBottom = raySphere(origin, direction, bottom);
	const float tTop = raySphere(origin, direction, atmosphere.radii.y);
	if (tTop < 0.0)
		return result;
	const float tMax = tBottom > 0.0 ? tBottom : tTop;
	const float dt = tMax / (float)steps;
	const float cosTheta = dot(direction, sunDirection);
	const float phaseR = rayleighPhase(cosTheta);
	const float phaseM = miePhase(atmosphere.mieExtinction.w, cosTheta);

	float3 throughput = 1.0;
	for (uint i = 0; i < steps; ++i) {
		const float t = ((float)i + 0.3) * dt;
		const float3 position = origin + direction * t;
		const float r = length(position);
		const float3 up = position / r;
		const Medium medium = sampleMedium(atmosphere, r - bottom);
		const float3 extinction = max(medium.extinction, 1e-7);
		const float3 stepTransmittance = exp(-medium.extinction * dt);
		const float sunCos = dot(up, sunDirection);
		const float earthShadow = raySphere(position, sunDirection, bottom) >= 0.0 ? 0.0 : 1.0;
		const float3 sunTransmittance = earthShadow * sampleTransmittance(r, sunCos);
		float3 source;
		if (multiScatterPass) {
			source = sunTransmittance * medium.scattering * IsotropicPhase;
			result.multiScatterAs1 += throughput * (medium.scattering - medium.scattering * stepTransmittance) / extinction;
		}
		else {
			const float3 multiScattering = u_MultiScattering.SampleLevel(u_LinearClamp, multiScatteringUv(atmosphere, r, sunCos), 0.0).rgb;
			source = sunTransmittance * (medium.rayleighScattering * phaseR + medium.mieScattering * phaseM) + multiScattering * medium.scattering;
		}
		result.luminance += throughput * (source - source * stepTransmittance) / extinction;
		throughput *= stepTransmittance;
	}
	if (groundLit && tBottom > 0.0) {
		const float3 position = origin + direction * tBottom;
		const float r = length(position);
		const float sunCos = dot(position / r, sunDirection);
		result.luminance += throughput * sampleTransmittance(r, sunCos) * saturate(sunCos) * atmosphere.radii.w / AtmospherePI;
	}
	return result;
}

float viewerRadius() {
	const AtmosphereParams atmosphere = u_Push.atmosphere;
	return clamp(atmosphere.radii.x + u_Push.sunDirection.w, atmosphere.radii.x + 0.001, atmosphere.radii.y - 0.01);
}

[numthreads(8, 8, 1)]
void TransmittanceMain(uint3 id : SV_DispatchThreadID) {
	if (any(id.xy >= TransmittanceLutSize))
		return;
	const AtmosphereParams atmosphere = u_Push.atmosphere;
	float r, mu;
	transmittanceParams(atmosphere, ((float2)id.xy + 0.5) / (float2)TransmittanceLutSize, r, mu);
	const float3 origin = float3(0.0, r, 0.0);
	const float3 direction = float3(sqrt(saturate(1.0 - mu * mu)), mu, 0.0);
	const float distance = max(raySphere(origin, direction, atmosphere.radii.y), 0.0);
	static const uint Steps = 40;
	const float dt = distance / (float)Steps;
	float3 opticalDepth = 0.0;
	for (uint i = 0; i < Steps; ++i) {
		const float3 position = origin + direction * (((float)i + 0.5) * dt);
		opticalDepth += sampleMedium(atmosphere, length(position) - atmosphere.radii.x).extinction * dt;
	}
	u_Lut[id.xy] = float4(exp(-opticalDepth), 1.0);
}

// Texel başına bir grup, gruptaki 64 thread küre üzerinde 64 yön.
groupshared float3 g_Luminance[64];
groupshared float3 g_MultiScatter[64];

[numthreads(1, 1, 64)]
void MultiScatteringMain(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
	const AtmosphereParams atmosphere = u_Push.atmosphere;
	const float2 uv = ((float2)group.xy + 0.5) / (float2)MultiScatteringLutSize;
	const float sunCos = fromSubUvToUnit(uv.x, MultiScatteringLutSize.x) * 2.0 - 1.0;
	const float r = lerp(atmosphere.radii.x + 0.01, atmosphere.radii.y - 0.01, saturate(fromSubUvToUnit(uv.y, MultiScatteringLutSize.y)));
	const float3 sunDirection = float3(sqrt(saturate(1.0 - sunCos * sunCos)), sunCos, 0.0);

	const float u = ((float)(index % 8) + 0.5) / 8.0;
	const float v = ((float)(index / 8) + 0.5) / 8.0;
	const float theta = 2.0 * AtmospherePI * u;
	const float phi = acos(1.0 - 2.0 * v);
	const float3 direction = float3(cos(theta) * sin(phi), cos(phi), sin(theta) * sin(phi));
	const Scattering scattering = integrate(float3(0.0, r, 0.0), direction, sunDirection, 20, true, true);
	g_Luminance[index] = scattering.luminance;
	g_MultiScatter[index] = scattering.multiScatterAs1;
	GroupMemoryBarrierWithGroupSync();
	for (uint stride = 32; stride > 0; stride >>= 1) {
		if (index < stride) {
			g_Luminance[index] += g_Luminance[index + stride];
			g_MultiScatter[index] += g_MultiScatter[index + stride];
		}
		GroupMemoryBarrierWithGroupSync();
	}
	if (index != 0)
		return;
	// Her yöne eşit faz: yönlerin ortalaması. Sonsuz saçılma dizisi: L / (1 - f).
	const float3 luminance = g_Luminance[0] / 64.0;
	const float3 multiScatter = g_MultiScatter[0] / 64.0 * IsotropicPhase * 4.0 * AtmospherePI;
	u_Lut[group.xy] = float4(luminance / max(1.0 - multiScatter, 1e-4), 1.0);
}

[numthreads(8, 8, 1)]
void SkyViewMain(uint3 id : SV_DispatchThreadID) {
	if (any(id.xy >= SkyViewLutSize))
		return;
	const float r = viewerRadius();
	float latitude, azimuth;
	skyViewParams(((float2)id.xy + 0.5) / (float2)SkyViewLutSize, r, u_Push.atmosphere.radii.x, latitude, azimuth);
	// Güneşin yatay açısı 0 olan çerçevede.
	const float3 direction = float3(cos(latitude) * cos(azimuth), sin(latitude), cos(latitude) * sin(azimuth));
	const float sunLatitude = asin(clamp(u_Push.sunDirection.y, -1.0, 1.0));
	const float3 sunDirection = float3(cos(sunLatitude), sin(sunLatitude), 0.0);
	const Scattering scattering = integrate(float3(0.0, r, 0.0), direction, sunDirection, 32, false, true);
	u_Lut[id.xy] = float4(scattering.luminance * u_Push.sunIlluminance.rgb, 1.0);
}

[numthreads(8, 8, 1)]
void SkyCaptureMain(uint3 id : SV_DispatchThreadID) {
	const uint size = (uint)u_Push.output.x;
	if (any(id.xy >= size))
		return;
	const float3 direction = normalize(cubeDirection(id.z, ((float2)id.xy + 0.5) / (float)size));
	const float2 uv = skyViewLutUv(direction, normalize(u_Push.sunDirection.xyz), viewerRadius(), u_Push.atmosphere.radii.x);
	u_Cube[id] = float4(u_SkyViewLut.SampleLevel(u_LinearClamp, uv, 0.0).rgb, 1.0);
}

// Yön -> equirectangular görüntünün uv'si (üst satır tepe), dönüş Y ekseni etrafında.
float2 equirectUv(float3 direction, float rotation) {
	const float s = sin(rotation);
	const float c = cos(rotation);
	const float3 d = float3(c * direction.x + s * direction.z, direction.y, -s * direction.x + c * direction.z);
	const float u = atan2(d.z, d.x) / (2.0 * AtmospherePI) + 0.5;
	const float v = acos(clamp(d.y, -1.0, 1.0)) / AtmospherePI;
	return float2(u, v);
}

[numthreads(8, 8, 1)]
void SkyCaptureTextureMain(uint3 id : SV_DispatchThreadID) {
	const uint size = (uint)u_Push.output.x;
	if (any(id.xy >= size))
		return;
	const float3 direction = normalize(cubeDirection(id.z, ((float2)id.xy + 0.5) / (float)size));
	const float3 color = u_Equirect.SampleLevel(u_EquirectSampler, equirectUv(direction, u_Push.output.y), u_Push.output.z).rgb;
	u_Cube[id] = float4(color * u_Push.sunIlluminance.rgb, 1.0);
}
