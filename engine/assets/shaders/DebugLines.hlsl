// DebugDraw çizgileri (roadmap 3.7). Bütün çizgiler tek draw call'da; renkler sRGB gelir, HDR hedefe linear yazılır.

cbuffer Frame : register(b0, space0) {
	float4x4 u_ViewProjection;	// SceneRenderer'ın frame verisinin ilk alanı (Lit.hlsl ile aynı buffer)
};

struct VSInput {
	float3 position : POSITION;
	float4 color : COLOR0;
};

struct VSOutput {
	float4 position : SV_Position;
	float4 color : COLOR0;
};

float3 srgbToLinear(float3 color) {
	const float3 low = color / 12.92;
	const float3 high = pow((color + 0.055) / 1.055, 2.4);
	return lerp(high, low, step(color, 0.04045));
}

VSOutput VSMain(VSInput input) {
	VSOutput output;
	output.position = mul(u_ViewProjection, float4(input.position, 1.0));
	output.color = float4(srgbToLinear(input.color.rgb), input.color.a);
	return output;
}

float4 PSMain(VSOutput input) : SV_Target {
	return input.color;
}
