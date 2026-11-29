// Editör: her nesne kendi entity kimliğini yazar (roadmap 7.4, fareyle seçme). Hedef R32_UInt; 0 = boş piksel.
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

uint PSMain(VSOutput input) : SV_Target {
	return u_Object.id + (uint)input.unused;
}
