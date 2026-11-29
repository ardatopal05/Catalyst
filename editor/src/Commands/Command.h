#pragma once
#include <string>

namespace Catalyst::Editor {
	struct EditorContext;

	// Editördeki her değişiklik bir komuttur (roadmap 7.2, undo/redo ilk günden). Paneller sahneye doğrudan yazmaz:
	// bir komut oluşturup CommandHistory::execute'a verir. Komutlar entity'leri kimlikleriyle tutar (pointer değil):
	// silinip geri gelen entity aynı kimliği taşır.
	class Command {
	public:
		virtual ~Command() = default;
		// Edit menüsünde görünen ad: "Geri al: Yeniden adlandır".
		virtual std::string getName() const = 0;
		// İlk çalıştırma ve redo.
		virtual void execute(EditorContext& context) = 0;
		virtual void undo(EditorContext& context) = 0;
		// Hemen ardından gelen komutu kendine katabilir mi (ör. aynı alanın art arda değişmesi)? true ise next atılır.
		virtual bool mergeWith(const Command& /*next*/) { return false; }
	};
}
