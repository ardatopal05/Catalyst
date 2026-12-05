// Fiziksel atmosfer (Hillaire 2020, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique").
// Birimler km; gezegenin merkezi orijinde, +Y yukarı. C++ karşılığı: Renderer/Atmosphere.h.
//
// LUT'lar (Atmosphere.hlsl):
//   Geçirgenlik (256x64)     : bir noktadan bir yönde atmosferin dışına kadar ışığın ulaşan payı (yükseklik, açı)
//   Çoklu saçılma (32x32)    : ikinci ve sonraki saçılmaların toplamı, her yöne eşit varsayılır (yükseklik, güneş açısı)
//   Gökyüzü görünümü (192x108): kameradan görülen gökyüzü (güneşe göre yön, yükseklik), frame başına
#ifndef ATMOSPHERE_HLSLI
#define ATMOSPHERE_HLSLI

static const float AtmospherePI = 3.14159265358979;
// Renderer/Atmosphere.h'deki AtmosphereParams::BottomRadius (yer yüzeyi, km).
static const float AtmosphereBottomRadius = 6360.0;

// Renderer/Atmosphere.h'deki AtmosphereParams ile aynı düzen.
struct AtmosphereParams {
	float4 rayleighScattering;	// xyz: 1/km, w: ölçek yüksekliği (km)
	float4 mieScattering;		// xyz: 1/km, w: ölçek yüksekliği (km)
	float4 mieExtinction;		// xyz: 1/km, w: Mie faz fonksiyonunun g'si
	float4 ozoneAbsorption;		// xyz: 1/km, w: en yoğun yükseklik (km)
	float4 radii;				// x: yer yüzeyi, y: atmosferin sonu (km), z: ozonun yarı kalınlığı, w: yerin yansıtması
};

static const uint2 TransmittanceLutSize = uint2(256, 64);
static const uint2 MultiScatteringLutSize = uint2(32, 32);
static const uint2 SkyViewLutSize = uint2(192, 108);

// Işının (origin, direction) r yarıçaplı küreyle en yakın ileri kesişimi; yoksa -1.
float raySphere(float3 origin, float3 direction, float radius) {
	const float b = dot(origin, direction);
	const float c = dot(origin, origin) - radius * radius;
	const float discriminant = b * b - c;
	if (discriminant < 0.0)
		return -1.0;
	const float root = sqrt(discriminant);
	const float nearT = -b - root;
	const float farT = -b + root;
	return nearT >= 0.0 ? nearT : (farT >= 0.0 ? farT : -1.0);
}

struct Medium {
	float3 scattering;
	float3 extinction;
	float3 rayleighScattering;
	float3 mieScattering;
};

Medium sampleMedium(AtmosphereParams atmosphere, float height) {
	const float rayleighDensity = exp(-height / atmosphere.rayleighScattering.w);
	const float mieDensity = exp(-height / atmosphere.mieScattering.w);
	const float ozoneDensity = max(0.0, 1.0 - abs(height - atmosphere.ozoneAbsorption.w) / atmosphere.radii.z);
	Medium medium;
	medium.rayleighScattering = atmosphere.rayleighScattering.xyz * rayleighDensity;
	medium.mieScattering = atmosphere.mieScattering.xyz * mieDensity;
	medium.scattering = medium.rayleighScattering + medium.mieScattering;
	medium.extinction = medium.rayleighScattering + atmosphere.mieExtinction.xyz * mieDensity + atmosphere.ozoneAbsorption.xyz * ozoneDensity;
	return medium;
}

float rayleighPhase(float cosTheta) {
	return 3.0 / (16.0 * AtmospherePI) * (1.0 + cosTheta * cosTheta);
}

// Cornette-Shanks: güneşe doğru bakınca parlayan pus.
float miePhase(float g, float cosTheta) {
	const float g2 = g * g;
	const float denominator = 1.0 + g2 - 2.0 * g * cosTheta;
	return 3.0 / (8.0 * AtmospherePI) * (1.0 - g2) * (1.0 + cosTheta * cosTheta) / ((2.0 + g2) * denominator * sqrt(denominator));
}

// Doku koordinatı <-> birim aralık: texel merkezleri aralığın uçlarına düşer.
float fromUnitToSubUv(float u, float resolution) { return (u + 0.5 / resolution) * (resolution / (resolution + 1.0)); }
float fromSubUvToUnit(float u, float resolution) { return (u - 0.5 / resolution) * (resolution / (resolution - 1.0)); }

