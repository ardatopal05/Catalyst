#pragma once
#include <filesystem>
#include <string>
#include <string_view>

// Yol <-> metin. Motorun bütün metinleri (log, arayüz, asset yolları, dosyalar) UTF-8'dir. std::filesystem::path::string()
// ise Windows'ta sistem kod sayfasını kullanır: Türkçe karakterler bozulur, kod sayfasında olmayanlar (ör. Çince) exception
// fırlatır. Yolu metne çevirirken (ve metinden yol kurarken) bunlar kullanılır.
namespace Catalyst::PathText {
	inline std::string toUtf8(const std::filesystem::path& path) {
		const std::u8string text = path.u8string();
		return std::string(text.begin(), text.end());
	}

	// '/' ayırıcılı (asset yolları, dosyalara yazılan yollar).
	inline std::string toGenericUtf8(const std::filesystem::path& path) {
		const std::u8string text = path.generic_u8string();
		return std::string(text.begin(), text.end());
	}

	inline std::filesystem::path fromUtf8(std::string_view text) {
		return std::filesystem::path(std::u8string(text.begin(), text.end()));
	}
}
