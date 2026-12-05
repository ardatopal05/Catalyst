// Sis ve hava perspektifinin geçişleri (FogRenderer'ın render graph'ında):
//   ScatteringMain        : hacimsel sisin ızgarası (froxel: ekranın 8x8 pikseli x 64 derinlik dilimi). Her hücrenin
//                           yoğunluğu ve saçtığı ışık: güneş (kaskatlı gölgeyle: ışık huzmeleri), nokta ve spot ışıklar
//                           (gölgeleriyle), ortam ışığı. Örnek noktası her frame hücrenin içinde kayar; önceki frame'in
//                           ızgarasıyla (kameranın hareketine göre yeniden izdüşürülerek) karıştırılır: zamansal yumuşatma
//   IntegrateMain         : ızgara kameradan uzağa birikir (her hücrede o derinliğe kadar saçılan ışık ve geçirgenlik)
//   VSMain + PSApply      : opak yüzeylere ve gökyüzüne uygulama (Fog.hlsli: fogAndAtmosphere), harmanlamayla
// Hava perspektifinin LUT'u: AerialPerspective.hlsl. Frame verisi ve gölge haritaları frame set'inden (space0); geçişlerin
// kendi kaynakları space1'de.
#include "SceneCommon.hlsli"
#include "Shadows.hlsli"
#include "Fog.hlsli"
#include "Fullscreen.hlsli"

// FogRenderer::FogPush ile aynı düzen (128 bayt).
struct FogPush {
	float4x4 previousViewProjection;	// önceki frame'in dünya -> kırpma uzayı
	float4 previousCamera;				// xyz: önceki frame'de kameranın konumu, w: önceki frame'in ağırlığı (0: geçmiş yok)
	float4 previousForward;				// xyz: önceki frame'de kameranın baktığı yön
	float4 jitter;						// xyz: örnek noktasının hücre içindeki kayması (-0.5 .. 0.5)
	uint4 grid;							// xyz: ızgaranın boyutu
};

[[vk::push_constant]] ConstantBuffer<FogPush> u_Fog;

Texture3D<float4> u_Source : register(t0, space1);			// ScatteringMain: önceki frame; IntegrateMain: bu frame'in ızgarası
Texture2D<float> u_SceneDepth : register(t3, space1);		// PSApply
[[vk::image_format("rgba16f")]] RWTexture3D<float4> u_Output : register(u0, space1);

static const float FogShadowBias = 1.5;	// texel: gölge haritasında ışığa doğru kaydırma

// Güneşin gölgesi (hücrenin noktasında; 2x2 karşılaştırma, bilinear). Yüzeylerdeki gibi kaskatlar ve sönme.
float fogSunShadow(float3 position, float viewDepth) {
	const float strength = u_DirectionalShadow.x;
	if (strength <= 0.0 || viewDepth >= u_ShadowOptions.x)
		return 1.0;
	const uint cascade = min(shadowCascade(viewDepth), ShadowCascadeCount - 1);
	const float3 receiver = position - u_LightDirection.xyz * (u_CascadeTexelSizes[cascade] * FogShadowBias);
	const float3 coordinates = shadowCoordinates(mul(u_CascadeMatrices[cascade], float4(receiver, 1.0)));
	const float size = u_DirectionalShadow.w;
	const float2 texel = coordinates.xy * size - 0.5;
	const float2 f = frac(texel);
	// Gather: x (0, 1), y (1, 1), z (1, 0), w (0, 0) komşuları.
	const float4 g = u_CascadeShadowMaps.GatherCmp(u_ShadowSampler, float3((floor(texel) + 1.0) / size, (float)cascade), saturate(coordinates.z));
	float visibility = lerp(lerp(g.w, g.z, f.x), lerp(g.x, g.y, f.x), f.y);
	visibility = lerp(visibility, 1.0, saturate((viewDepth - u_ShadowOptions.y) / max(u_ShadowOptions.x - u_ShadowOptions.y, 1e-4)));
	return lerp(1.0, visibility, strength);
}

