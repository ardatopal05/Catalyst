// DebugDraw çizgileri. Bütün çizgiler tek draw call'da; renkler sRGB gelir, HDR hedefe linear yazılır.
#include "SceneCommon.hlsli"

struct LineVertex {
	float3 position : POSITION;
	float4 color : COLOR0;
};

struct VSOutput {
	float4 position : SV_Position;
	float4 color : COLOR0;
};

VSOutput VSMain(LineVertex input) {
	VSOutput output;
	output.position = mul(u_ViewProjection, float4(input.position, 1.0));
	output.color = float4(srgbToLinear(input.color.rgb), input.color.a);
	return output;
}

float4 PSMain(VSOutput input) : SV_Target {
	return input.color;
}
