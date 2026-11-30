#pragma once

#include <string>
#include <string_view>
#include <vector>

// CatalystHeaderTool'un ayrıştırıcısı (roadmap 6.1): script başlıklarında Behaviour'dan türeyen sınıfları ve public
// alanlarını bulur, onları kaydeden C++ kodunu üretir. Böylece kullanıcı bir alanın kaydedilmesi (sahneyle saklanması,
// Faz 7'den itibaren Inspector'da görünmesi) için hiçbir şey yazmaz (Unity'deki gibi).
//
// Tam bir C++ ayrıştırıcısı değildir; script'lerde kullanılan alt kümeyi anlar: sınıf/struct tanımları ve kalıtım,
// namespace'ler, erişim belirteçleri, veri üyeleri (varsayılan değerleriyle), enum class'lar, CATALYST_* özellik
// makroları. Fonksiyonları, iç içe tipleri, şablonları ve static/const üyeleri atlar. Anlamadığı ya da kaydedilemeyen
// public bir alan için uyarı verir (alan kaydedilmez, derleme sürer).
namespace Catalyst::HeaderTool {
	struct Diagnostic {
		std::string file;
		int line = 0;
		std::string message;
	};

	struct ParsedField {
		std::string name;
		std::string type;			// boşluksuz, "Catalyst::" öneki atılmış ("std::vector<Material>")
		int line = 0;
		bool hasRange = false;
		std::string rangeMin, rangeMax;	// kaynakta yazıldığı gibi
		bool hasMinimum = false;
		std::string minimum;
		std::string tooltip;		// tırnaklarıyla birlikte, C++ string literal'i
		bool hideInInspector = false;
		bool nonSerialized = false;
	};

	struct ParsedClass {
		std::string name;			// tam nitelikli ("Oyun::Rotator")
		std::string file;
		int line = 0;
		std::vector<std::string> bases;	// yazıldığı gibi
		std::vector<ParsedField> fields;	// yalnızca public veri üyeleri
		bool isAbstract = false;	// saf sanal fonksiyonu var: örneği oluşturulamaz, kaydedilmez (alanları türeyenlere geçer)
		bool isTemplate = false;
	};

	struct ParsedEnum {
		std::string name;			// tam nitelikli
		std::vector<std::string> values;
	};

	struct ParseResult {
		std::vector<ParsedClass> classes;
		std::vector<ParsedEnum> enums;
		std::vector<Diagnostic> warnings;
	};

	ParseResult parse(std::string_view text, std::string_view fileName);

	// Üretilen kaydın biçimi.
	enum class Output {
		StaticInit,	// uygulamanın içinde derlenen script'ler (sandbox): kayıt statik kurulumda
		Module,		// oyun modülü (GameModule.dll, roadmap 8.2): kayıt, motorun yükleyip çağırdığı tek giriş noktasında
					// (extern "C" catalystRegisterModule)
	};

	// Bütün dosyaların sonuçlarından kayıt kodunu üretir. includes: üretilen dosyanın include edeceği başlıklar (script
	// klasörüne göre). Kaydedilemeyen alanlar için uyarılar warnings'e eklenir.
	std::string generate(const std::vector<ParseResult>& files, const std::vector<std::string>& includes, std::vector<Diagnostic>& warnings,
		Output output = Output::StaticInit);

	// "std :: vector < Material >" -> "std::vector<Material>", "Catalyst::Vector3" -> "Vector3"
	std::string normalizeType(std::string_view type);
}
