// HDR sahne görüntüsünü ekrana uygun hale getirir: pozlama, [0, 1]'e kırpma, linear -> sRGB.
// Hedef UNorm (swapchain ya da editörde gösterilen görüntü).
#include "Fullscreen.hlsli"

struct PushData {
	float exposure;
};
[[vk::push_constant]] ConstantBuffer<PushData> u_Push;

Texture2D u_Source : register(t0, space0);
SamplerState u_Sampler : register(s0, space0);

FullscreenOutput VSMain(uint vertexId : SV_VertexID) {
	return fullscreenTriangle(vertexId);
}

float4 PSMain(FullscreenOutput input) : SV_Target {
	const float3 hdr = u_Source.Sample(u_Sampler, input.uv).rgb * u_Push.exposure;
	return float4(linearToSRGB(hdr), 1.0);
}
