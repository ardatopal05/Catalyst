#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/UUID.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace Catalyst {
	// Hazır şekiller: scene.createPrimitive ve Mesh::primitive için.
	enum class PrimitiveType : uint8_t { Cube, Sphere, Capsule, Plane, Quad };

	// Asset referansları: projedeki bir dosyayı (ya da motorun hazır asset'lerini) gösterir. Küçük tanıtıcılardır,
	// kopyalamak ucuzdur; kopyalar aynı asset'i gösterir. Dosya taşınsa ya da adı değişse de referans kopmaz.
	// Bir script'in public alanı olarak yazılırsa sahneyle birlikte kaydedilir ve Inspector'dan seçilir.

	// Bir resim (renk, normal map, maske...).
	class CATALYST_API Texture {
	public:
		Texture() = default;
		explicit Texture(UUID id) : m_id(id) {}

		// Asset var ve bir texture mı.
		bool isValid() const;
		explicit operator bool() const { return isValid(); }
		UUID getID() const { return m_id; }
		std::string getName() const;
		// Yüklenmemişse 0.
		uint32_t getWidth() const;
		uint32_t getHeight() const;

		// Asset klasörüne göre yol: Texture::load("textures/Tugla.png"). Bulunamazsa geçersiz Texture.
		static Texture load(std::string_view path);
		static Texture white();
		static Texture black();

		bool operator==(const Texture&) const = default;
	private:
		UUID m_id = UUID::invalid();
	};

	// Bir şeklin geometrisi: bir modelin parçası ya da hazır bir şekil (Mesh::primitive(PrimitiveType::Cube)).
	class CATALYST_API Mesh {
	public:
		Mesh() = default;
		explicit Mesh(UUID id) : m_id(id) {}

		bool isValid() const;
		explicit operator bool() const { return isValid(); }
		UUID getID() const { return m_id; }
		std::string getName() const;

		static Mesh primitive(PrimitiveType type);

		bool operator==(const Mesh&) const = default;
	private:
		UUID m_id = UUID::invalid();
	};

	// Bir yüzeyin nasıl görüneceği: renk, metaliklik, pürüzlülük, texture'lar. Parametre isimleri materyalin shader'ından
	// gelir (varsayılan shader'da "BaseColor", "Metallic", "Roughness", "EmissiveColor", "EmissiveIntensity",
	// "NormalScale", "OcclusionStrength", "AlbedoMap", "NormalMap", "MetallicRoughnessMap", "OcclusionMap",
	// "EmissiveMap"). Renkler, renk seçicide görünen değerdir.
	//
	// Değişiklik bu materyali kullanan her nesneyi etkiler (materyal paylaşılır). Yalnızca bir nesneyi
	// değiştirmek için önce kopyalayın:  Material own = renderer->materials[0].clone(); own.setColor(Color::red);
	class CATALYST_API Material {
	public:
		Material() = default;
		explicit Material(UUID id) : m_id(id) {}

		bool isValid() const;
		explicit operator bool() const { return isValid(); }
		UUID getID() const { return m_id; }
		std::string getName() const;

		// Ana renk ("BaseColor").
		Color getColor() const;
		void setColor(const Color& color) const;
		Color getColor(std::string_view name) const;
		void setColor(std::string_view name, const Color& color) const;
		float getFloat(std::string_view name) const;
		void setFloat(std::string_view name, float value) const;
		Texture getTexture(std::string_view name) const;
		void setTexture(std::string_view name, const Texture& texture) const;
		bool hasParameter(std::string_view name) const;

		// Aynı ayarlarla yeni bir materyal (dosyaya kaydedilmez).
		Material clone() const;

		// Asset klasörüne göre yol: Material::load("materials/Kirmizi.cmat"). Bulunamazsa geçersiz Material.
		static Material load(std::string_view path);
		// Beyaz, varsayılan shader'lı materyal.
		static Material defaultMaterial();

		bool operator==(const Material&) const = default;
	private:
		UUID m_id = UUID::invalid();
	};

	// Kaydedilmiş bir nesne (alt nesneleri ve bütün bileşenleriyle): sahneye istenildiği kadar konabilir.
	// Editörde Hiyerarşi'den Proje paneline sürükleyerek oluşturulur; oyun kodundan scene.instantiate(prefab) ile.
	//
	//   Prefab bullet;   // Inspector'dan atanır
	//   ...
	//   getScene().instantiate(bullet, getTransform().position, getTransform().rotation);
	class CATALYST_API Prefab {
	public:
		Prefab() = default;
		explicit Prefab(UUID id) : m_id(id) {}

		bool isValid() const;
		explicit operator bool() const { return isValid(); }
		UUID getID() const { return m_id; }
		std::string getName() const;

		// Asset klasörüne göre yol: Prefab::load("prefabs/Mermi.cprefab"). Bulunamazsa geçersiz Prefab.
		static Prefab load(std::string_view path);

		bool operator==(const Prefab&) const = default;
	private:
		UUID m_id = UUID::invalid();
	};

	// Bir animasyon klibi: bir modelin içinden gelir (glTF animasyonları, model sahneye eklenince kökündeki Animator'a konur).
	// Animator oynatır: animator->play(walk) ya da adıyla animator->play("Walk").
	class CATALYST_API AnimationClip {
	public:
		AnimationClip() = default;
		explicit AnimationClip(UUID id) : m_id(id) {}

		bool isValid() const;
		explicit operator bool() const { return isValid(); }
		UUID getID() const { return m_id; }
		std::string getName() const;
		// Süre (saniye). Modeli yüklenmemişse yüklemeyi başlatır ve 0 döner.
		float getLength() const;

		bool operator==(const AnimationClip&) const = default;
	private:
		UUID m_id = UUID::invalid();
	};

	// Bir ses dosyası (.wav, .mp3, .ogg, .flac). AudioSource ile çalınır.
	//
	//   AudioClip coin;   // Inspector'dan atanır
	//   ...
	//   getComponent<AudioSource>()->playOneShot(coin);
	class CATALYST_API AudioClip {
	public:
		AudioClip() = default;
		explicit AudioClip(UUID id) : m_id(id) {}

		bool isValid() const;
		explicit operator bool() const { return isValid(); }
		UUID getID() const { return m_id; }
		std::string getName() const;
		// Süre (saniye). Yüklenmemişse yüklemeyi başlatır ve 0 döner.
		float getLength() const;

		// Asset klasörüne göre yol: AudioClip::load("sounds/Coin.wav"). Bulunamazsa geçersiz AudioClip.
		static AudioClip load(std::string_view path);

		bool operator==(const AudioClip&) const = default;
	private:
		UUID m_id = UUID::invalid();
	};

	// Bir yazı tipi (.ttf, .otf): oyun arayüzündeki yazıların (UIText) harf şekilleri. Her boyutta keskin çizilir.
	// Boş bırakılan yazılar motorun hazır yazı tipini (Font::defaultFont()) kullanır.
	//
	//   Font title;   // Inspector'dan atanır
	//   ...
	//   getComponent<UIText>()->font = title;
	class CATALYST_API Font {
	public:
		Font() = default;
		explicit Font(UUID id) : m_id(id) {}

		bool isValid() const;
		explicit operator bool() const { return isValid(); }
		UUID getID() const { return m_id; }
		std::string getName() const;

		// Asset klasörüne göre yol: Font::load("fonts/Baslik.ttf"). Bulunamazsa geçersiz Font.
		static Font load(std::string_view path);
		// Motorun hazır yazı tipi (Inter).
		static Font defaultFont();

		bool operator==(const Font&) const = default;
	private:
		UUID m_id = UUID::invalid();
	};
}
