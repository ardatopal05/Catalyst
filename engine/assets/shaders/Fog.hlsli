// Sis ve hava perspektifinin uygulanması (FogRenderer). Bir pikselin önündeki hava, uzaktan yakına üç katman:
//   Hava perspektifi : atmosferin havası (Atmosfer gökyüzünde; Fog.hlsl AerialPerspectiveMain, ekrana hizalı 32x32x32 LUT)
//   Uzak sis         : hacmin ötesindeki yükseklik sisi, analitik (gölgesiz, güneş + ortam ışığıyla)
//   Hacimsel sis     : kameraya hizalı ızgaranın (froxel) birikmiş ışığı ve geçirgenliği (Fog.hlsl ScatteringMain +
//                      IntegrateMain): gölge haritalarıyla ışık huzmeleri, nokta ve spot ışıklar
// Opak yüzeylere ve gökyüzüne "Fog" pass'i (Fog.hlsl PSApply), saydamlara kendi shader'ları uygular (Lit.hlsl: applyFog).
//
// Sisin yoğunluğu yüksekliğe bağlı: sis yüksekliğinin altında sabit, üstünde üstel azalır. Faz fonksiyonu Henyey-Greenstein
// (güneşe bakınca parlayan pus). Işık "1 = beyaz" ölçeğinde: ışığın aydınlatması π x renk.
#ifndef FOG_HLSLI
#define FOG_HLSLI
#include "SceneCommon.hlsli"

// Frame set'inde (sis kapalıyken 1x1x1 boş hacimler): rgb önündeki havanın saçtığı ışık, a geçirgenlik. Dilim i, dilimin
// uzak kenarına kadar birikmiş değeri tutar.
Texture3D<float4> u_FogIntegrated : register(t5, space0);
Texture3D<float4> u_AerialPerspectiveLut : register(t6, space0);

static const float FogPI = 3.14159265358979;
static const float FogSkyDistance = 1.0e7;	// gökyüzü: ışının sonu (m)

// Ekrandaki bir noktadan geçen görüş ışını: görüş derinliği d'deki nokta origin + direction * d / cosView.
struct FogRay {
	float3 origin;		// görüş derinliği 0 (perspektifte kamera)
	float3 direction;	// normalize
	float cosView;		// direction ile kameranın baktığı yön arasındaki açının kosinüsü
};

FogRay fogRay(float2 uv) {
	const float2 clip = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
	const float4 nearPoint = mul(u_InverseViewProjection, float4(clip, 1.0, 1.0));	// reverse-Z: yakın düzlem 1
	const float4 farPoint = mul(u_InverseViewProjection, float4(clip, 0.0, 1.0));
	const float3 nearPosition = nearPoint.xyz / nearPoint.w;
	FogRay ray;
	ray.direction = normalize(farPoint.xyz / farPoint.w - nearPosition);
	ray.cosView = max(dot(ray.direction, u_CameraForward.xyz), 1e-3);
	ray.origin = nearPosition - ray.direction * (u_CameraPlanes.x / ray.cosView);
	return ray;
}

float3 fogPosition(FogRay ray, float viewDepth) {
	return ray.origin + ray.direction * (viewDepth / ray.cosView);
}

// Derinlik tamponunun değeri (reverse-Z) -> görüş derinliği.
float fogViewDepth(float depth) {
	const float nearPlane = u_CameraPlanes.x;
	const float farPlane = u_CameraPlanes.y;
	if (u_CameraPlanes.z > 0.5)
		return lerp(farPlane, nearPlane, depth);
	return nearPlane * farPlane / max(depth * (farPlane - nearPlane) + nearPlane, 1e-6);
}

// Hacmin dilimleri: kameraya yakın sık, uzakta seyrek (FogRenderer::sliceCoordinate / sliceDepth ile aynı).
float fogSliceCoordinate(float viewDepth) {
	return log2(1.0 + max(viewDepth, 0.0) * u_FogVolume.y) * u_FogVolume.z;
}

float fogSliceDepth(float coordinate) {
	return (exp2(coordinate / u_FogVolume.z) - 1.0) / u_FogVolume.y;
}

// Yükseklikteki yoğunluk (1/m).
float fogDensityAt(float y) {
	return u_FogDensity.x * exp(-max(y - u_FogDensity.y, 0.0) * u_FogDensity.z);
}

