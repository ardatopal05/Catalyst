// Fiziksel tabanlı aydınlatma (metallic-roughness, glTF materyal modeliyle aynı): bir directional ışık + en fazla 16
// nokta/spot ışık + ortam ışığı (gökyüzünden ya da tek renk), gölgeleriyle (Shadows.hlsli); saydamlarda sis (Fog.hlsli). GGX, Smith görünürlüğü, Schlick Fresnel, çok saçılma düzeltmesi (BRDF tablosu), ince
// kabartmada parlama titremesine karşı pürüzlülük genişletme. Bütün hesaplar linear uzayda, çıktı HDR render target'a.
//
// Işık birimi "1 = beyaz": 1 yoğunluktaki ışığın dik vurduğu beyaz mat yüzey 1 parlaklıkta görünür (BRDF'ler π ile
// çarpılmış hesaplanır; ortam ışığı da aynı ölçekte).
//
// Sahne sözleşmesi (frame verisi, vertex düzeni, nesne verisi, skin): SceneCommon.hlsli. Materyal parametreleri (space1)
// elle eşlenmez: reflection'dan okunur (Renderer/GpuMaterial.h, MaterialLayout). Adında "Color" geçen parametreler renk
// olarak düzenlenir; u_Flags motora ayrılmıştır.
#include "SceneCommon.hlsli"
#include "Brdf.hlsli"
#include "Shadows.hlsli"
#include "Fog.hlsli"

cbuffer Material : register(b0, space1) {
	float4 u_BaseColor;			// linear; metallerde yansımanın rengi
	float4 u_EmissiveColor;		// rgb: linear
	float u_Metallic;			// 0: metal değil, 1: metal
	float u_Roughness;			// algısal pürüzlülük: 0 ayna gibi, 1 tamamen mat
	float u_NormalScale;
	float u_OcclusionStrength;	// ortam kapatma texture'ının etkisi
	float u_EmissiveIntensity;
	float u_AlphaCutoff;
	float2 u_Tiling;			// texture tekrarı (1, 1: bir kez). 8 bayta hizalı olmalı (GLSL std140): u_Flags'ten önce
	uint u_Flags;
};
Texture2D u_AlbedoMap : register(t0, space1);				// sRGB
Texture2D u_NormalMap : register(t1, space1);				// linear, tangent uzayı (+Y yukarı, glTF)
Texture2D u_EmissiveMap : register(t2, space1);				// sRGB
Texture2D u_MetallicRoughnessMap : register(t3, space1);	// linear: g pürüzlülük, b metallik (glTF)
Texture2D u_OcclusionMap : register(t4, space1);			// linear: r ortam kapatma (glTF)
SamplerState u_Sampler : register(s0, space1);

// Frame'in kaynakları (SceneRenderer'ın frame set'i): BRDF tablosu (BrdfLut.hlsl); gökyüzü ışığı ve linear sampler
// SceneCommon.hlsli'de.
Texture2D<float2> u_BrdfLut : register(t0, space0);

[[vk::push_constant]] ConstantBuffer<ObjectData> u_Object;

static const uint FlagNormalMap = 1;
static const uint FlagAlphaMask = 2;
static const uint FlagTransparent = 4;	// harmanlanan: sis burada (opaklara "Fog" pass'i uygular)

struct VSOutput {
	float4 position : SV_Position;
	float3 worldPosition : TEXCOORD1;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
};

VSOutput VSMain(MeshVertex input) {
	VSOutput output;
	const float4 world = mul(u_Object.model, float4(input.position, 1.0));
	output.position = mul(u_ViewProjection, world);
	output.worldPosition = world.xyz;
	output.normal = mul((float3x3)u_Object.normalMatrix, input.normal);
	output.tangent = float4(mul((float3x3)u_Object.model, input.tangent.xyz), input.tangent.w);
	output.uv = input.uv;
	return output;
}

// Skin'li mesh'ler: kemik matrisleri zaten dünya uzayında (u_Object yok).
VSOutput VSSkinned(SkinnedMeshVertex input) {
	const float3x4 skin = skinMatrix(input.joints, input.weights);
	VSOutput output;
	const float3 world = mul(skin, float4(input.position, 1.0));
	output.position = mul(u_ViewProjection, float4(world, 1.0));
	output.worldPosition = world;
	output.normal = mul((float3x3)skin, input.normal);
	output.tangent = float4(mul((float3x3)skin, input.tangent.xyz), input.tangent.w);
	output.uv = input.uv;
	return output;
}

