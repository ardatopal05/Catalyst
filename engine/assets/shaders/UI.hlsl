// Oyun arayüzü (UIRenderer): resimler, düz renkli ve yuvarlak köşeli dikdörtgenler, MSDF yazılar. Köşeler canvas'ın
// UI uzayındadır (sol üst orijin, +Y aşağı); transform onları kırpma uzayına taşır (ekran canvas'ında ortografik,
// dünya canvas'ında kameranın matrisi). Renkler sRGB gelir.

struct PushData {
	float4x4 transform;
	float4 params;		// x: yazı tipinin uzaklık alanı (atlas pikseli), y: bayraklar
};
[[vk::push_constant]] ConstantBuffer<PushData> u_Push;

Texture2D u_Texture : register(t0, space0);
SamplerState u_Sampler : register(s0, space0);

static const uint FlagTextureSrgb = 1;		// texture sRGB formatında: örneklenen değer linear gelir
static const uint FlagLinearOutput = 2;		// hedef linear (dünya canvas'ı sahnenin HDR hedefine)

static const float KindImage = 0.0;
static const float KindText = 1.0;

struct VSInput {
	float2 position : POSITION;
	float2 uv : TEXCOORD0;
	float4 color : COLOR0;			// RGBA8, sRGB
	float4 outlineColor : COLOR1;	// yazı: dış çizgi rengi
	float4 shape : TEXCOORD1;		// resim: dikdörtgenin merkezine göre konum (xy) ve yarı boyutu (zw); yazı: kullanılmaz
	float2 extra : TEXCOORD2;		// x: resim: köşe yarıçapı, yazı: dış çizgi kalınlığı (uzaklık alanı birimi); y: tür
};

struct VSOutput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
	float4 color : COLOR0;
	float4 outlineColor : COLOR1;
	float4 shape : TEXCOORD1;
	float2 extra : TEXCOORD2;
};

float3 srgbToLinear(float3 color) {
	const float3 low = color / 12.92;
	const float3 high = pow((color + 0.055) / 1.055, 2.4);
	return lerp(high, low, step(color, 0.04045));
}

float3 linearToSrgb(float3 color) {
	color = max(color, 0.0);
	const float3 low = color * 12.92;
	const float3 high = 1.055 * pow(color, 1.0 / 2.4) - 0.055;
	return lerp(high, low, step(color, 0.0031308));
}

float median(float r, float g, float b) {
	return max(min(r, g), min(max(r, g), b));
}

VSOutput VSMain(VSInput input) {
	VSOutput output;
	output.position = mul(u_Push.transform, float4(input.position, 0.0, 1.0));
	output.uv = input.uv;
	output.color = input.color;
	output.outlineColor = input.outlineColor;
	output.shape = input.shape;
	output.extra = input.extra;
	return output;
}

// Uzaklık alanının bir birimi ekranda kaç piksel (yazı küçüldükçe kenar yumuşar, büyüdükçe keskinleşir).
float screenPixelRange(float2 uv) {
	uint width, height;
	u_Texture.GetDimensions(width, height);
	const float2 unitRange = u_Push.params.x / float2(width, height);
	const float2 screenTexSize = 1.0 / max(fwidth(uv), 1.0e-6);
	return max(0.5 * dot(unitRange, screenTexSize), 1.0);
}

float4 PSMain(VSOutput input) : SV_Target {
	const uint flags = (uint)u_Push.params.y;
	float4 color;
	if (input.extra.y > 0.5) {
		// MTSDF yazı: RGB'nin ortancası keskin köşeli kenar, A gerçek uzaklık (dış çizgi uzakta da düzgün).
		const float4 sample = u_Texture.Sample(u_Sampler, input.uv);
		const float range = screenPixelRange(input.uv);
		const float distance = median(sample.r, sample.g, sample.b);
		const float fillAlpha = saturate((distance - 0.5) * range + 0.5);
		const float4 fill = float4(input.color.rgb, input.color.a * fillAlpha);
		color = fill;
		if (input.extra.x > 0.0) {
			// Dış kenar alanın sınırına (0) yarım pikselden fazla yaklaşmaz: yaklaşırsa yumuşatma harfin dörtgeninin
			// kenarına kadar taşar (küçük yazılarda harflerin arkasında silik kutular).
			const float outlineWidth = min(input.extra.x, max(0.5 - 0.5 / range, 0.0));
			const float outlineAlpha = saturate((sample.a - 0.5 + outlineWidth) * range + 0.5);
			const float4 outline = float4(input.outlineColor.rgb, input.outlineColor.a * outlineAlpha);
			const float alpha = fill.a + outline.a * (1.0 - fill.a);
			color.rgb = (fill.rgb * fill.a + outline.rgb * outline.a * (1.0 - fill.a)) / max(alpha, 1.0e-5);
			color.a = alpha;
		}
	}
	else {
		float4 sample = u_Texture.Sample(u_Sampler, input.uv);
		if ((flags & FlagTextureSrgb) != 0)
			sample.rgb = linearToSrgb(sample.rgb);
		color = input.color * sample;
		const float radius = input.extra.x;
		if (radius > 0.0) {
			// Yuvarlak köşeli dikdörtgenin uzaklık fonksiyonu (UI pikseli); kenar bir ekran pikseli içinde yumuşar.
			const float2 q = abs(input.shape.xy) - input.shape.zw + radius;
			const float distance = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
			const float width = max(fwidth(distance), 1.0e-5);
			color.a *= saturate(0.5 - distance / width);
		}
	}
	if ((flags & FlagLinearOutput) != 0)
		color.rgb = srgbToLinear(color.rgb);
	return color;
}
