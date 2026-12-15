#include <verya/editor/CommandBus.h>
#include <verya/core/ActionHistory.h>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool CommandBus::execute(std::unique_ptr<IEditorCommand> command)
{
	if (!command)
		return false;
	if (!command->execute())
		return false;

	ActionHistory::instance().record("EditorCommand", command->description());
	undoStack_.push_back(std::move(command));
	redoStack_.clear();
	return true;
}

bool CommandBus::undo()
{
	if (undoStack_.empty())
		return false;

	std::unique_ptr<IEditorCommand> cmd = std::move(undoStack_.back());
	undoStack_.pop_back();
	if (!cmd->undo())
		return false;

	ActionHistory::instance().record("EditorUndo", cmd->description());
	redoStack_.push_back(std::move(cmd));
	return true;
}

bool CommandBus::redo()
{
	if (redoStack_.empty())
		return false;

	std::unique_ptr<IEditorCommand> cmd = std::move(redoStack_.back());
	redoStack_.pop_back();
	if (!cmd->execute())
		return false;

	ActionHistory::instance().record("EditorRedo", cmd->description());
	undoStack_.push_back(std::move(cmd));
	return true;
}

void CommandBus::clear()
{
	undoStack_.clear();
	redoStack_.clear();
}

}
