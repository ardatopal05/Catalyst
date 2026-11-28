// HDR sahne görüntüsünü ekrana uygun hale getirir (roadmap 3.5): pozlama, [0, 1]'e kırpma, linear -> sRGB.
// Hedef UNorm (swapchain ya da ImGui'de gösterilen görüntü). Tonemapping Faz 10'da.
// Vertex buffer yok: tek bir ekranı kaplayan üçgen, köşeleri SV_VertexID'den.

struct PushData {
	float exposure;
};
[[vk::push_constant]] ConstantBuffer<PushData> u_Push;

Texture2D u_Source : register(t0, space0);
SamplerState u_Sampler : register(s0, space0);

struct VSOutput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

VSOutput VSMain(uint vertexId : SV_VertexID) {
	VSOutput output;
	// 0: (0, 0)  1: (2, 0)  2: (0, 2) -> ekranın sol üstünden başlayan, ekranı kaplayan üçgen (v = 0 üst kenar).
	output.uv = float2((vertexId << 1) & 2, vertexId & 2);
	output.position = float4(output.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	return output;
}

float3 linearToSRGB(float3 color) {
	color = saturate(color);
	const float3 low = color * 12.92;
	const float3 high = 1.055 * pow(color, 1.0 / 2.4) - 0.055;
	return lerp(high, low, step(color, 0.0031308));
}

float4 PSMain(VSOutput input) : SV_Target {
	const float3 hdr = u_Source.Sample(u_Sampler, input.uv).rgb * u_Push.exposure;
	return float4(linearToSRGB(hdr), 1.0);
}
