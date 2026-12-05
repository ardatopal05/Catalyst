#include "Inspector/FieldDrawer.h"
#include "UI/EditorUI.h"
#include "Asset/AssetManager.h"
#include "Renderer/GpuMaterial.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

using namespace Catalyst;
using namespace Catalyst::Editor;

// Materyal asset'inin Inspector'ı. Parametreler ve texture yuvaları materyalin shader'ından (reflection) gelir; bilinen
// adlar okunur Türkçe etiket ve açıklamayla, bilinmeyenler kendi adıyla çizilir. Değişiklik o materyali kullanan her
// nesnede hemen görünür ve düzenleme bitince .cmat dosyasına yazılır (ayrıca kaydetmek gerekmez).

namespace {
	struct ParameterText {
		std::string_view name;
		const char* label;
		const char* tooltip;
		float speed = 0.01f;
		float min = 0.0f;
		float max = 0.0f;	// min == max: sınırsız
	};

	constexpr ParameterText ParameterTexts[] = {
		{ "BaseColor", "Renk", "Yüzeyin ana rengi; metallerde yansımanın rengi (altın sarı, bakır turuncu). Renk texture'ı varsa onunla "
			"çarpılır. Alfa, Maske modunda kesmeyi belirler." },
		{ "Metallic", "Metalik", "0: metal değil (taş, ahşap, plastik, kumaş, deri). 1: metal (demir, altın, bakır).\n"
			"Arası yalnızca paslı ya da tozlu metal gibi karışık yüzeyler için.", 0.01f, 0.0f, 1.0f },
		{ "Roughness", "Pürüzlülük", "0: ayna gibi pürüzsüz, keskin ve küçük parlama (cilalı metal, cam, ıslak taş).\n"
			"1: tamamen mat, parlama yok denecek kadar geniş (toprak, kumaş, tebeşir). Çoğu yüzey 0.3 - 0.8 arası.", 0.01f, 0.0f, 1.0f },
		{ "EmissiveColor", "Işıma", "Yüzeyin kendi yaydığı ışık (ekran, lamba camı, lav): gölgede de parlak görünür. Siyah: ışımaz." },
		{ "EmissiveIntensity", "Işıma gücü", "Işıma renginin çarpanı. 1'in üstü: ışıktan daha parlak (neon, kor, güneş gibi yanan yüzeyler).", 0.05f, 0.0f, 100.0f },
		{ "NormalScale", "Kabartma gücü", "Normal map'in yüzeye verdiği kabartma etkisi. 0: düz, 1: olduğu gibi.", 0.01f, 0.0f, 4.0f },
		{ "OcclusionStrength", "Ortam kapatma gücü", "Ortam kapatma texture'ının etkisi: girintiler ve köşeler ortam ışığını daha az alır. 0: etkisiz, 1: olduğu gibi.",
			0.01f, 0.0f, 1.0f },
		{ "AlphaCutoff", "Kesme eşiği", "Maske modunda alfası bu değerin altındaki pikseller çizilmez (yaprak, çit, kafes).", 0.01f, 0.0f, 1.0f },
		{ "Tiling", "Döşeme", "Texture'ların yüzeyde kaç kez tekrarlanacağı (yatay, dikey). 2: iki kez, daha küçük desen.", 0.01f },
	};

	struct TextureText {
		std::string_view name;
		const char* label;
		const char* tooltip;
	};

	constexpr TextureText TextureTexts[] = {
		{ "AlbedoMap", "Renk texture'ı", "Yüzeyin resmi; Renk ile çarpılır (beyaz Renk: resim olduğu gibi)." },
		{ "NormalMap", "Normal map", "Işıkla görünen ince kabartma (tuğla derzi, ahşap damarı). Bu texture'ın import ayarında sRGB kapalı olmalı." },
		{ "EmissiveMap", "Işıma texture'ı", "Yüzeyin hangi bölgelerinin ışıyacağı; Işıma rengiyle çarpılır." },
		{ "MetallicRoughnessMap", "Metalik/pürüzlülük", "Yeşil kanal pürüzlülük, mavi kanal metaliklik (glTF düzeni); Pürüzlülük ve "
			"Metalik değerleriyle çarpılır. Bu texture'ın import ayarında sRGB kapalı olmalı." },
		{ "OcclusionMap", "Ortam kapatma", "Kırmızı kanal: girintilerin ve köşelerin ortam ışığından ne kadar az aldığı (beyaz: hiç "
			"kapanmaz). Bu texture'ın import ayarında sRGB kapalı olmalı." },
	};

	const ParameterText* findParameterText(std::string_view name) {
		for (const ParameterText& text : ParameterTexts) {
			if (text.name == name)
				return &text;
		}
		return nullptr;
	}

	// Bilinen parametreler tablodaki sırayla (renk, ışıma, parlama...), bilinmeyenler shader'daki sırayla sonda.
	size_t parameterRank(std::string_view name) {
		for (size_t i = 0; i < std::size(ParameterTexts); ++i) {
			if (ParameterTexts[i].name == name)
				return i;
		}
		return std::size(ParameterTexts);
	}

	const TextureText* findTextureText(std::string_view name) {
		for (const TextureText& text : TextureTexts) {
			if (text.name == name)
				return &text;
		}
		return nullptr;
	}

	// Kesme eşiği yalnızca Maske modunda anlamlı.
	bool isMaskOnly(std::string_view name) {
		return name == "AlphaCutoff";
	}
}