// Spot/point ışığın gölgesi (tek karşılaştırma).
float fogLocalShadow(uint index, float3 position, float3 lightPosition, float distance) {
	const float4 params = u_LocalShadows[index].params;
	const float3 receiver = position + normalize(lightPosition - position) * (params.w * distance * FogShadowBias);
	uint face = 0;
	if (u_LocalShadows[index].extra.x > 0.5) {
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
	const float2 uv = clamp(rect.xy + saturate(coordinates.xy) * rect.zw, rect.xy + u_ShadowAtlasSize.y, rect.xy + rect.zw - u_ShadowAtlasSize.y);
	return lerp(1.0, u_ShadowAtlas.SampleCmpLevelZero(u_ShadowSampler, uv, saturate(coordinates.z)), params.x);
}

// Lit.hlsl'deki rangeAttenuation ile aynı.
float fogRangeAttenuation(float distance, float range) {
	const float x = distance / range;
	const float window = saturate(1.0 - x * x * x * x);
	return window * window / (1.0 + 25.0 * x * x);
}

[numthreads(8, 8, 1)]
void ScatteringMain(uint3 id : SV_DispatchThreadID) {
	if (any(id >= u_Fog.grid.xyz))
		return;
	const float3 grid = (float3)u_Fog.grid.xyz;
	const float3 cell = (float3)id + 0.5;
	const float3 jittered = cell + u_Fog.jitter.xyz;
	const float2 uv = jittered.xy / grid.xy;
	const float viewDepth = fogSliceDepth(jittered.z / grid.z);
	const FogRay ray = fogRay(uv);
	const float3 position = fogPosition(ray, viewDepth);

	const float extinction = fogDensityAt(position.y);
	float3 light = fogAmbient();
	if (any(u_LightColor.rgb > 0.0))
		light += u_LightColor.rgb * (FogPI * fogPhase(dot(ray.direction, -u_LightDirection.xyz)) * fogSunShadow(position, viewDepth));
	const uint localCount = min(u_LightCount.x, MaxLocalLights);
	for (uint i = 0; i < localCount; ++i) {
		const LocalLight local = u_Lights[i];
		const float3 toLight = local.position.xyz - position;
		const float distance = length(toLight);
		if (distance >= local.position.w || distance < 1e-4)
			continue;
		const float3 L = toLight / distance;
		float attenuation = fogRangeAttenuation(distance, local.position.w);
		if (local.color.w > 0.5)
			attenuation *= smoothstep(local.direction.w, local.parameters.x, dot(-L, local.direction.xyz));
		if (attenuation <= 0.0)
			continue;
		const uint shadow = (uint)(local.parameters.y + 0.5);
		if (shadow > 0)
			attenuation *= fogLocalShadow(shadow - 1, position, local.position.xyz, distance);
		light += local.color.rgb * (attenuation * FogPI * fogPhase(dot(ray.direction, L)));
	}
	float4 current = float4(light * u_FogColor.rgb * extinction, extinction);

	// Zamansal yumuşatma: hücrenin merkezi önceki frame'in ızgarasında.
	if (u_Fog.previousCamera.w > 0.0) {
		const FogRay centerRay = fogRay(cell.xy / grid.xy);
		const float3 center = fogPosition(centerRay, fogSliceDepth(cell.z / grid.z));
		const float4 clip = mul(u_Fog.previousViewProjection, float4(center, 1.0));
		if (clip.w > 1e-5) {
			const float2 previousUv = float2(clip.x / clip.w * 0.5 + 0.5, 0.5 - clip.y / clip.w * 0.5);
			const float previousDepth = dot(center - u_Fog.previousCamera.xyz, u_Fog.previousForward.xyz);
			const float coordinate = fogSliceCoordinate(previousDepth);
			if (all(previousUv >= 0.0) && all(previousUv <= 1.0) && previousDepth >= 0.0 && coordinate <= 1.0) {
				const float4 history = u_Source.SampleLevel(u_LinearClamp, float3(previousUv, coordinate), 0.0);
				current = lerp(current, history, u_Fog.previousCamera.w);
			}
		}
	}
	u_Output[id] = current;
}

[numthreads(8, 8, 1)]
void IntegrateMain(uint3 id : SV_DispatchThreadID) {
	if (any(id.xy >= u_Fog.grid.xy))
		return;
	const FogRay ray = fogRay(((float2)id.xy + 0.5) / (float2)u_Fog.grid.xy);
	const float lengthScale = 1.0 / ray.cosView;	// görüş derinliği -> ışının uzunluğu
	float3 scattered = 0.0;
	float transmittance = 1.0;
	float previousDepth = 0.0;
	for (uint z = 0; z < u_Fog.grid.z; ++z) {
		const float depth = fogSliceDepth((float)(z + 1) / (float)u_Fog.grid.z);
		const float stepLength = (depth - previousDepth) * lengthScale;
		previousDepth = depth;
		const float4 cell = u_Source.Load(int4(id.xy, z, 0));
		// Dilimin içinde enerjiyi koruyan integral (Hillaire 2015): saçılan ışık geçirgenlikle birlikte azalır.
		const float stepTransmittance = exp(-cell.a * stepLength);
		scattered += transmittance * (cell.rgb - cell.rgb * stepTransmittance) / max(cell.a, 1e-7);
		transmittance *= stepTransmittance;
		u_Output[uint3(id.xy, z)] = float4(scattered, transmittance);
	}
}

struct ApplyOutput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

ApplyOutput VSMain(uint vertexId : SV_VertexID) {
	const FullscreenOutput fullscreen = fullscreenTriangle(vertexId);
	ApplyOutput output;
	output.position = fullscreen.position;
	output.uv = fullscreen.uv;
	return output;
}

// Harmanlama: hedef = rgb + a x hedef.
float4 PSApply(ApplyOutput input) : SV_Target {
	const float depth = u_SceneDepth.Load(int3(input.position.xy, 0));
	const bool sky = depth <= 0.0;	// reverse-Z: hiçbir şey çizilmemiş
	return fogAndAtmosphere(input.uv, sky ? 0.0 : fogViewDepth(depth), sky);
}
