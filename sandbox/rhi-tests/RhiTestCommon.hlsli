// RHI testlerinin ortak tanımları (RhiTestLayer). #include takibi de bununla test edilir.
#ifndef RHI_TEST_COMMON_HLSLI
#define RHI_TEST_COMMON_HLSLI

// ShaderDesc::defines ile verilir (RhiCompute.hlsl / BufferMain: DEFINE_VALUE=5).
#ifndef DEFINE_VALUE
#define DEFINE_VALUE 0
#endif

struct ComputeParams {
	uint count;
	uint add;
	uint2 size;
};

// OpenGL'de push constant'lar std140 uniform buffer'dır: float3 16 bayta hizalanır, bu yüzden dolgu tek tek float.
struct DrawParams {
	float4 color;
	float depth;
	float padding0;
	float padding1;
	float padding2;
};

struct FullscreenOutput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

// Ekranı kaplayan tek üçgen (vertex buffer'sız), istenen derinlikte.
FullscreenOutput fullscreenTriangle(uint vertexId, float depth) {
	FullscreenOutput output;
	output.uv = float2((vertexId << 1) & 2, vertexId & 2);
	output.position = float4(output.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), depth, 1.0);
	return output;
}

#endif