void Catalyst::Editor::drawMaterialInspector(UUID material, const FieldContext& context) {
	AssetManager* assets = context.assets;
	const MaterialDefinition* current = assets ? assets->getMaterialDefinition(material) : nullptr;
	const MaterialLayout* layout = current ? assets->getMaterialLayout(material) : nullptr;
	if (!current || !layout) {
		Gui::hint(assets && assets->isLoading(material) ? "Yükleniyor..." : "Materyal okunamadı (ayrıntı Konsol'da).");
		return;
	}
	const AssetMetadata* metadata = assets->getMetadata(material);
	const bool editable = metadata && metadata->hasFile() && !metadata->parent.isValid() && !metadata->builtin;
	if (!editable) {
		if (metadata && metadata->builtin)
			Gui::hint("Motorun hazır materyali, değiştirilemez. Kendi materyalinizi Proje panelinde sağ tık > Oluştur > Materyal ile oluşturun.");
		else if (metadata && metadata->parent.isValid())
			Gui::hint("Bu materyal modelin içinden gelir ve burada değiştirilemez. Farklı bir görünüm için Proje panelinde yeni bir materyal "
				"oluşturun ve nesnenin MeshRenderer'ındaki Materials listesine sürükleyin.");
		else
			Gui::hint("Oyun kodunda oluşturulmuş materyal (dosyası yok).");
		ImGui::Spacing();
	}

	MaterialDefinition definition = *current;
	EditResult result;
	const bool masked = definition.alphaMode == AlphaMode::Mask;
	ImGui::BeginDisabled(!editable);
	if (Gui::beginProperties("##material")) {
		// Çizim modu en üstte: Kesme eşiği satırını etkiler.
		Gui::property("Alfa modu", "Opak: yüzey tamamen dolu çizilir.\nMaske: alfası Kesme eşiğinin altında kalan pikseller hiç çizilmez "
			"(yaprak, çit, kafes gibi delikli yüzeyler).");
		// Blend opak çizildiğinden ayrı bir seçenek olarak sunulmaz.
		int alphaMode = masked ? 1 : 0;
		result.track(ImGui::Combo("##alpha", &alphaMode, "Opak\0Maske\0"));
		if (alphaMode != (masked ? 1 : 0))
			definition.alphaMode = alphaMode == 1 ? AlphaMode::Mask : AlphaMode::Opaque;

		Gui::property("Çift taraflı", "Yüzeyin arkası da çizilir: tek katlı yüzeyler (yaprak, bayrak, kâğıt) arkadan bakınca kaybolmaz.");
		result.track(ImGui::Checkbox("##doubleSided", &definition.doubleSided));

		std::vector<const MaterialParameterInfo*> parameters;
		for (const MaterialParameterInfo& parameter : layout->parameters)
			parameters.push_back(&parameter);
		std::stable_sort(parameters.begin(), parameters.end(), [](const MaterialParameterInfo* a, const MaterialParameterInfo* b) {
			return parameterRank(a->name) < parameterRank(b->name);
		});
		for (const MaterialParameterInfo* entry : parameters) {
			const MaterialParameterInfo& parameter = *entry;
			const ParameterText* text = findParameterText(parameter.name);
			const auto it = definition.parameters.find(parameter.name);
			Vector4 value = it != definition.parameters.end() ? it->second : parameter.defaultValue;
			const Vector4 before = value;
			const float speed = text ? text->speed : 0.01f;
			const float min = text ? text->min : 0.0f;
			const float max = text ? text->max : 0.0f;
			const ImGuiSliderFlags clamp = min != max ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;

			Gui::property(text ? text->label : parameter.name.c_str(), text ? text->tooltip : nullptr);
			ImGui::PushID(parameter.name.c_str());
			ImGui::BeginDisabled(isMaskOnly(parameter.name) && definition.alphaMode != AlphaMode::Mask);
			switch (parameter.type) {
			case MaterialParameterType::Float:
				result.track(ImGui::DragFloat("##v", &value.x, speed, min, max, "%.3f", clamp));
				break;
			case MaterialParameterType::Float2:
				result.track(ImGui::DragFloat2("##v", &value.x, speed, min, max, "%.3f", clamp));
				break;
			case MaterialParameterType::Float3:
				result.track(ImGui::DragFloat3("##v", &value.x, speed, min, max, "%.3f", clamp));
				break;
			case MaterialParameterType::Float4:
				result.track(ImGui::DragFloat4("##v", &value.x, speed, min, max, "%.3f", clamp));
				break;
			case MaterialParameterType::Color3:
				result.track(ImGui::ColorEdit3("##v", &value.x, ImGuiColorEditFlags_Float));
				break;
			case MaterialParameterType::Color4:
				result.track(ImGui::ColorEdit4("##v", &value.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaPreviewHalf));
				break;
			case MaterialParameterType::Int:
			case MaterialParameterType::UInt: {
				int integer = static_cast<int>(value.x);
				result.track(ImGui::DragInt("##v", &integer));
				value.x = static_cast<float>(integer);
				break;
			}
			}
			ImGui::EndDisabled();
			ImGui::PopID();
			if (value != before)
				definition.parameters[parameter.name] = value;
		}

		for (const MaterialTextureInfo& slot : layout->textures) {
			const TextureText* text = findTextureText(slot.name);
			const auto it = definition.textures.find(slot.name);
			UUID texture = it != definition.textures.end() ? it->second : UUID::invalid();
			Gui::property(text ? text->label : slot.name.c_str(), text ? text->tooltip : nullptr);
			const EditResult edit = drawAssetField(slot.name.c_str(), texture, AssetType::Texture, context);
			result |= edit;
			if (edit.changed) {
				if (texture.isValid())
					definition.textures[slot.name] = texture;
				else
					definition.textures.erase(slot.name);
			}
		}
		Gui::endProperties();
	}
	ImGui::EndDisabled();

	if (!editable)
		return;
	if (definition != *current)
		assets->setMaterialDefinition(material, definition);	// sürüklerken de canlı görünsün
	if (result.committed)
		assets->saveMaterial(material);
}
