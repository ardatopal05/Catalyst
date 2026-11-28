// Faz 3'ün geçici aydınlatması: tek directional ışık + ambient, Blinn-Phong (roadmap 3.6). Amaç normal, tangent ve
// uniform akışının doğru olduğunu kanıtlamak; PBR Faz 10'da. Bütün hesaplar linear uzayda, çıktı HDR render target'a.
//
// Not: #include edilen dosyalar henüz shader önbelleğinin anahtarına girmiyor (Faz 6); o yüzden cbuffer'lar
// her shader'da ayrı yazılıyor. C++ karşılıkları: Renderer/SceneRenderer.cpp (FrameUniforms, ObjectData),
// Renderer/Material.h (MaterialUniforms).

cbuffer Frame : register(b0, space0) {
	float4x4 u_ViewProjection;
	float4 u_CameraPosition;	// xyz
	float4 u_LightDirection;	// xyz: ışığın gittiği yön (normalize)
	float4 u_LightColor;		// rgb: linear renk * yoğunluk
	float4 u_AmbientColor;		// rgb: linear
};

cbuffer Material : register(b0, space1) {
	float4 u_BaseColor;			// linear
	float4 u_Emissive;			// rgb: linear
	float u_NormalScale;
	float u_Specular;
	float u_Shininess;
	float u_AlphaCutoff;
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

float4 PSMain(VSOutput input, bool isFrontFace : SV_IsFrontFace) : SV_Target {
	float4 albedo = u_AlbedoMap.Sample(u_Sampler, input.uv) * u_BaseColor;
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
			float3 n = u_NormalMap.Sample(u_Sampler, input.uv).xyz * 2.0 - 1.0;
			n.xy *= u_NormalScale;
			N = normalize(T * n.x + B * n.y + N * n.z);
		}
	}

	const float3 L = -u_LightDirection.xyz;
	const float3 V = normalize(u_CameraPosition.xyz - input.worldPosition);
	const float3 H = normalize(L + V);
	const float NdotL = saturate(dot(N, L));
	const float specular = NdotL > 0.0 ? pow(saturate(dot(N, H)), u_Shininess) * u_Specular : 0.0;

	const float3 emissive = u_EmissiveMap.Sample(u_Sampler, input.uv).rgb * u_Emissive.rgb;
	const float3 color = u_AmbientColor.rgb * albedo.rgb + (albedo.rgb * NdotL + specular) * u_LightColor.rgb + emissive;
	return float4(color, albedo.a);
}
