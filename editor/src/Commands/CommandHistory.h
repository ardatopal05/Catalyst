#pragma once
#include "Commands/Command.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Catalyst::Editor {
	// Undo/redo yığını. Kaydedildiği andaki konumu bilir: sahne "kirli" mi (başlıkta *, kapatırken soru).
	class CommandHistory {
	public:
		static constexpr size_t MaxCommands = 500;

		// Komutu çalıştırır ve yığına koyar (redo dalı atılır).
		void execute(EditorContext& context, std::unique_ptr<Command> command);
		bool undo(EditorContext& context);
		bool redo(EditorContext& context);

		bool canUndo() const { return m_position > 0; }
		bool canRedo() const { return m_position < m_commands.size(); }
		std::string getUndoName() const { return canUndo() ? m_commands[m_position - 1]->getName() : std::string(); }
		std::string getRedoName() const { return canRedo() ? m_commands[m_position]->getName() : std::string(); }

		// Yeni ya da açılan sahne: geçmiş sıfırlanır, durum "kaydedilmiş" sayılır.
		void clear();
		void markSaved() {
			m_savedPosition = m_position;
			m_forcedDirty = false;
		}
		// Kaydedilmemiş bir değişiklik var mı (komutla yapılmayan değişiklikler için markDirty).
		bool isDirty() const { return m_forcedDirty || m_savedPosition != m_position; }
		void markDirty() { m_forcedDirty = true; }
		// Her execute/undo/redo'da artar (paneller önbelleklerini yeniler).
		uint64_t getVersion() const { return m_version; }
	private:
		std::vector<std::unique_ptr<Command>> m_commands;
		size_t m_position = 0;							// [0, m_position) uygulanmış komutlar
		std::optional<size_t> m_savedPosition = 0;		// kaydedilen konum dal dışında kaldıysa boş
		bool m_forcedDirty = false;
		uint64_t m_version = 0;
	};
}
