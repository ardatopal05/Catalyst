// Editör: her nesne kendi entity kimliğini yazar (fareyle seçme). Hedef R32_UInt; 0 = boş piksel.
// SceneRenderer::renderEntityIds kullanır. Vertex girdileri Lit ile aynı (aynı vertex düzeni).

cbuffer Frame : register(b0, space0) {
	float4x4 u_ViewProjection;	// SceneRenderer'ın frame verisinin ilk üyesi
};

struct ObjectData {
	float4x4 model;
	uint id;	// entity + 1
};
[[vk::push_constant]] ConstantBuffer<ObjectData> u_Object;

struct VSInput {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
};

struct VSOutput {
	float4 position : SV_Position;
	float unused : TEXCOORD0;
};

VSOutput VSMain(VSInput input) {
	VSOutput output;
	output.position = mul(u_ViewProjection, mul(u_Object.model, float4(input.position, 1.0)));
	// Girdiler okunmazsa derleyici atar ve vertex düzeni shader'la eşleşmez.
	output.unused = input.normal.x * 0.0 + input.uv.x * 0.0 + input.tangent.x * 0.0;
	return output;
}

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

struct VSSkinnedInput {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
	uint4 joints : BLENDINDICES;
	float4 weights : BLENDWEIGHT;
};

// Skin'li mesh'ler (Lit.hlsl'deki VSSkinned gibi): kemik matrisleri dünya uzayında.
VSOutput VSSkinned(VSSkinnedInput input) {
	VSOutput output;
	const float3 world = mul(skinMatrix(input.joints, input.weights), float4(input.position, 1.0));
	output.position = mul(u_ViewProjection, float4(world, 1.0));
	output.unused = input.normal.x * 0.0 + input.uv.x * 0.0 + input.tangent.x * 0.0;
	return output;
}

uint PSMain(VSOutput input) : SV_Target {
	return u_Object.id + (uint)input.unused;
}
