#include "HeaderParser.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <functional>
#include <map>
#include <set>

using namespace Catalyst::HeaderTool;

namespace {
	enum class TokenKind { Identifier, Number, String, Char, Punct };

	struct Token {
		TokenKind kind = TokenKind::Punct;
		std::string text;
		int line = 0;
	};

	bool isIdentifierStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
	bool isIdentifierChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

	std::vector<Token> tokenize(std::string_view text) {
		std::vector<Token> tokens;
		int line = 1;
		bool lineStart = true;
		const size_t n = text.size();
		size_t i = 0;
		while (i < n) {
			const char c = text[i];
			const char next = i + 1 < n ? text[i + 1] : '\0';
			if (c == '\n') {
				++line;
				lineStart = true;
				++i;
				continue;
			}
			if (std::isspace(static_cast<unsigned char>(c))) {
				++i;
				continue;
			}
			if (c == '/' && next == '/') {
				while (i < n && text[i] != '\n')
					++i;
				continue;
			}
			if (c == '/' && next == '*') {
				i += 2;
				while (i + 1 < n && !(text[i] == '*' && text[i + 1] == '/')) {
					if (text[i] == '\n')
						++line;
					++i;
				}
				i += 2;
				continue;
			}
			if (c == '#' && lineStart) {
				// Önişlemci satırı (satır sonu '\' ile devam edebilir).
				while (i < n && text[i] != '\n') {
					if (text[i] == '\\' && i + 1 < n && text[i + 1] == '\n') {
						++line;
						i += 2;
						continue;
					}
					++i;
				}
				continue;
			}
			lineStart = false;
			Token token;
			token.line = line;
			if (c == '"' || c == '\'') {
				const char quote = c;
				size_t j = i + 1;
				while (j < n && text[j] != quote) {
					if (text[j] == '\\')
						++j;
					else if (text[j] == '\n')
						++line;
					++j;
				}
				token.kind = quote == '"' ? TokenKind::String : TokenKind::Char;
				token.text = std::string(text.substr(i, std::min(j + 1, n) - i));
				i = j + 1;
			}
			else if (isIdentifierStart(c)) {
				size_t j = i;
				while (j < n && isIdentifierChar(text[j]))
					++j;
				token.kind = TokenKind::Identifier;
				token.text = std::string(text.substr(i, j - i));
				// Ham string: R"(...)"
				if (token.text.ends_with('R') && j < n && text[j] == '"') {
					const size_t open = text.find('(', j);
					const std::string delimiter = ")" + std::string(text.substr(j + 1, open - j - 1)) + "\"";
					const size_t close = text.find(delimiter, open);
					const size_t end = close == std::string_view::npos ? n : close + delimiter.size();
					for (size_t k = j; k < end; ++k)
						line += text[k] == '\n' ? 1 : 0;
					token.kind = TokenKind::String;
					token.text = std::string(text.substr(i, end - i));
					j = end;
				}
				i = j;
			}
			else if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && std::isdigit(static_cast<unsigned char>(next)))) {
				size_t j = i;
				while (j < n) {
					const char d = text[j];
					if (isIdentifierChar(d) || d == '.' || d == '\'')
						++j;
					else if ((d == '+' || d == '-') && j > i && (text[j - 1] == 'e' || text[j - 1] == 'E' || text[j - 1] == 'p' || text[j - 1] == 'P'))
						++j;
					else
						break;
				}
				token.kind = TokenKind::Number;
				token.text = std::string(text.substr(i, j - i));
				i = j;
			}
			else if (c == ':' && next == ':') {
				token.text = "::";
				i += 2;
			}
			else {
				token.text = std::string(1, c);
				++i;
			}
			tokens.push_back(std::move(token));
		}
		return tokens;
	}

	struct Attributes {
		bool hasRange = false;
		std::string rangeMin, rangeMax;
		bool hasMinimum = false;
		std::string minimum;
		std::string tooltip;
		bool hideInInspector = false;
		bool nonSerialized = false;
		void clear() { *this = {}; }
	};

	std::string joinTokens(const std::vector<Token>& tokens, size_t begin, size_t end) {
		std::string result;
		for (size_t i = begin; i < end; ++i) {
			if (!result.empty() && tokens[i].kind == TokenKind::Identifier && (isIdentifierChar(result.back())))
				result += ' ';
			result += tokens[i].text;
		}
		return result;
	}

	class Parser {
	public:
		Parser(std::vector<Token> tokens, std::string_view file, ParseResult& result) : m_tokens(std::move(tokens)), m_file(file), m_result(result) {}

		void run() {
			parseScope();
		}
	private:
		bool at(std::string_view text, size_t offset = 0) const {
			return m_position + offset < m_tokens.size() && m_tokens[m_position + offset].text == text;
		}
		bool atEnd() const { return m_position >= m_tokens.size(); }
		const Token& current() const { return m_tokens[m_position]; }

		std::string qualify(const std::string& name) const {
			std::string result;
			for (const std::string& scope : m_scopes) {
				if (scope.empty())
					continue;
				result += scope + "::";
			}
			return result + name;
		}

		void warn(int line, std::string message) {
			m_result.warnings.push_back({ m_file, line, std::move(message) });
		}

		// '{' üzerindeyken eşleşen '}'nin sonrasına geçer.
		void skipBraces() {
			int depth = 0;
			while (!atEnd()) {
				if (at("{"))
					++depth;
				else if (at("}") && --depth == 0) {
					++m_position;
					return;
				}
				++m_position;
			}
		}

		// '<' üzerindeyken eşleşen '>'nin sonrasına geçer.
		void skipAngles() {
			int depth = 0;
			while (!atEnd()) {
				if (at("<"))
					++depth;
				else if (at(">") && --depth == 0) {
					++m_position;
					return;
				}
				else if (at(";") || at("{"))
					return;
				++m_position;
			}
		}

		// Bir bildirimi atlar: ';' ile biten ya da gövdesi '{...}' olan (fonksiyon). Kapsamı kapatan '}'de durur.
		void skipDeclaration() {
			int parens = 0;
			while (!atEnd()) {
				if (at("("))
					++parens;
				else if (at(")"))
					--parens;
				else if (at("{")) {
					skipBraces();
					if (parens <= 0) {
						if (at(";"))
							++m_position;
						return;
					}
					continue;
				}
				else if (at("}"))
					return;
				else if (at(";") && parens <= 0) {
					++m_position;
					return;
				}
				++m_position;
			}
		}

		void parseScope() {
			bool templateNext = false;
			while (!atEnd()) {
				if (at("}")) {
					++m_position;
					return;
				}
				if (at("namespace")) {
					++m_position;
					std::string name;
					while (!atEnd() && !at("{") && !at(";") && !at("="))
						name += current().text, ++m_position;
					if (!at("{")) {
						skipDeclaration();	// namespace takma adı
						continue;
					}
					++m_position;
					m_scopes.push_back(name);
					parseScope();
					m_scopes.pop_back();
					continue;
				}
				if (at("template")) {
					++m_position;
					if (at("<"))
						skipAngles();
					templateNext = true;
					continue;
				}
				if (at("class") || at("struct")) {
					parseClass(templateNext);
					templateNext = false;
					continue;
				}
				if (at("enum")) {
					parseEnum("");
					continue;
				}
				if (at("{")) {
					skipBraces();
					continue;
				}
				if (at("extern") || at("using") || at("typedef") || at("static_assert")) {
					skipDeclaration();
					continue;
				}
				templateNext = false;
				++m_position;
			}
		}

		void parseEnum(const std::string& prefix) {
			++m_position;	// enum
			if (at("class") || at("struct"))
				++m_position;
			if (atEnd() || current().kind != TokenKind::Identifier) {
				skipDeclaration();	// isimsiz enum
				return;
			}
			ParsedEnum parsed;
			parsed.name = prefix.empty() ? qualify(current().text) : prefix + current().text;
			++m_position;
			while (!atEnd() && !at("{") && !at(";"))
				++m_position;	// ": int" gibi alttaki tip
			if (!at("{")) {
				skipDeclaration();	// ön bildirim
				return;
			}
			++m_position;
			bool expectName = true;
			int depth = 0;
			while (!atEnd()) {
				if (at("}") && depth == 0) {
					++m_position;
					break;
				}
				if (at("(") || at("{"))
					++depth;
				else if (at(")") || at("}"))
					--depth;
				else if (at(",") && depth == 0)
					expectName = true;
				else if (expectName && current().kind == TokenKind::Identifier) {
					parsed.values.push_back(current().text);
					expectName = false;
				}
				++m_position;
			}
			if (at(";"))
				++m_position;
			m_result.enums.push_back(std::move(parsed));
		}

		void parseClass(bool isTemplate) {
			const bool isStruct = at("struct");
			++m_position;
			// [[...]], alignas(...), CATALYST_API gibi şeyler: isimden önceki son tanımlayıcıya kadar
			std::string name;
			int line = 0;
			while (!atEnd() && !at("{") && !at(":") && !at(";")) {
				if (at("[")) {
					while (!atEnd() && !at("]"))
						++m_position;
				}
				else if (at("(")) {
					int depth = 0;
					while (!atEnd()) {
						if (at("("))
							++depth;
						else if (at(")") && --depth == 0)
							break;
						++m_position;
					}
				}
				else if (current().kind == TokenKind::Identifier && current().text != "final") {
					name = current().text;
					line = current().line;
				}
				else if (at("<") || at("*") || at("&") || at("=") || at(",") || at(")")) {
					skipDeclaration();	// "struct X* p;" gibi bir değişken bildirimi
					return;
				}
				++m_position;
			}
			if (name.empty() || at(";")) {
				if (at(";"))
					++m_position;	// ön bildirim
				return;
			}
			ParsedClass parsed;
			parsed.name = qualify(name);
			parsed.file = m_file;
			parsed.line = line;
			parsed.isTemplate = isTemplate;
			if (at(":")) {
				++m_position;
				size_t begin = m_position;
				int angles = 0;
				const auto pushBase = [&](size_t end) {
					size_t first = begin;
					while (first < end && (m_tokens[first].text == "public" || m_tokens[first].text == "private" || m_tokens[first].text == "protected"
						|| m_tokens[first].text == "virtual"))
						++first;
					if (first < end)
						parsed.bases.push_back(normalizeType(joinTokens(m_tokens, first, end)));
				};
				while (!atEnd() && !(at("{") && angles == 0)) {
					if (at("<"))
						++angles;
					else if (at(">"))
						--angles;
					else if (at(",") && angles == 0) {
						pushBase(m_position);
						begin = m_position + 1;
					}
					++m_position;
				}
				pushBase(m_position);
			}
			if (!at("{")) {
				skipDeclaration();
				return;
			}
			++m_position;
			m_scopes.push_back(name);
			parseClassBody(parsed, isStruct);
			m_scopes.pop_back();
			// "} instance;" gibi bildiriciler
			while (!atEnd() && !at(";") && !at("}"))
				++m_position;
			if (at(";"))
				++m_position;
			m_result.classes.push_back(std::move(parsed));
		}

		void parseAttribute(Attributes& attributes) {
			const std::string name = current().text;
			++m_position;
			std::vector<std::vector<Token>> arguments;
			if (at("(")) {
				++m_position;
				int depth = 0;
				arguments.emplace_back();
				while (!atEnd()) {
					if (at("(")) {
						++depth;
					}
					else if (at(")")) {
						if (depth == 0) {
							++m_position;
							break;
						}
						--depth;
					}
					else if (at(",") && depth == 0) {
						arguments.emplace_back();
						++m_position;
						continue;
					}
					arguments.back().push_back(current());
					++m_position;
				}
			}
			const auto text = [](const std::vector<Token>& tokens) { return joinTokens(tokens, 0, tokens.size()); };
			if (name == "CATALYST_RANGE" && arguments.size() == 2) {
				attributes.hasRange = true;
				attributes.rangeMin = text(arguments[0]);
				attributes.rangeMax = text(arguments[1]);
			}
			else if (name == "CATALYST_MIN" && arguments.size() == 1) {
				attributes.hasMinimum = true;
				attributes.minimum = text(arguments[0]);
			}
			else if (name == "CATALYST_TOOLTIP" && !arguments.empty()) {
				// Yan yana string'ler birleştirilir ("a" "b").
				for (const Token& token : arguments[0]) {
					if (token.kind == TokenKind::String)
						attributes.tooltip += (attributes.tooltip.empty() ? "" : " ") + token.text;
				}
			}
			else if (name == "CATALYST_HIDE_IN_INSPECTOR") {
				attributes.hideInInspector = true;
			}
			else if (name == "CATALYST_NON_SERIALIZED") {
				attributes.nonSerialized = true;
			}
		}

		void parseClassBody(ParsedClass& parsed, bool isPublic) {
			Attributes attributes;
			while (!atEnd()) {
				const Token& token = current();
				if (token.text == "}") {
					++m_position;
					return;
				}
				if ((token.text == "public" || token.text == "private" || token.text == "protected") && at(":", 1)) {
					isPublic = token.text == "public";
					m_position += 2;
					continue;
				}
				if (token.kind == TokenKind::Identifier && token.text.starts_with("CATALYST_")) {
					parseAttribute(attributes);
					continue;
				}
				if (token.text == ";") {
					++m_position;
					continue;
				}
				if (token.text == "enum") {
					parseEnum(parsed.name + "::");
					attributes.clear();
					continue;
				}
				if (token.text == "class" || token.text == "struct" || token.text == "union" || token.text == "using" || token.text == "typedef"
					|| token.text == "friend" || token.text == "static_assert" || token.text == "template") {
					skipDeclaration();
					attributes.clear();
					continue;
				}
				parseMember(parsed, isPublic, attributes);
				attributes.clear();
			}
		}

		void parseMember(ParsedClass& parsed, bool isPublic, const Attributes& attributes) {
			// Bildirimin token'ları (gövdeler hariç) ve bitişi.
			const size_t begin = m_position;
			int parens = 0, angles = 0;
			size_t firstParen = SIZE_MAX, firstAssign = SIZE_MAX;
			bool hasBody = false;
			while (!atEnd()) {
				if (at("(")) {
					if (firstParen == SIZE_MAX && angles == 0 && firstAssign == SIZE_MAX)
						firstParen = m_position;
					++parens;
				}
				else if (at(")")) {
					--parens;
				}
				else if (at("<") && firstAssign == SIZE_MAX && parens == 0) {
					++angles;
				}
				else if (at(">") && firstAssign == SIZE_MAX && parens == 0 && angles > 0) {
					--angles;
				}
				else if (at("=") && parens == 0 && angles == 0 && firstAssign == SIZE_MAX) {
					firstAssign = m_position;
				}
				else if (at("{") && parens == 0) {
					// Fonksiyon gövdesi ya da süslü parantezli ilk değer.
					if (firstParen != SIZE_MAX) {
						hasBody = true;
						skipBraces();
						break;
					}
					skipBraces();
					continue;
				}
				else if (at("}") && parens == 0) {
					break;	// sınıf bitti (';' unutulmuş)
				}
				else if (at(";") && parens == 0) {
					break;
				}
				++m_position;
			}
			const size_t end = m_position;
			if (at(";"))
				++m_position;
			if (end <= begin)
				return;

			// Fonksiyon (ya da constructor): '(' ilk atamadan önce.
			if (firstParen != SIZE_MAX && (firstAssign == SIZE_MAX || firstParen < firstAssign)) {
				// "= 0" : saf sanal
				if (!hasBody && firstAssign != SIZE_MAX && firstAssign + 1 < end && m_tokens[firstAssign + 1].text == "0")
					parsed.isAbstract = true;
				return;
			}
			if (!isPublic)
				return;

			// Veri üyesi/üyeleri: "Tip ad [= değer], ad2 [= değer];"
			size_t typeBegin = begin;
			while (typeBegin < end) {
				const std::string& word = m_tokens[typeBegin].text;
				if (word == "static" || word == "constexpr" || word == "const")
					return;	// static / const üyeler kaydedilmez
				if (word == "mutable" || word == "inline" || word == "volatile") {
					++typeBegin;
					continue;
				}
				break;
			}
			// Bildiricileri ayır (açılı ve normal parantezlerin dışındaki virgüller).
			std::vector<std::pair<size_t, size_t>> declarators;
			{
				size_t start = typeBegin;
				int depthParens = 0, depthAngles = 0, depthBraces = 0;
				bool inInitializer = false;
				for (size_t i = typeBegin; i < end; ++i) {
					const std::string& text = m_tokens[i].text;
					if (text == "(") ++depthParens;
					else if (text == ")") --depthParens;
					else if (text == "{") { ++depthBraces; inInitializer = true; }
					else if (text == "}") --depthBraces;
					else if (text == "=" && depthParens == 0 && depthBraces == 0 && depthAngles == 0) inInitializer = true;
					else if (!inInitializer && text == "<") ++depthAngles;
					else if (!inInitializer && text == ">") --depthAngles;
					else if (text == "," && depthParens == 0 && depthAngles == 0 && depthBraces == 0) {
						declarators.emplace_back(start, i);
						start = i + 1;
						inInitializer = false;
					}
				}
				declarators.emplace_back(start, end);
			}
			std::string type;
			for (size_t d = 0; d < declarators.size(); ++d) {
				const auto [declBegin, declEnd] = declarators[d];
				// Adın bitişi: ilk '=', '{' ya da '[' (açılı parantez dışında)
				size_t nameEnd = declEnd;
				int depthAngles = 0;
				bool isArray = false;
				for (size_t i = declBegin; i < declEnd; ++i) {
					const std::string& text = m_tokens[i].text;
					if (text == "<") ++depthAngles;
					else if (text == ">") --depthAngles;
					else if (depthAngles == 0 && (text == "=" || text == "{" || text == "[" || text == ":")) {
						nameEnd = i;
						isArray = text == "[";
						break;
					}
				}
				if (nameEnd == declBegin || m_tokens[nameEnd - 1].kind != TokenKind::Identifier)
					continue;
				const Token& nameToken = m_tokens[nameEnd - 1];
				if (d == 0)
					type = joinTokens(m_tokens, declBegin, nameEnd - 1);
				std::string fieldType = normalizeType(type);
				// Sonraki bildiricilerde ad önündeki '*' / '&' bu bildiriciye aittir.
				for (size_t i = (d == 0 ? nameEnd - 1 : declBegin); i < nameEnd - 1; ++i)
					fieldType += m_tokens[i].text;
				if (attributes.nonSerialized)
					continue;
				ParsedField field;
				field.name = nameToken.text;
				field.type = isArray ? fieldType + "[]" : fieldType;
				field.line = nameToken.line;
				field.hasRange = attributes.hasRange;
				field.rangeMin = attributes.rangeMin;
				field.rangeMax = attributes.rangeMax;
				field.hasMinimum = attributes.hasMinimum;
				field.minimum = attributes.minimum;
				field.tooltip = attributes.tooltip;
				field.hideInInspector = attributes.hideInInspector;
				parsed.fields.push_back(std::move(field));
			}
		}

		std::vector<Token> m_tokens;
		size_t m_position = 0;
		std::string m_file;
		ParseResult& m_result;
		std::vector<std::string> m_scopes;
	};

	// Kaydedilebilen tipler: Reflection.h'taki FieldKind'lar (ScriptAttributes.h'taki liste).
	const std::set<std::string>& scalarTypes() {
		static const std::set<std::string> types = {
			"bool", "int", "int32_t", "std::int32_t", "signed int", "unsigned", "unsigned int", "uint32_t", "std::uint32_t",
			"int64_t", "std::int64_t", "long long", "uint64_t", "std::uint64_t", "unsigned long long", "float", "double",
			"std::string", "Vector2", "Vector3", "Vector4", "Quaternion", "Color", "UUID", "Entity", "Texture", "Mesh", "Material", "Prefab", "AudioClip", "AnimationClip", "AnimationCurve", "Font",
		};
		return types;
	}

	std::string stripGlobal(std::string name) {
		while (name.starts_with("::"))
			name.erase(0, 2);
		return name;
	}
}

