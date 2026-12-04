// RHI testlerinin compute shader'ları: her giriş noktası ayrı bir compute pipeline'dır ve yalnızca kullandığı kaynaklar
// yansıtılır.
#include "RhiTestCommon.hlsli"

[[vk::push_constant]] ConstantBuffer<ComputeParams> u_Params;

// --- Buffer: output[i] = input[i] * 3 + add + DEFINE_VALUE, her thread sayacı bir artırır ---
StructuredBuffer<uint> u_Input : register(t0);
RWStructuredBuffer<uint> u_Output : register(u0);
RWStructuredBuffer<uint> u_Counter : register(u1);

[numthreads(64, 1, 1)]
void BufferMain(uint3 id : SV_DispatchThreadID) {
	if (id.x >= u_Params.count)
		return;
	u_Output[id.x] = u_Input[id.x] * 3 + u_Params.add + DEFINE_VALUE;
	InterlockedAdd(u_Counter[0], 1);
}

// --- dispatchIndirect: her thread sayacı bir artırır ---
[numthreads(32, 1, 1)]
void CountMain(uint3 id : SV_DispatchThreadID) {
	InterlockedAdd(u_Counter[0], 1);
}

// --- Indirect argümanlarını GPU'da yazar ---
RWStructuredBuffer<uint> u_Arguments : register(u2);

[numthreads(1, 1, 1)]
void ArgumentsMain() {
	// DrawIndirectArguments: 3 vertex, 1 instance
	u_Arguments[0] = 3;
	u_Arguments[1] = 1;
	u_Arguments[2] = 0;
	u_Arguments[3] = 0;
	// DispatchIndirectArguments (offset 16): 2 x 1 x 1 grup
	u_Arguments[4] = 2;
	u_Arguments[5] = 1;
	u_Arguments[6] = 1;
}

// --- RWTexture2D: (x * 16, y * 16, 128) ---
[[vk::image_format("rgba8")]] RWTexture2D<float4> u_Image : register(u3);

[numthreads(8, 8, 1)]
void ImageMain(uint3 id : SV_DispatchThreadID) {
	if (any(id.xy >= u_Params.size))
		return;
	u_Image[id.xy] = float4(id.x * 16 / 255.0, id.y * 16 / 255.0, 128 / 255.0, 1.0);
}

// --- Küpün yüzleri RWTexture2DArray olarak (z = yüz) ---
[[vk::image_format("rgba8")]] RWTexture2DArray<float4> u_Faces : register(u4);

[numthreads(4, 4, 1)]
void CubeMain(uint3 id : SV_DispatchThreadID) {
	u_Faces[id] = float4((id.z + 1) * 30 / 255.0, 10 / 255.0, 0.0, 1.0);
}

// --- RWTexture3D (r32f) ---
[[vk::image_format("r32f")]] RWTexture3D<float> u_Volume : register(u5);

[numthreads(4, 4, 4)]
void VolumeMain(uint3 id : SV_DispatchThreadID) {
	u_Volume[id] = (id.z * 40 + id.x) / 255.0;
}
