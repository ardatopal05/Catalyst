// Otomatik pozlama (göz uyumu). İki compute giriş noktası, SceneRenderer'ın render graph'ında:
//   HistogramMain : SceneColor'ın parlaklık histogramı (yarım çözünürlük, log2 ölçekte 256 kutu; kutu 0 ~siyah)
//   AdaptMain     : histogramdan ortalama parlaklık (en karanlık ve en parlak uçlar atılır) -> hedef pozlama, sınırlar,
//                   önceki pozlamadan hedefe üstel yaklaşma. Sonuç görünümün kalıcı buffer'ında: Composite okur.

static const uint BinCount = 256;

// SceneRenderer::ExposureParams ile aynı düzen.
struct ExposureParams {
	uint2 size;			// SceneColor'ın boyutu
	float minLog2;		// histogram aralığı: log2(parlaklık)
	float log2Range;
	float lowFraction;	// ortalamaya katılmayan en karanlık pay
	float highFraction;	// ortalamaya katılan en parlak sınır (üstü atılır)
	float minEV;		// otomatik pozlamanın sınırları
	float maxEV;
	float compensation;	// EV: sınırlardan sonra eklenir
	float brightBlend;	// 1 - exp(-dt * hız): aydınlığa ve karanlığa uyum (1 = anında)
	float darkBlend;
	float targetLog2;	// ortalama parlaklığın çekildiği değer (log2)
};
[[vk::push_constant]] ConstantBuffer<ExposureParams> u_Params;

// --- Histogram ---
Texture2D<float4> u_Color : register(t0, space0);
RWStructuredBuffer<uint> u_Histogram : register(u0, space0);

groupshared uint g_Bins[BinCount];

uint luminanceBin(float3 color) {
	const float luminance = dot(color, float3(0.2126, 0.7152, 0.0722));	// Rec. 709
	if (luminance < 1e-5)
		return 0;
	const float t = saturate((log2(luminance) - u_Params.minLog2) / u_Params.log2Range);
	return (uint)(t * (BinCount - 2) + 1.0);
}

[numthreads(16, 16, 1)]
void HistogramMain(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
	g_Bins[index] = 0;
	GroupMemoryBarrierWithGroupSync();
	const uint2 pixel = id.xy * 2;	// her 2x2 bloktan bir piksel: sonuç aynı, iş dörtte bir
	if (all(pixel < u_Params.size))
		InterlockedAdd(g_Bins[luminanceBin(u_Color.Load(int3(pixel, 0)).rgb)], 1);
	GroupMemoryBarrierWithGroupSync();
	if (g_Bins[index] != 0)
		InterlockedAdd(u_Histogram[index], g_Bins[index]);
}

// --- Uyum ---
StructuredBuffer<uint> u_Bins : register(t1, space0);
// x: çarpan (2^EV), y: EV, z: hedef EV, w: ortalama log2(parlaklık)
RWStructuredBuffer<float4> u_State : register(u1, space0);

groupshared uint g_Counts[BinCount];

[numthreads(256, 1, 1)]
void AdaptMain(uint index : SV_GroupIndex) {
	g_Counts[index] = index == 0 ? 0 : u_Bins[index];
	GroupMemoryBarrierWithGroupSync();
	if (index != 0)
		return;

	float total = 0.0;
	for (uint i = 1; i < BinCount; ++i)
		total += (float)g_Counts[i];
	// Kutuların [low, high) aralığına düşen kısmının ağırlıklı ortalaması (log2 ölçekte).
	const float low = total * u_Params.lowFraction;
	const float high = total * u_Params.highFraction;
	float cumulative = 0.0, sum = 0.0, weight = 0.0;
	for (uint b = 1; b < BinCount; ++b) {
		const float count = (float)g_Counts[b];
		const float from = max(cumulative, low);
		const float to = min(cumulative + count, high);
		cumulative += count;
		if (to > from) {
			const float binLog2 = u_Params.minLog2 + ((float)b - 0.5) / (float)(BinCount - 2) * u_Params.log2Range;
			sum += (to - from) * binLog2;
			weight += to - from;
		}
	}
	// Hepsi siyahsa en fazla açılır.
	const float average = weight > 0.0 ? sum / weight : u_Params.minLog2 - 8.0;
	// Ortalama parlaklık hedefe çekilir.
	const float target = clamp(u_Params.targetLog2 - average, u_Params.minEV, u_Params.maxEV) + u_Params.compensation;
	const float current = u_State[0].y;
	const float blend = target < current ? u_Params.brightBlend : u_Params.darkBlend;
	const float ev = lerp(current, target, blend);
	u_State[0] = float4(exp2(ev), ev, target, average);
}