std::string Catalyst::HeaderTool::normalizeType(std::string_view type) {
	std::string result;
	for (size_t i = 0; i < type.size(); ++i) {
		const char c = type[i];
		if (std::isspace(static_cast<unsigned char>(c))) {
			// Yalnızca iki kelime arasındaki boşluk kalır ("unsigned int").
			size_t j = i;
			while (j < type.size() && std::isspace(static_cast<unsigned char>(type[j])))
				++j;
			if (!result.empty() && isIdentifierChar(result.back()) && j < type.size() && isIdentifierChar(type[j]))
				result += ' ';
			i = j - 1;
			continue;
		}
		result += c;
	}
	for (size_t position = result.find("Catalyst::"); position != std::string::npos; position = result.find("Catalyst::", position)) {
		if (position >= 2 && result.compare(position - 2, 2, "::") == 0) {
			result.erase(position - 2, 12);
			position -= 2;
		}
		else {
			result.erase(position, 10);
		}
	}
	return stripGlobal(result);
}

std::string Catalyst::HeaderTool::generate(const std::vector<ParseResult>& files, const std::vector<std::string>& includes,
	std::vector<Diagnostic>& warnings, Output output) {
	std::map<std::string, const ParsedClass*> classes;
	std::map<std::string, const ParsedEnum*> enums;
	for (const ParseResult& file : files) {
		for (const ParsedClass& parsed : file.classes)
			classes[parsed.name] = &parsed;
		for (const ParsedEnum& parsed : file.enums)
			enums[parsed.name] = &parsed;
	}

	// Bir sınıfın bağlamında (namespace'i ve kendisi) bir ismi çözer: "Mode" -> "Oyun::Rotator::Mode".
	const auto resolve = [](const std::string& context, const std::string& name, const auto& table) -> std::string {
		std::string scope = context;
		for (;;) {
			const std::string candidate = scope.empty() ? name : scope + "::" + name;
			if (table.contains(candidate))
				return candidate;
			if (scope.empty())
				break;
			const size_t separator = scope.rfind("::");
			scope = separator == std::string::npos ? std::string() : scope.substr(0, separator);
		}
		return {};
	};

	std::map<std::string, bool> behaviourCache;
	std::function<bool(const ParsedClass&)> isBehaviour = [&](const ParsedClass& parsed) {
		if (const auto it = behaviourCache.find(parsed.name); it != behaviourCache.end())
			return it->second;
		behaviourCache[parsed.name] = false;	// döngülere karşı
		bool result = false;
		for (const std::string& base : parsed.bases) {
			if (base == "Behaviour") {
				result = true;
				break;
			}
			const std::string resolved = resolve(parsed.name, base, classes);
			if (!resolved.empty() && isBehaviour(*classes[resolved])) {
				result = true;
				break;
			}
		}
		behaviourCache[parsed.name] = result;
		return result;
	};

	std::set<std::string> usedEnums;
	// Alan tipini kayıt koduna uygun hale getirir; desteklenmiyorsa boş.
	const auto supportedType = [&](const ParsedClass& owner, const std::string& type) -> bool {
		const auto scalar = [&](const std::string& name) {
			if (scalarTypes().contains(name))
				return true;
			const std::string enumName = resolve(owner.name, name, enums);
			if (enumName.empty())
				return false;
			usedEnums.insert(enumName);
			return true;
		};
		if (type.starts_with("std::vector<") && type.ends_with(">")) {
			const std::string element = type.substr(12, type.size() - 13);
			return !element.starts_with("std::vector") && scalar(element);
		}
		return scalar(type);
	};

	std::string body;
	size_t registered = 0;
	for (const auto& [name, parsed] : classes) {
		if (!isBehaviour(*parsed) || parsed->isTemplate)
			continue;
		if (parsed->isAbstract)
			continue;	// örneği oluşturulamaz; alanları türeyen sınıflarda kaydedilir
		// Alanlar: önce temel sınıflarınki (Behaviour'dan türeyen ve taranmış olanlar), sonra kendisininki.
		std::vector<std::pair<const ParsedClass*, const ParsedField*>> fields;
		std::function<void(const ParsedClass&)> collect = [&](const ParsedClass& current) {
			for (const std::string& base : current.bases) {
				const std::string resolved = resolve(current.name, base, classes);
				if (!resolved.empty() && isBehaviour(*classes[resolved]))
					collect(*classes[resolved]);
			}
			for (const ParsedField& field : current.fields)
				fields.emplace_back(&current, &field);
		};
		collect(*parsed);

		body += std::format("\t\treflectBehaviour<::{}>()", name);
		for (const auto& [owner, field] : fields) {
			if (!supportedType(*owner, field->type)) {
				warnings.push_back({ owner->file, field->line,
					std::format("'{}::{}' ({}) kaydedilemiyor: desteklenmeyen tip. Kaydedilmesi gerekmiyorsa CATALYST_NON_SERIALIZED ya da private yapın.",
						owner->name, field->name, field->type) });
				continue;
			}
			std::string attributes;
			const auto add = [&](const std::string& part) { attributes += (attributes.empty() ? "" : ", ") + part; };
			if (field->hasRange) {
				add(std::format(".rangeMin = static_cast<float>({})", field->rangeMin));
				add(std::format(".rangeMax = static_cast<float>({})", field->rangeMax));
				add(".hasRange = true");
			}
			if (field->hasMinimum) {
				add(std::format(".minimum = static_cast<float>({})", field->minimum));
				add(".hasMinimum = true");
			}
			if (field->hideInInspector)
				add(".hideInInspector = true");
			if (!field->tooltip.empty())
				add(std::format(".tooltip = {}", field->tooltip));
			body += std::format("\n\t\t\t.field(\"{}\", &::{}::{}{})", field->name, name, field->name, attributes.empty() ? "" : ", { " + attributes + " }");
		}
		body += ";\n";
		++registered;
	}

	std::string enumCode;
	for (const std::string& name : usedEnums) {
		const ParsedEnum& parsed = *enums[name];
		enumCode += std::format("\t\treflectEnum<::{}>({{", name);
		for (size_t i = 0; i < parsed.values.size(); ++i)
			enumCode += std::format("{} {{ \"{}\", ::{}::{} }}", i == 0 ? "" : ",", parsed.values[i], name, parsed.values[i]);
		enumCode += " });\n";
	}

	std::string code;
	code += "// Bu dosya CatalystHeaderTool tarafından üretildi; elle düzenlemeyin (script'ler derlenirken yeniden üretilir).\n";
	code += "// Script'lerin public alanlarını kaydeder (roadmap 6.1): sahne dosyaları ve Inspector bunları kullanır.\n";
	code += "#include <Catalyst/Reflection.h>\n\n";
	for (const std::string& include : includes)
		code += std::format("#include \"{}\"\n", include);
	if (output == Output::Module) {
		// Motor modülü yüklerken bunu çağırır (ScriptModule); kayıtlar modüle aittir ve boşaltılırken silinir.
		code += "\nextern \"C\" __declspec(dllexport) void catalystRegisterModule() {\n";
		code += "\tusing namespace Catalyst::Reflection;\n";
		for (const std::string* part : { &enumCode, &body }) {
			// Gövde iki sekmeyle üretildi (statik kurulumdaki lambda için); fonksiyonda bir sekme.
			size_t start = 0;
			while (start < part->size()) {
				const size_t end = part->find('\n', start);
				std::string line = part->substr(start, end == std::string::npos ? std::string::npos : end - start);
				if (line.starts_with('\t'))
					line.erase(0, 1);
				code += line + "\n";
				if (end == std::string::npos)
					break;
				start = end + 1;
			}
		}
		code += "}\n";
	}
	else {
		code += "\nnamespace {\n";
		code += "\tconst bool s_scriptsRegistered = [] {\n";
		code += "\t\tusing namespace Catalyst::Reflection;\n";
		code += enumCode;
		code += body;
		code += "\t\treturn true;\n";
		code += "\t}();\n";
		code += "}\n";
	}
	code += std::format("// {} script\n", registered);
	return code;
}

ParseResult Catalyst::HeaderTool::parse(std::string_view text, std::string_view fileName) {
	ParseResult result;
	Parser parser(tokenize(text), fileName, result);
	parser.run();
	return result;
}
