// Aydınlatma: bir directional ışık + en fazla 16 nokta/spot ışık + ambient, Blinn-Phong.
// Bütün hesaplar linear uzayda, çıktı HDR render target'a.
//
// Not: #include edilen dosyalar shader önbelleğinin anahtarına ve hot reload'a girmiyor; o yüzden cbuffer'lar
// her shader'da ayrı yazılıyor. C++ karşılıkları: Renderer/SceneRenderer.cpp (FrameUniforms, ObjectData). Materyal
// parametreleri (space1) elle eşlenmez: reflection'dan okunur (Renderer/GpuMaterial.h, MaterialLayout). Adında "Color"
// geçen parametreler renk olarak düzenlenir; u_Flags motora ayrılmıştır.

struct LocalLight {
	float4 position;	// xyz, w: menzil
	float4 color;		// rgb: linear renk * yoğunluk, w: 0 nokta, 1 spot
	float4 direction;	// xyz: spot'un yönü (normalize), w: cos(dış yarım açı)
	float4 parameters;	// x: cos(iç yarım açı)
};
static const uint MaxLocalLights = 16;	// SceneRenderer::MaxLocalLights

cbuffer Frame : register(b0, space0) {
	float4x4 u_ViewProjection;
	float4 u_CameraPosition;	// xyz
	float4 u_LightDirection;	// xyz: directional ışığın gittiği yön (normalize)
	float4 u_LightColor;		// rgb: linear renk * yoğunluk (directional yoksa 0)
	float4 u_AmbientColor;		// rgb: linear
	uint4 u_LightCount;			// x: yerel (nokta/spot) ışık sayısı
	LocalLight u_Lights[MaxLocalLights];
};

cbuffer Material : register(b0, space1) {
	float4 u_BaseColor;			// linear
	float4 u_EmissiveColor;		// rgb: linear
	float u_NormalScale;
	float u_Specular;
	float u_Shininess;
	float u_AlphaCutoff;
	float2 u_Tiling;			// texture tekrarı (1, 1: bir kez). 8 bayta hizalı olmalı (GLSL std140): u_Flags'ten önce
	uint u_Flags;
};
Texture2D u_AlbedoMap : register(t0, space1);		// sRGB
Texture2D u_NormalMap : register(t1, space1);		// linear, tangent uzayı (+Y yukarı, glTF)
Texture2D u_EmissiveMap : register(t2, space1);		// sRGB
SamplerState u_Sampler : register(s0, space1);

struct ObjectData {
	float4x4 model;
	float4x4 normalMatrix;	// transpose(inverse(model)); ölçek eşit değilse normaller için gerekli
};
[[vk::push_constant]] ConstantBuffer<ObjectData> u_Object;

// Skin'li mesh'ler (SkinnedMeshRenderer, VSSkinned): eklem matrisleri dünya uzayında (kemiğin dünya matrisi x ters bağlama),
// eklem başına 3x4 satır satır. C++ karşılığı: Renderer/SceneRenderer.cpp (MaxJoints, skin buffer'ı).
static const uint MaxJoints = 256;
cbuffer Skin : register(b0, space2) {
	float4 u_Joints[MaxJoints * 3];
};

float3x4 jointMatrix(uint joint) {
	const uint i = min(joint, MaxJoints - 1) * 3;
	return float3x4(u_Joints[i], u_Joints[i + 1], u_Joints[i + 2]);
}

float3x4 skinMatrix(uint4 joints, float4 weights) {
	return jointMatrix(joints.x) * weights.x + jointMatrix(joints.y) * weights.y + jointMatrix(joints.z) * weights.z
		+ jointMatrix(joints.w) * weights.w;
}

static const uint FlagNormalMap = 1;
static const uint FlagAlphaMask = 2;

struct VSInput {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
};

struct VSOutput {
	float4 position : SV_Position;
	float3 worldPosition : TEXCOORD1;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
};

VSOutput VSMain(VSInput input) {
	VSOutput output;
	const float4 world = mul(u_Object.model, float4(input.position, 1.0));
	output.position = mul(u_ViewProjection, world);
	output.worldPosition = world.xyz;
	output.normal = mul((float3x3)u_Object.normalMatrix, input.normal);
	output.tangent = float4(mul((float3x3)u_Object.model, input.tangent.xyz), input.tangent.w);
	output.uv = input.uv;
	return output;
}

// Skin'li mesh'ler: ikinci vertex buffer'da eklemler ve ağırlıklar. Kemik matrisleri zaten dünya uzayında (u_Object yok).
struct VSSkinnedInput {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
	uint4 joints : BLENDINDICES;
	float4 weights : BLENDWEIGHT;
};

VSOutput VSSkinned(VSSkinnedInput input) {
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

// Blinn-Phong: L yüzeyden ışığa doğru (normalize), radiance ışığın yüzeye ulaşan rengi.
float3 shade(float3 N, float3 V, float3 L, float3 radiance, float3 albedo) {
	const float3 H = normalize(L + V);
	const float NdotL = saturate(dot(N, L));
	const float specular = NdotL > 0.0 ? pow(saturate(dot(N, H)), u_Shininess) * u_Specular : 0.0;
	return (albedo * NdotL + specular) * radiance;
}

// Menzile göre normalize zayıflama: ışığın merkezinde 1, menzilin sonunda yumuşakça 0 (yoğunluk menzilden bağımsız).
float rangeAttenuation(float distance, float range) {
	const float x = distance / range;
	const float window = saturate(1.0 - x * x * x * x);
	return window * window / (1.0 + 25.0 * x * x);
}

float4 PSMain(VSOutput input, bool isFrontFace : SV_IsFrontFace) : SV_Target {
	const float2 uv = input.uv * u_Tiling;
	float4 albedo = u_AlbedoMap.Sample(u_Sampler, uv) * u_BaseColor;
	if ((u_Flags & FlagAlphaMask) != 0)
		clip(albedo.a - u_AlphaCutoff);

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

	const float3 V = normalize(u_CameraPosition.xyz - input.worldPosition);
	float3 color = u_AmbientColor.rgb * albedo.rgb + shade(N, V, -u_LightDirection.xyz, u_LightColor.rgb, albedo.rgb);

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
		color += shade(N, V, L, light.color.rgb * attenuation, albedo.rgb);
	}

	const float3 emissive = u_EmissiveMap.Sample(u_Sampler, uv).rgb * u_EmissiveColor.rgb;
	color += emissive;
	return float4(color, albedo.a);
}
