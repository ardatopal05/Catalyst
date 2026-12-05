// Sahne shader'larının ortak sözleşmesi: frame verisi (set 0), standart vertex düzeni, nesne verisi (push constant)
// ve skin'li mesh'lerin eklemleri (set 2). Materyal shader'ları bunu içerir: #include "SceneCommon.hlsli"
// C++ karşılıkları: Renderer/SceneRenderer.h (FrameUniforms, LocalLightData, ObjectData, MaxLocalLights, MaxJoints).
// Frame set'i (space0): b0 Frame, t0 BRDF tablosu (Lit.hlsl), t1 yansıma küpü, t2 küresel harmonikler, t3 kaskatlar ve t4
// gölge atlası (Shadows.hlsli), t5 sis hacmi ve t6 hava perspektifi (Fog.hlsli), s0 linear sampler, s1 gölge karşılaştırma
// sampler'ı.
//
// Derinlik ters çevrilmiştir (reverse-Z): u_ViewProjection yakın düzlemi 1'e, uzak düzlemi 0'a götürür.
#ifndef SCENE_COMMON_HLSLI
#define SCENE_COMMON_HLSLI

struct LocalLight {
	float4 position;	// xyz, w: menzil
	float4 color;		// rgb: linear renk * yoğunluk, w: 0 nokta, 1 spot
	float4 direction;	// xyz: spot'un yönü (normalize), w: cos(dış yarım açı)
	float4 parameters;	// x: cos(iç yarım açı), y: gölgesinin u_LocalShadows'taki sırası + 1 (0: gölgesiz)
};
static const uint MaxLocalLights = 16;

// Spot ve point ışıkların gölgesi (ShadowRenderer::LocalShadowData). Haritaları gölge atlasında (Shadows.hlsli).
struct LocalShadow {
	float4x4 matrices[6];	// dünya -> haritanın kırpma uzayı; spot: [0], point: küpün yüzleri (+X, -X, +Y, -Y, +Z, -Z)
	float4 rects[6];		// haritaların atlastaki yeri (uv): xy sol üst köşe, zw boyut
	float4 params;			// x: güç, y: bias, z: normal bias, w: ışıktan 1 birim uzakta bir texel'in dünya boyutu
	float4 extra;			// x: 0 spot, 1 point
};
static const uint ShadowCascadeCount = 4;
static const uint MaxLocalShadows = 16;

cbuffer Frame : register(b0, space0) {
	float4x4 u_ViewProjection;
	float4 u_CameraPosition;	// xyz
	float4 u_LightDirection;	// xyz: directional ışığın gittiği yön (normalize)
	float4 u_LightColor;		// rgb: linear renk * yoğunluk (directional yoksa 0)
	float4 u_AmbientColor;		// rgb: linear
	uint4 u_LightCount;			// x: yerel (nokta/spot) ışık sayısı
	LocalLight u_Lights[MaxLocalLights];
	float4x4 u_InverseViewProjection;	// ekran -> dünya (gökyüzünün yönleri)
	float4 u_SunDirection;		// xyz: güneşe doğru (normalize), w: cos(güneş diskinin yarıçapı)
	float4 u_SunDiskRadiance;	// rgb: güneş diskinin parlaklığı (atmosferden geçmiş; güneş yoksa 0)
	float4 u_SkyParams;			// x: gökyüzü (0 renk, 1 atmosfer, 2 HDR görüntü), y: görüntünün dönüşü (radyan), z: parlaklık, w: 1 = ışık gökyüzünden (IBL)
	float4 u_SkyExtra;			// x: kameranın yüksekliği (km), y: HDR görüntünün genişliği (texel)
	float4 u_CameraForward;		// xyz: kameranın baktığı yön
	// Directional ışığın kaskatlı gölgesi (Shadows.hlsli; ShadowRenderer::ShadowUniforms).
	float4x4 u_CascadeMatrices[ShadowCascadeCount];	// dünya -> kaskatın kırpma uzayı
	float4 u_CascadeSplits;		// kaskatların kameradan uzak sınırı (görüş derinliği)
	float4 u_CascadeTexelSizes;	// kaskatların bir texel'inin dünya boyutu
	float4 u_DirectionalShadow;	// x: güç (0: gölge yok), y: bias, z: normal bias, w: haritanın kenarı (texel)
	float4 u_ShadowOptions;		// x: gölgenin bittiği derinlik, y: sönmenin başladığı derinlik, z: kaskat geçişinin payı, w: 1 = kaskatları renklendir
	float4 u_ShadowAtlasSize;	// x: atlasın kenarı (texel), y: 1 / kenar
	LocalShadow u_LocalShadows[MaxLocalShadows];
	// Sis ve hava perspektifi (Fog.hlsli; FogRenderer::FogUniforms).
	float4 u_FogDensity;		// x: yoğunluk (1/m; sis yüksekliğinin altında), y: sis yüksekliği (m), z: 1 / incelme mesafesi (1/m), w: faz fonksiyonunun g'si
	float4 u_FogColor;			// rgb: sisin rengi (saçılan pay), w: 1 = sis açık
	float4 u_FogVolume;			// x: hacimsel sisin mesafesi (görüş derinliği, m; 0: hacim yok), y: dilim dağılımının sabiti (1/m), z: 1 / log2(1 + y x), w: dilim sayısı
	float4 u_AerialPerspective;	// x: 1 = açık, y: LUT'un mesafesi (görüş derinliği, m), z: dilim sayısı
	float4 u_ViewportSize;		// xy: görünümün boyutu (piksel), zw: 1 / boyut
	float4 u_CameraPlanes;		// x: yakın, y: uzak düzlem, z: 1 = dik izdüşüm
};