// Geçirgenlik LUT'u (Bruneton): (r: merkezden uzaklık, mu: yönün yukarıyla kosinüsü) <-> uv. Yalnızca yere çarpmayan ışınlar.
float2 transmittanceUv(AtmosphereParams atmosphere, float r, float mu) {
	const float bottom = atmosphere.radii.x;
	const float top = atmosphere.radii.y;
	const float H = sqrt(max(top * top - bottom * bottom, 0.0));
	const float rho = sqrt(max(r * r - bottom * bottom, 0.0));
	const float discriminant = r * r * (mu * mu - 1.0) + top * top;
	const float d = max(0.0, -r * mu + sqrt(max(discriminant, 0.0)));
	const float dMin = top - r;
	const float dMax = rho + H;
	return float2((d - dMin) / (dMax - dMin), rho / H);
}

void transmittanceParams(AtmosphereParams atmosphere, float2 uv, out float r, out float mu) {
	const float bottom = atmosphere.radii.x;
	const float top = atmosphere.radii.y;
	const float H = sqrt(max(top * top - bottom * bottom, 0.0));
	const float rho = H * uv.y;
	r = sqrt(rho * rho + bottom * bottom);
	const float dMin = top - r;
	const float dMax = rho + H;
	const float d = dMin + uv.x * (dMax - dMin);
	mu = d == 0.0 ? 1.0 : clamp((H * H - rho * rho - d * d) / (2.0 * r * d), -1.0, 1.0);
}

float2 multiScatteringUv(AtmosphereParams atmosphere, float r, float sunCos) {
	const float2 uv = saturate(float2(sunCos * 0.5 + 0.5, (r - atmosphere.radii.x) / (atmosphere.radii.y - atmosphere.radii.x)));
	return float2(fromUnitToSubUv(uv.x, MultiScatteringLutSize.x), fromUnitToSubUv(uv.y, MultiScatteringLutSize.y));
}

// Gökyüzü görünümü LUT'u: x güneşe göre yatay açı (0 güneşin yönü, 1 tam arkası; güneşe yakın daha sık),
// y ufka göre yükseklik açısı (0 tepe, 0.5 ufuk, 1 tam aşağısı; ufka yakın daha sık).
float2 skyViewUv(float r, float bottom, float viewLatitude, float sunAzimuth) {
	const float horizon = -acos(clamp(bottom / r, 0.0, 1.0));
	float v;
	if (viewLatitude >= horizon)
		v = 0.5 - 0.5 * sqrt(saturate((viewLatitude - horizon) / (0.5 * AtmospherePI - horizon)));
	else
		v = 0.5 + 0.5 * sqrt(saturate((horizon - viewLatitude) / (horizon + 0.5 * AtmospherePI)));
	const float u = sqrt(saturate(abs(sunAzimuth) / AtmospherePI));
	return float2(u, v);
}

void skyViewParams(float2 uv, float r, float bottom, out float viewLatitude, out float sunAzimuth) {
	const float horizon = -acos(clamp(bottom / r, 0.0, 1.0));
	if (uv.y <= 0.5) {
		const float t = 1.0 - 2.0 * uv.y;
		viewLatitude = horizon + t * t * (0.5 * AtmospherePI - horizon);
	}
	else {
		const float t = 2.0 * uv.y - 1.0;
		viewLatitude = horizon - t * t * (horizon + 0.5 * AtmospherePI);
	}
	sunAzimuth = uv.x * uv.x * AtmospherePI;
}

// Bir yönün gökyüzü görünümü LUT'undaki yeri: r gözlemcinin merkezden uzaklığı, sunDirection güneşe doğru.
float2 skyViewLutUv(float3 direction, float3 sunDirection, float r, float bottom) {
	float sunAzimuth = 0.0;
	const float lengths = length(direction.xz) * length(sunDirection.xz);
	if (lengths > 1e-6)
		sunAzimuth = acos(clamp(dot(direction.xz, sunDirection.xz) / lengths, -1.0, 1.0));
	return skyViewUv(r, bottom, asin(clamp(direction.y, -1.0, 1.0)), sunAzimuth);
}

#endif
