// Dear ImGui çizimi (ImGuiRenderer). Köşe koordinatları piksel cinsinden, sol üst orijin.

struct PushData {
	float2 scale;		// 2 / ekran boyutu (y negatif: ImGui'de y aşağı, NDC'de yukarı)
	float2 translate;
};
[[vk::push_constant]] ConstantBuffer<PushData> u_Push;

Texture2D u_Texture : register(t0, space0);
SamplerState u_Sampler : register(s0, space0);

struct VSInput {
	float2 position : POSITION;
	float2 uv : TEXCOORD0;
	float4 color : COLOR0;		// RGBA8, normalize
};

struct VSOutput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
	float4 color : COLOR0;
};

VSOutput VSMain(VSInput input) {
	VSOutput output;
	output.position = float4(input.position * u_Push.scale + u_Push.translate, 0.0, 1.0);
	output.uv = input.uv;
	output.color = input.color;
	return output;
}

float4 PSMain(VSOutput input) : SV_Target {
	return input.color * u_Texture.Sample(u_Sampler, input.uv);
}
