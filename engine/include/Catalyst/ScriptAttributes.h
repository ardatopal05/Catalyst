#pragma once

// Script alanlarının özellikleri (Unity'deki [Range], [Min], [Tooltip], [HideInInspector], [NonSerialized] karşılığı).
//
// Bir Behaviour'un public alanları kendiliğinden kaydedilir (sahneyle birlikte saklanır, Inspector'da görünür); bunun için bir şey yazmak gerekmez. İsterseniz alanın hemen üstüne:
//
//   CATALYST_RANGE(0, 720)              // Inspector'da sınırlı kaydırıcı
//   CATALYST_TOOLTIP("Derece/saniye")   // üzerine gelince açıklama
//   float speed = 90.0f;
//
//   CATALYST_MIN(0)                     // alt sınır (üst sınırı yok): Inspector'da bundan küçük girilemez
//   float jumpHeight = 2.0f;
//
//   CATALYST_HIDE_IN_INSPECTOR          // kaydedilir ama Inspector'da görünmez
//   int score = 0;
//
//   CATALYST_NON_SERIALIZED             // public ama kaydedilmez
//   float timer = 0.0f;
//
// Kaydedilebilen tipler: bool, int, unsigned, int64_t, uint64_t, float, double, std::string, Vector2/3/4, Quaternion,
// Color, UUID, Entity, Texture, Mesh, Material, Prefab, AudioClip, AnimationClip, AnimationCurve, enum'lar ve bunların std::vector'leri. Private alanlar kaydedilmez.
// Makrolar derleyici için boştur; script'leri tarayan araç (CatalystHeaderTool) okur.
#define CATALYST_RANGE(minimum, maximum)
#define CATALYST_MIN(minimum)
#define CATALYST_TOOLTIP(text)
#define CATALYST_HIDE_IN_INSPECTOR
#define CATALYST_NON_SERIALIZED
