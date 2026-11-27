// Catalyst varsayılan shader'ı: düz renk.
//
// Kaynak bağlama modeli (roadmap 2.3):
//   space0 (set 0): frame başına veri (kamera)
//   push constant : nesne başına küçük veri (model matrisi + renk)
//
// C++ tarafındaki struct'lar bu düzenle birebir aynı olmalı (D3D12 cbuffer kuralları, 16 baytlık satırlar).
// Matrisler sütun sıralı (column-major) saklanır; glm::mat4 doğrudan yüklenir, çarpım mul(M, v).

cbuffer Camera : register(b0, space0)
{
	float4x4 u_ViewProjection;
};

struct ObjectData
{
	float4x4 model;
	float4 color;
};
[[vk::push_constant]] ConstantBuffer<ObjectData> u_Object;

struct VSInput
{
	float3 position : POSITION;
};

struct VSOutput
{
	float4 position : SV_Position;
};

VSOutput VSMain(VSInput input)
{
	VSOutput output;
	output.position = mul(u_ViewProjection, mul(u_Object.model, float4(input.position, 1.0)));
	return output;
}

float4 PSMain(VSOutput input) : SV_Target
{
	return u_Object.color;
}