SamplerState u_LinearClamp : register(s0, space0);

// Gökyüzünden gelen ışık (u_SkyParams.w = 1): pürüzlülüğe göre bulanıklaştırılmış yansıma küpü ve yayılan ışığın küresel
// harmonikleri (EnvironmentLighting.hlsl). Frame set'inde; renk modunda siyah küp.
static const float SpecularMipCount = 6.0;	// SkyRenderer::SpecularMips
TextureCube<float4> u_SpecularEnvironment : register(t1, space0);
StructuredBuffer<float4> u_DiffuseSH : register(t2, space0);

// Normal yönünden gelen yayılan ışık ("1 = beyaz" ölçeğinde; kosinüsle evrişilmiş ve π'ye bölünmüş).
float3 environmentDiffuse(float3 n) {
	float3 result = u_DiffuseSH[0].rgb * 0.282095;
	result += u_DiffuseSH[1].rgb * (0.488603 * n.y);
	result += u_DiffuseSH[2].rgb * (0.488603 * n.z);
	result += u_DiffuseSH[3].rgb * (0.488603 * n.x);
	result += u_DiffuseSH[4].rgb * (1.092548 * n.x * n.y);
	result += u_DiffuseSH[5].rgb * (1.092548 * n.y * n.z);
	result += u_DiffuseSH[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0));
	result += u_DiffuseSH[7].rgb * (1.092548 * n.x * n.z);
	result += u_DiffuseSH[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
	return max(result, 0.0);
}

// Mesh'lerin vertex düzeni (GpuMesh::getVertexLayout). Girdilerin hepsi okunmalı: okunmayanı derleyici atar ve düzen
// pipeline'ınkiyle eşleşmez.
struct MeshVertex {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
};

// Skin'li mesh'ler: ikinci vertex buffer'da eklemler ve ağırlıklar (GpuMesh::getSkinVertexLayout).
struct SkinnedMeshVertex {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
	uint4 joints : BLENDINDICES;
	float4 weights : BLENDWEIGHT;
};

// Nesnenin dünya matrisi ve normaller için transpose(inverse(model)) (ölçek eşit değilse gerekli).
struct ObjectData {
	float4x4 model;
	float4x4 normalMatrix;
};

// Eklem matrisleri dünya uzayında (kemiğin dünya matrisi x ters bağlama), eklem başına 3x4 satır satır. Skin'li çizimde
// u_Object kullanılmaz.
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

float3 srgbToLinear(float3 color) {
	const float3 low = color / 12.92;
	const float3 high = pow((color + 0.055) / 1.055, 2.4);
	return lerp(high, low, step(color, 0.04045));
}

#endif