// Yüzeyin ışıktan bağımsız özellikleri.
struct Surface {
	float3 N;
	float3 V;
	float NdotV;
	float3 diffuseColor;
	float3 f0;
	float alpha;
	float3 energyCompensation;	// çok saçılma: 1 + F0 (1 / E1 - 1)
};

// Bir ışığın katkısı: L yüzeyden ışığa (normalize), radiance ışığın yüzeye ulaşan rengi.
float3 shade(Surface surface, float3 L, float3 radiance) {
	const float NdotL = saturate(dot(surface.N, L));
	if (NdotL <= 0.0)
		return 0.0;
	const float3 H = normalize(L + surface.V);
	const float NdotH = saturate(dot(surface.N, H));
	const float LdotH = saturate(dot(L, H));
	const float D = distributionGGX(NdotH, surface.alpha);
	const float visibility = visibilitySmithGGX(surface.NdotV, NdotL, surface.alpha);
	const float3 F = fresnelSchlick(surface.f0, LdotH);
	const float3 specular = (PI * D * visibility) * F * surface.energyCompensation;
	return (surface.diffuseColor + specular) * radiance * NdotL;
}

// Menzile göre normalize zayıflama: ışığın merkezinde 1, menzilin sonunda yumuşakça 0 (yoğunluk menzilden bağımsız).
float rangeAttenuation(float distance, float range) {
	const float x = distance / range;
	const float window = saturate(1.0 - x * x * x * x);
	return window * window / (1.0 + 25.0 * x * x);
}

// Ekranda hızla değişen normaller (ince kabartma, uzaktaki eğri yüzeyler) parlamayı piksel piksel titretir: normalin
// piksel içindeki değişimi kadar pürüzlülük artırılır (Tokuyoshi ve Kaplanyan 2019).
float filterRoughness(float perceptualRoughness, float3 N) {
	const float3 du = ddx(N);
	const float3 dv = ddy(N);
	const float variance = 0.15 * (dot(du, du) + dot(dv, dv));
	const float alpha = perceptualRoughness * perceptualRoughness;
	const float alpha2 = saturate(alpha * alpha + min(2.0 * variance, 0.2));
	return sqrt(sqrt(alpha2));
}

// Ortam kapatmadan yansımanın kapatılması (Lagarde ve de Rousiers 2014).
float specularOcclusion(float NdotV, float occlusion, float alpha) {
	return saturate(pow(NdotV + occlusion, exp2(-16.0 * alpha - 1.0)) - 1.0 + occlusion);
}

