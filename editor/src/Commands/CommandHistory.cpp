#include "Commands/CommandHistory.h"

using namespace Catalyst::Editor;

void CommandHistory::execute(EditorContext& context, std::unique_ptr<Command> command) {
	if (!command)
		return;
	command->execute(context);
	++m_version;
	// Redo dalı atılır; kaydedilen konum o dalda kaldıysa artık geri dönülemez.
	if (m_position < m_commands.size()) {
		if (m_savedPosition && *m_savedPosition > m_position)
			m_savedPosition.reset();
		m_commands.resize(m_position);
	}
	// Kaydedilen konumdan sonra gelen komutlar birleştirilebilir (yoksa kaydetmeden önceki hale undo bozulur).
	if (m_position > 0 && m_savedPosition != m_position && m_commands.back()->mergeWith(*command))
		return;
	m_commands.push_back(std::move(command));
	++m_position;
	if (m_commands.size() > MaxCommands) {
		m_commands.erase(m_commands.begin());
		--m_position;
		if (m_savedPosition)
			m_savedPosition = *m_savedPosition > 0 ? std::optional<size_t>(*m_savedPosition - 1) : std::nullopt;
	}
}

bool CommandHistory::undo(EditorContext& context) {
	if (!canUndo())
		return false;
	--m_position;
	m_commands[m_position]->undo(context);
	++m_version;
	return true;
}

bool CommandHistory::redo(EditorContext& context) {
	if (!canRedo())
		return false;
	m_commands[m_position]->execute(context);
	++m_position;
	++m_version;
	return true;
}

void CommandHistory::clear() {
	m_commands.clear();
	m_position = 0;
	m_savedPosition = 0;
	m_forcedDirty = false;
	++m_version;
}
