// CatalystHeaderTool: script başlıklarını tarar ve public alanlarını kaydeden C++ dosyasını üretir (roadmap 6.1).
//
//   CatalystHeaderTool --output <üretilen.cpp> <script klasörü>...
//
// Derlemeden önce MSBuild çalıştırır (sandbox.vcxproj; Faz 8'de kullanıcı projeleri). Üretilen dosya yalnızca içeriği
// değiştiyse yazılır: script'ler değişmediyse yeniden derleme olmaz. Uyarılar Visual Studio'nun hata listesinde görünür.
#include "HeaderParser.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

using namespace Catalyst::HeaderTool;

namespace {
	std::string readFile(const std::filesystem::path& path, bool& ok) {
		std::ifstream file(path, std::ios::binary);
		ok = static_cast<bool>(file);
		std::ostringstream text;
		text << file.rdbuf();
		return text.str();
	}

	int usage() {
		std::cerr << "Kullanim: CatalystHeaderTool --output <uretilen.cpp> <script klasoru>...\n";
		return 2;
	}
}

int main(int argc, char** argv) {
	std::filesystem::path output;
	std::vector<std::filesystem::path> roots;
	for (int i = 1; i < argc; ++i) {
		const std::string argument = argv[i];
		if (argument == "--output" && i + 1 < argc)
			output = std::filesystem::path(argv[++i]);
		else
			roots.push_back(std::filesystem::path(argument));
	}
	if (output.empty() || roots.empty())
		return usage();

	std::vector<std::pair<std::filesystem::path, std::string>> headers;	// mutlak yol, include yolu
	for (const std::filesystem::path& root : roots) {
		std::error_code ec;
		if (!std::filesystem::is_directory(root, ec)) {
			std::cerr << root.string() << ": error CHT001: script klasoru bulunamadi.\n";
			return 1;
		}
		for (auto it = std::filesystem::recursive_directory_iterator(root, ec); it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
			if (ec)
				break;
			const std::string extension = it->path().extension().string();
			if (it->is_regular_file(ec) && (extension == ".h" || extension == ".hpp"))
				headers.emplace_back(it->path(), std::filesystem::relative(it->path(), root, ec).generic_string());
		}
	}
	std::sort(headers.begin(), headers.end(), [](const auto& a, const auto& b) { return a.second < b.second; });

	std::vector<ParseResult> results;
	std::vector<std::string> includes;
	std::vector<Diagnostic> warnings;
	for (const auto& [path, include] : headers) {
		bool ok = false;
		const std::string text = readFile(path, ok);
		if (!ok) {
			std::cerr << path.string() << ": error CHT002: okunamadi.\n";
			return 1;
		}
		ParseResult result = parse(text, path.string());
		warnings.insert(warnings.end(), result.warnings.begin(), result.warnings.end());
		results.push_back(std::move(result));
		includes.push_back(include);
	}
	const std::string code = generate(results, includes, warnings);
	for (const Diagnostic& warning : warnings)
		std::cout << warning.file << "(" << warning.line << "): warning CHT100: " << warning.message << "\n";

	bool existingOk = false;
	if (readFile(output, existingOk) == code && existingOk)
		return 0;	// değişmedi: dosyaya dokunma (yeniden derleme olmasın)
	std::error_code ec;
	std::filesystem::create_directories(output.parent_path(), ec);
	std::ofstream file(output, std::ios::binary | std::ios::trunc);
	if (!file) {
		std::cerr << output.string() << ": error CHT003: yazilamadi.\n";
		return 1;
	}
	file << code;
	std::cout << "CatalystHeaderTool: " << headers.size() << " baslik tarandi -> " << output.filename().string() << "\n";
	return 0;
}
