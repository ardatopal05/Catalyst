// Ekranı kaplayan tek üçgen (vertex buffer yok, köşeler SV_VertexID'den) ve son görüntü için renk dönüşümü.
#ifndef FULLSCREEN_HLSLI
#define FULLSCREEN_HLSLI

struct FullscreenOutput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

// 0: (0, 0)  1: (2, 0)  2: (0, 2) -> ekranın sol üstünden başlayan, ekranı kaplayan üçgen (v = 0 üst kenar).
FullscreenOutput fullscreenTriangle(uint vertexId) {
	FullscreenOutput output;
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

#endif
