// Hava perspektifi (FogRenderer, Atmosfer gökyüzünde): kameradan bakınca önündeki havanın saçtığı ışık ve geçirgenliği,
// ekrana hizalı 32x32 x 32 derinlik dilimi (dilim i'nin uzak kenarı: görüş derinliği ((i + 1) / 32)^2 x LUT'un mesafesi).
// Gökyüzüyle aynı atmosfer modeli (Atmosphere.hlsli; geçirgenlik ve çoklu saçılma LUT'ları SkyRenderer'dan). Uygulama:
// Fog.hlsli.
#include "SceneCommon.hlsli"
#include "Fog.hlsli"
#include "Atmosphere.hlsli"

// FogRenderer::AerialPerspectivePush ile aynı düzen (128 bayt).
struct AerialPerspectivePush {
	AtmosphereParams atmosphere;
	float4 sunIlluminance;	// rgb: güneşin ışığı (π x "1 = beyaz" yoğunluk) x gökyüzü parlaklığı, w: sahnenin bir metresi kaç km
	float4 sunDirection;	// xyz: güneşe doğru (normalize), w: kameranın yüksekliği (km)
	float4 params;			// x: LUT'un mesafesi (görüş derinliği, m)
};

[[vk::push_constant]] ConstantBuffer<AerialPerspectivePush> u_Air;

Texture2D<float4> u_Transmittance : register(t1, space1);
Texture2D<float4> u_MultiScattering : register(t2, space1);
[[vk::image_format("rgba16f")]] RWTexture3D<float4> u_Output : register(u0, space1);

float3 airTransmittance(float r, float mu) {
	return u_Transmittance.SampleLevel(u_LinearClamp, transmittanceUv(u_Air.atmosphere, r, mu), 0.0).rgb;
}

[numthreads(8, 8, 1)]
void AerialPerspectiveMain(uint3 id : SV_DispatchThreadID) {
	const uint size = (uint)u_AerialPerspective.z;
	if (any(id.xy >= size))
		return;
	const AtmosphereParams atmosphere = u_Air.atmosphere;
	const float bottom = atmosphere.radii.x;
	const FogRay ray = fogRay(((float2)id.xy + 0.5) / (float)size);
	const float3 sunDirection = u_Air.sunDirection.xyz;
	const float cosTheta = dot(ray.direction, sunDirection);
	const float phaseR = rayleighPhase(cosTheta);
	const float phaseM = miePhase(atmosphere.mieExtinction.w, cosTheta);
	// Atmosferde (km): gözlemci gezegenin merkezinin üstünde, kameranın yüksekliğinde.
	const float3 origin = float3(0.0, bottom + clamp(u_Air.sunDirection.w, 0.001, atmosphere.radii.y - bottom - 0.01), 0.0);
	const float kmPerMeter = u_Air.sunIlluminance.w;

	float3 luminance = 0.0;
	float3 throughput = 1.0;
	float previousT = 0.0;
	for (uint z = 0; z < size; ++z) {
		const float s = (float)(z + 1) / (float)size;
		const float t = s * s * u_Air.params.x / ray.cosView * kmPerMeter;	// ışının uzunluğu (km)
		const float dt = t - previousT;
		const float3 position = origin + ray.direction * (previousT + 0.5 * dt);
		previousT = t;
		const float r = length(position);
		const float3 up = position / r;
		const Medium medium = sampleMedium(atmosphere, max(r - bottom, 0.0));
		const float sunCos = dot(up, sunDirection);
		const float earthShadow = raySphere(position, sunDirection, bottom) >= 0.0 ? 0.0 : 1.0;
		const float3 sunTransmittance = earthShadow * airTransmittance(r, sunCos);
		const float3 multiScattering = u_MultiScattering.SampleLevel(u_LinearClamp, multiScatteringUv(atmosphere, r, sunCos), 0.0).rgb;
		const float3 source = sunTransmittance * (medium.rayleighScattering * phaseR + medium.mieScattering * phaseM) + multiScattering * medium.scattering;
		const float3 extinction = max(medium.extinction, 1e-7);
		const float3 stepTransmittance = exp(-medium.extinction * dt);
		luminance += throughput * (source - source * stepTransmittance) / extinction;
		throughput *= stepTransmittance;
		u_Output[uint3(id.xy, z)] = float4(luminance * u_Air.sunIlluminance.rgb, dot(throughput, 1.0 / 3.0));
	}
}
