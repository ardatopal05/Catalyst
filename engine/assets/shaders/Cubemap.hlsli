// Küp texture'ın yüzleri (+X, -X, +Y, -Y, +Z, -Z; RHI'nin katman sırası) ve texel yönleri. Compute ile küpe yazarken
// (RWTexture2DArray, z = yüz) örnekleme (TextureCube) ile aynı yönlerin bulunması için.
#ifndef CUBEMAP_HLSLI
#define CUBEMAP_HLSLI

// Yüzün texel'i (sol üstten) -> dünya yönü (normalize değil).
float3 cubeDirection(uint face, float2 uv) {
	const float u = uv.x * 2.0 - 1.0;
	const float v = uv.y * 2.0 - 1.0;
	switch (face) {
	case 0: return float3(1.0, -v, -u);
	case 1: return float3(-1.0, -v, u);
	case 2: return float3(u, 1.0, v);
	case 3: return float3(u, -1.0, -v);
	case 4: return float3(u, -v, 1.0);
	default: return float3(-u, -v, -1.0);
	}
}

// Texel'in kapladığı katı açı (yüzün kenarlarında küçülür): size x size yüzde, uv texel merkezi.
float cubeTexelSolidAngle(float2 uv, float size) {
	const float2 p = uv * 2.0 - 1.0;
	const float d = 1.0 + dot(p, p);
	return (4.0 / (size * size)) / (d * sqrt(d));
}

#endif