// Işın boyunca [t0, t1] arasındaki optik derinlik (t: ışının uzunluğu; y0 başlangıcın yüksekliği, v yönün y'si).
// FogRenderer::heightFogOpticalDepth ile aynı.
float fogOpticalDepth(float y0, float v, float t0, float t1) {
	if (t1 <= t0)
		return 0.0;
	const float density = u_FogDensity.x;
	const float height = u_FogDensity.y;
	const float k = u_FogDensity.z;
	if (abs(v) < 1e-5)
		return fogDensityAt(y0) * (t1 - t0);
	// Sis yüksekliğinin altında kalan kısım sabit yoğunlukta, üstündeki kısım üstel.
	const float crossing = clamp((height - y0) / v, t0, t1);
	float belowLength, aboveStart, aboveEnd;
	if (v > 0.0) {
		belowLength = crossing - t0;
		aboveStart = crossing;
		aboveEnd = t1;
	}
	else {
		aboveStart = t0;
		aboveEnd = crossing;
		belowLength = t1 - crossing;
	}
	float opticalDepth = density * belowLength;
	if (aboveEnd > aboveStart) {
		const float a = exp(-max(y0 + v * aboveStart - height, 0.0) * k);
		const float x = v * k * (aboveEnd - aboveStart);
		if (abs(x) < 1e-3)
			opticalDepth += density * a * (aboveEnd - aboveStart) * (1.0 - 0.5 * x);
		else
			opticalDepth += density * (a - exp(-max(y0 + v * aboveEnd - height, 0.0) * k)) / (v * k);
	}
	return opticalDepth;
}

// Henyey-Greenstein: cosTheta ışığın gidiş yönüyle kameraya dönen yön arasındaki açı (1: ışığa doğru bakış).
float fogPhase(float cosTheta) {
	const float g = u_FogDensity.w;
	const float g2 = g * g;
	const float denominator = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
	return (1.0 - g2) / (4.0 * FogPI * denominator * sqrt(denominator));
}

// Her yönden gelen ortalama ışık: gökyüzünden (küresel harmoniklerin sabit terimi) ya da tek renk ortam ışığı.
float3 fogAmbient() {
	if (u_SkyParams.w > 0.5)
		return max(u_DiffuseSH[0].rgb * 0.282095, 0.0);
	return u_AmbientColor.rgb;
}

// Gölgesiz sisin bir ışın yönünde saçtığı ışık (birim saçılma başına).
float3 fogUniformLight(float3 direction) {
	float3 light = fogAmbient();
	light += u_LightColor.rgb * (FogPI * fogPhase(dot(direction, -u_LightDirection.xyz)));
	return light * u_FogColor.rgb;
}

// Hacmin bir derinlikteki birikmiş değeri (dilimin uzak kenarı; ilk dilimin içinde 0'dan doğrusal).
float4 fogSampleVolume(Texture3D<float4> volume, float2 uv, float coordinate, float slices) {
	const float w = max(coordinate - 0.5 / slices, 0.5 / slices);
	const float4 value = volume.SampleLevel(u_LinearClamp, float3(uv, w), 0.0);
	return lerp(float4(0.0, 0.0, 0.0, 1.0), value, saturate(coordinate * slices));
}

// Kameradan görüş derinliğine kadar havanın saçtığı ışık (rgb) ve geçirgenliği (a): son renk = rgb + a x yüzey.
// sky: gökyüzü pikseli (hava perspektifi yok: gökyüzü atmosferi zaten içerir; sis sonsuza kadar).
float4 fogAndAtmosphere(float2 uv, float viewDepth, bool sky) {
	float4 result = float4(0.0, 0.0, 0.0, 1.0);
	if (!sky && u_AerialPerspective.x > 0.5) {
		const float coordinate = sqrt(saturate(viewDepth / u_AerialPerspective.y));
		result = fogSampleVolume(u_AerialPerspectiveLut, uv, coordinate, u_AerialPerspective.z);
	}
	if (u_FogColor.w > 0.5) {
		const FogRay ray = fogRay(uv);
		// Hacmin ötesi analitik (hacim yoksa hepsi).
		const float rayLength = sky ? FogSkyDistance : viewDepth / ray.cosView;
		const float volumeEnd = u_FogVolume.x / ray.cosView;
		const float transmittance = exp(-fogOpticalDepth(ray.origin.y, ray.direction.y, volumeEnd, rayLength));
		result = float4(fogUniformLight(ray.direction) * (1.0 - transmittance) + transmittance * result.rgb, transmittance * result.a);
		if (u_FogVolume.x > 0.0) {
			const float coordinate = sky ? 1.0 : saturate(fogSliceCoordinate(viewDepth));
			const float4 volume = fogSampleVolume(u_FogIntegrated, uv, coordinate, u_FogVolume.w);
			result = float4(volume.rgb + volume.a * result.rgb, volume.a * result.a);
		}
	}
	return result;
}

// Bir yüzeye (saydam materyaller kendi shader'ında) sis ve hava perspektifi. pixel: SV_Position.xy.
float3 applyFog(float3 color, float2 pixel, float3 worldPosition) {
	if (u_FogColor.w < 0.5 && u_AerialPerspective.x < 0.5)
		return color;
	const float viewDepth = dot(worldPosition - u_CameraPosition.xyz, u_CameraForward.xyz);
	const float4 fog = fogAndAtmosphere(pixel * u_ViewportSize.zw, viewDepth, false);
	return fog.rgb + fog.a * color;
}

#endif
