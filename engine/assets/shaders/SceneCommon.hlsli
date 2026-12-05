// Sahne shader'larının ortak sözleşmesi: frame verisi (set 0), standart vertex düzeni, nesne verisi (push constant)
// ve skin'li mesh'lerin eklemleri (set 2). Materyal shader'ları bunu içerir: #include "SceneCommon.hlsli"
// C++ karşılıkları: Renderer/SceneRenderer.h (FrameUniforms, LocalLightData, ObjectData, MaxLocalLights, MaxJoints).
//
// Derinlik ters çevrilmiştir (reverse-Z): u_ViewProjection yakın düzlemi 1'e, uzak düzlemi 0'a götürür.
#ifndef SCENE_COMMON_HLSLI
#define SCENE_COMMON_HLSLI

struct LocalLight {
	float4 position;	// xyz, w: menzil
	float4 color;		// rgb: linear renk * yoğunluk, w: 0 nokta, 1 spot
	float4 direction;	// xyz: spot'un yönü (normalize), w: cos(dış yarım açı)
	float4 parameters;	// x: cos(iç yarım açı)
};
static const uint MaxLocalLights = 16;

cbuffer Frame : register(b0, space0) {
	float4x4 u_ViewProjection;
	float4 u_CameraPosition;	// xyz
	float4 u_LightDirection;	// xyz: directional ışığın gittiği yön (normalize)
	float4 u_LightColor;		// rgb: linear renk * yoğunluk (directional yoksa 0)
	float4 u_AmbientColor;		// rgb: linear
	uint4 u_LightCount;			// x: yerel (nokta/spot) ışık sayısı
	LocalLight u_Lights[MaxLocalLights];
};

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
