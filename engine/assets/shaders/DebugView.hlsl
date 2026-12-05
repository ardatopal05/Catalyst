// Debug görünümleri: render graph'taki bir ara texture'ı görünümün çıktısına (UNorm) gösterir. Her biçim için bir
// pixel shader; texture piksel piksel okunur (kaynak başka boyuttaysa ölçeklenir).
//   PSColor : HDR renk (pozlama + linear -> sRGB)
//   PSUNorm : UNorm veri olduğu gibi (ör. normaller)
//   PSDepth : reverse-Z derinlik -> kameraya uzaklık, logaritmik (yakın beyaz, uzak siyah)
#include "Fullscreen.hlsli"

struct PushData {
	float exposure;
	float nearPlane;
	float farPlane;
	float orthographic;	// 1: dik izdüşüm (derinlik uzaklıkla doğrusal)
};
[[vk::push_constant]] ConstantBuffer<PushData> u_Push;

Texture2D<float4> u_Color : register(t0, space0);
Texture2D<float4> u_Data : register(t1, space0);
Texture2D<float> u_Depth : register(t2, space0);

FullscreenOutput VSMain(uint vertexId : SV_VertexID) {
	return fullscreenTriangle(vertexId);
}

int3 sourcePixel(float2 uv, uint2 size) {
	return int3(min(uint2(uv * float2(size)), size - 1), 0);
}

float4 PSColor(FullscreenOutput input) : SV_Target {
	uint2 size;
	u_Color.GetDimensions(size.x, size.y);
	const float3 hdr = u_Color.Load(sourcePixel(input.uv, size)).rgb * u_Push.exposure;
	return float4(linearToSRGB(hdr), 1.0);
}

float4 PSUNorm(FullscreenOutput input) : SV_Target {
	uint2 size;
	u_Data.GetDimensions(size.x, size.y);
	return float4(u_Data.Load(sourcePixel(input.uv, size)).rgb, 1.0);
}

float4 PSDepth(FullscreenOutput input) : SV_Target {
	uint2 size;
	u_Depth.GetDimensions(size.x, size.y);
	const float depth = u_Depth.Load(sourcePixel(input.uv, size));	// 1 yakın, 0 uzak
	const float nearPlane = u_Push.nearPlane;
	const float farPlane = u_Push.farPlane;
	const float distance = u_Push.orthographic > 0.5
		? lerp(farPlane, nearPlane, depth)
		: nearPlane * farPlane / max(depth * (farPlane - nearPlane) + nearPlane, 1e-6);
	const float t = saturate(log(max(distance, nearPlane) / nearPlane) / log(farPlane / nearPlane));
	const float value = 1.0 - t;
	return float4(value.xxx, 1.0);
}
