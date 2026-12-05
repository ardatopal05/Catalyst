// Gökyüzü (arka plan): opaklardan sonra, yalnızca hiçbir şeyin çizilmediği pikseller (derinlik testi: uzak düzlem).
//   PSAtmosphere : gökyüzü görünümü LUT'u (Atmosphere.hlsl, SkyViewMain) + güneş diski
//   PSTexture    : HDR görüntü (equirectangular), dönüşü ve parlaklığıyla
// Frame verisi (yönler, güneş, ayarlar): SceneCommon.hlsli.
#include "SceneCommon.hlsli"
#include "Atmosphere.hlsli"
#include "Fullscreen.hlsli"

Texture2D<float4> u_SkyView : register(t0, space1);		// PSAtmosphere
Texture2D<float4> u_Equirect : register(t1, space1);	// PSTexture
SamplerState u_SkyLinearClamp : register(s0, space1);
SamplerState u_EquirectSampler : register(s1, space1);	// yatayda tekrar, dikeyde kırpma

struct SkyOutput {
	float4 position : SV_Position;
	float2 clip : TEXCOORD0;
};

SkyOutput VSMain(uint vertexId : SV_VertexID) {
	const FullscreenOutput fullscreen = fullscreenTriangle(vertexId);
	SkyOutput output;
	output.position = fullscreen.position;	// z = 0: reverse-Z'de uzak düzlem
	output.clip = fullscreen.position.xy;
	return output;
}

// Pikselin dünya yönü: yakın ve uzak düzlemdeki noktalardan (perspektif ve ortografik için aynı).
float3 viewDirection(float2 clip) {
	const float4 nearPoint = mul(u_InverseViewProjection, float4(clip, 1.0, 1.0));
	const float4 farPoint = mul(u_InverseViewProjection, float4(clip, 1e-4, 1.0));
	return normalize(farPoint.xyz / farPoint.w - nearPoint.xyz / nearPoint.w);
}

// Yön -> equirectangular görüntünün uv'si (üst satır tepe), dönüş Y ekseni etrafında (Atmosphere.hlsl ile aynı).
float2 equirectUv(float3 direction, float rotation) {
	const float s = sin(rotation);
	const float c = cos(rotation);
	const float3 d = float3(c * direction.x + s * direction.z, direction.y, -s * direction.x + c * direction.z);
	return float2(atan2(d.z, d.x) / (2.0 * AtmospherePI) + 0.5, acos(clamp(d.y, -1.0, 1.0)) / AtmospherePI);
}

float3 atmosphereSky(float3 direction) {
	const float bottom = AtmosphereBottomRadius;
	const float r = bottom + max(u_SkyExtra.x, 0.001);
	float3 color = u_SkyView.SampleLevel(u_SkyLinearClamp, skyViewLutUv(direction, u_SunDirection.xyz, r, bottom), 0.0).rgb;

	// Güneş diski: kenara doğru kararan (limb darkening), yerin arkasında görünmez.
	const float cosAngle = dot(direction, u_SunDirection.xyz);
	const float edgeWidth = max(fwidth(cosAngle), 1e-7);	// türev: dallanmadan önce
	if (cosAngle > u_SunDirection.w && raySphere(float3(0.0, r, 0.0), direction, bottom) < 0.0) {
		const float radius = acos(clamp(u_SunDirection.w, -1.0, 1.0));
		const float x = saturate(acos(clamp(cosAngle, -1.0, 1.0)) / max(radius, 1e-5));
		const float mu = sqrt(saturate(1.0 - x * x));
		const float darkening = 1.0 - 0.6 * (1.0 - mu);
		// Kenar bir pikselde yumuşatılır (kenar titremesin).
		const float edge = saturate((cosAngle - u_SunDirection.w) / edgeWidth);
		color += u_SunDiskRadiance.rgb * darkening * edge;
	}
	return color;
}

float3 textureSky(float3 direction) {
	const float2 uv = equirectUv(direction, u_SkyParams.y);
	// Mip: pikselin kapladığı açı / görüntünün bir texel'inin açısı (yönün türevi atan2'nin dikişinde sıçramaz).
	const float pixelAngle = max(length(ddx(direction)), length(ddy(direction)));	// türevler dallanmadan önce alınmalı
	const float lod = log2(max(pixelAngle * u_SkyExtra.y / (2.0 * AtmospherePI), 1e-4));
	return u_Equirect.SampleLevel(u_EquirectSampler, uv, max(lod, 0.0)).rgb * u_SkyParams.z;
}

float4 PSAtmosphere(SkyOutput input) : SV_Target {
	return float4(atmosphereSky(viewDirection(input.clip)), 1.0);
}

float4 PSTexture(SkyOutput input) : SV_Target {
	return float4(textureSky(viewDirection(input.clip)), 1.0);
}