float4 PSMain(VSOutput input, bool isFrontFace : SV_IsFrontFace) : SV_Target {
	const float2 uv = input.uv * u_Tiling;
	const float4 baseColor = u_AlbedoMap.Sample(u_Sampler, uv) * u_BaseColor;

	float3 N = normalize(input.normal);
	if (!isFrontFace)
		N = -N;	// çift taraflı materyallerin arka yüzü
	if ((u_Flags & FlagNormalMap) != 0) {
		// Gram-Schmidt: interpolasyondan sonra T, N'e tekrar dik yapılır. B = cross(N, T) * w (glTF).
		float3 T = input.tangent.xyz - N * dot(N, input.tangent.xyz);
		if (dot(T, T) > 1e-8) {
			T = normalize(T);
			const float3 B = cross(N, T) * input.tangent.w;
			float3 n = u_NormalMap.Sample(u_Sampler, uv).xyz * 2.0 - 1.0;
			n.xy *= u_NormalScale;
			N = normalize(T * n.x + B * n.y + N * n.z);
		}
	}
	const float4 metallicRoughness = u_MetallicRoughnessMap.Sample(u_Sampler, uv);
	const float occlusionSample = u_OcclusionMap.Sample(u_Sampler, uv).r;
	const float3 emissive = u_EmissiveMap.Sample(u_Sampler, uv).rgb * u_EmissiveColor.rgb * u_EmissiveIntensity;
	float perceptualRoughness = clamp(u_Roughness * metallicRoughness.g, MinPerceptualRoughness, 1.0);
	perceptualRoughness = filterRoughness(perceptualRoughness, N);	// türevler: piksel atılmadan önce
	if ((u_Flags & FlagAlphaMask) != 0)
		clip(baseColor.a - u_AlphaCutoff);

	Surface surface;
	surface.N = N;
	surface.V = normalize(u_CameraPosition.xyz - input.worldPosition);
	surface.NdotV = max(dot(N, surface.V), 1e-4);
	const float metallic = saturate(u_Metallic * metallicRoughness.b);
	surface.diffuseColor = baseColor.rgb * (1.0 - metallic);
	surface.f0 = lerp(DielectricF0.xxx, baseColor.rgb, metallic);
	surface.alpha = perceptualRoughness * perceptualRoughness;
	const float2 dfg = u_BrdfLut.SampleLevel(u_LinearClamp, float2(surface.NdotV, perceptualRoughness), 0.0);
	surface.energyCompensation = 1.0 + surface.f0 * (1.0 / max(dfg.y, 1e-4) - 1.0);

	// Gölgeler yüzeyin geometrik normaliyle (kabartma haritası gölgenin kaydırılmasını etkilemesin).
	const float3 geometricNormal = normalize(input.normal) * (isFrontFace ? 1.0 : -1.0);
	float3 color = 0.0;
	const float3 sunL = -u_LightDirection.xyz;
	if (any(u_LightColor.rgb > 0.0) && dot(N, sunL) > 0.0)	// ışığa arkası dönük yüzeyde gölge okunmaz
		color = shade(surface, sunL, u_LightColor.rgb * directionalShadow(input.worldPosition, geometricNormal, sunL));
	const uint localCount = min(u_LightCount.x, MaxLocalLights);
	for (uint i = 0; i < localCount; ++i) {
		const LocalLight light = u_Lights[i];
		const float3 toLight = light.position.xyz - input.worldPosition;
		const float distance = length(toLight);
		if (distance >= light.position.w || distance < 1e-5)
			continue;
		const float3 L = toLight / distance;
		float attenuation = rangeAttenuation(distance, light.position.w);
		if (light.color.w > 0.5)	// spot: koninin içinde, kenarlara doğru yumuşakça sönen
			attenuation *= smoothstep(light.direction.w, light.parameters.x, dot(-L, light.direction.xyz));
		const uint shadow = (uint)(light.parameters.y + 0.5);
		if (shadow > 0 && attenuation > 0.0 && dot(N, L) > 0.0)
			attenuation *= localShadow(shadow - 1, input.worldPosition, geometricNormal, light.position.xyz, L, distance);
		color += shade(surface, L, light.color.rgb * attenuation);
	}

	// Ortam ışığı. Yansıyan pay (E) yayılan ışıktan düşülür: enerji korunur.
	const float occlusion = lerp(1.0, occlusionSample, u_OcclusionStrength);
	const float3 E = lerp(dfg.xxx, dfg.yyy, surface.f0);
	const float3 ambientDiffuse = surface.diffuseColor * (1.0 - E) * occlusion;
	const float3 ambientSpecular = E * surface.energyCompensation * specularOcclusion(surface.NdotV, occlusion, surface.alpha);
	if (u_SkyParams.w > 0.5) {
		// Gökyüzünden (IBL): yayılan ışık normal yönünden, yansıma pürüzlülüğe göre bulanık küpten. Pürüzlü yüzeylerde
		// yansımanın en güçlü geldiği yön normale doğru kayar (Lagarde ve de Rousiers 2014).
		const float3 R = reflect(-surface.V, N);
		const float lobe = (1.0 - surface.alpha) * (sqrt(1.0 - surface.alpha) + surface.alpha);
		const float3 dominant = normalize(lerp(N, R, lobe));
		// Kabartma yüzeyin altına bakan yansımalar yüzeyin kendisince kapatılır.
		const float horizon = saturate(1.0 + 1.3 * dot(R, geometricNormal));
		const float3 reflection = u_SpecularEnvironment.SampleLevel(u_LinearClamp, dominant, perceptualRoughness * (SpecularMipCount - 1.0)).rgb;
		color += environmentDiffuse(N) * ambientDiffuse + reflection * (ambientSpecular * horizon * horizon);
	}
	else {
		// Her yönden aynı renkte gelen ışık (Environment::ambientColor).
		color += u_AmbientColor.rgb * (ambientDiffuse + ambientSpecular);
	}

	color += emissive;
	color *= shadowCascadeTint(input.worldPosition);	// debug görünümü (kapalıyken 1)
	if ((u_Flags & FlagTransparent) != 0)
		color = applyFog(color, input.position.xy, input.worldPosition);
	return float4(color, baseColor.a);
}
