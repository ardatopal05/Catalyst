// RHI testlerinin çizim shader'ları: ortak vertex shader (tam ekran üçgen) ve test başına pixel shader.
#include "RhiTestCommon.hlsli"

[[vk::push_constant]] ConstantBuffer<DrawParams> u_Draw;

FullscreenOutput VSMain(uint vertexId : SV_VertexID) {
	return fullscreenTriangle(vertexId, u_Draw.depth);
}

// Düz renk
float4 PSColor(FullscreenOutput input) : SV_Target {
	return u_Draw.color;
}

// Compute'un yazdığı texture'ı okur.
Texture2D<float4> u_Source : register(t0);

float4 PSCopy(FullscreenOutput input) : SV_Target {
	return u_Source.Load(int3(input.position.xy, 0));
}

// Texture şekilleri ve alt kaynak görünümleri: 16x1 hedefin her pikseli başka bir okuma.
Texture2DArray<float4> u_Array : register(t1);			// 3 katman
TextureCube<float4> u_Cube : register(t2);				// yüz başına bir renk
Texture3D<float4> u_Volume : register(t3);				// 2 dilim
Texture2D<float4> u_ArrayLayer : register(t4);			// u_Array'in 2. katmanı (subresource.baseLayer)
Texture2DArray<float4> u_CubeAsArray : register(t5);		// küp, dizi olarak
Texture2D<float4> u_RenderedMip : register(t6);			// çizilen dizinin mip 1, katman 1'i
TextureCube<float4> u_ComputeCube : register(t7);		// compute'un yazdığı küp
Texture3D<float> u_ComputeVolume : register(t8);			// compute'un yazdığı 3D texture
SamplerState u_Point : register(s0);

static const float3 CubeDirections[6] = {
	float3(1, 0, 0), float3(-1, 0, 0), float3(0, 1, 0), float3(0, -1, 0), float3(0, 0, 1), float3(0, 0, -1)
};

float4 PSSample(FullscreenOutput input) : SV_Target {
	const uint x = uint(input.position.x);
	if (x < 3)
		return u_Array.Load(int4(0, 0, x, 0));
	if (x < 9)
		return u_Cube.SampleLevel(u_Point, CubeDirections[x - 3], 0);
	if (x < 11)
		return u_Volume.Load(int4(0, 0, x - 9, 0));
	if (x == 11)
		return u_ArrayLayer.Load(int3(0, 0, 0));
	if (x == 12)
		return u_CubeAsArray.Load(int4(0, 0, 4, 0));
	if (x == 13)
		return u_RenderedMip.Load(int3(0, 0, 0));
	if (x == 14)
		return u_ComputeCube.SampleLevel(u_Point, float3(0, -1, 0), 0);
	return float4(u_ComputeVolume.Load(int4(1, 0, 3, 0)), 0, 0, 1);
}

// Salt okunur derinlik: aynı pass'te test edilen derinlik karşılaştırmalı örneklenir (LessOrEqual: ref <= derinlik).
Texture2D<float> u_Depth : register(t9);
SamplerComparisonState u_Compare : register(s1);

float4 PSDepth(FullscreenOutput input) : SV_Target {
	const uint x = uint(input.position.x);
	if (x == 0)
		return float4(u_Depth.SampleCmpLevelZero(u_Compare, input.uv, 0.2), 0, 0, 1);
	if (x == 1)
		return float4(u_Depth.SampleCmpLevelZero(u_Compare, input.uv, 0.5), 0, 0, 1);
	if (x == 2)
		return float4(u_Depth.SampleCmpLevelZero(u_Compare, input.uv, 0.24), 0, 0, 1);
	return u_Draw.color;
}
