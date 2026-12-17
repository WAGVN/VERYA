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
	StackEntry entry;
	entry.cmd = std::move(command);
	entry.prevRevision = currentRevision_;
	entry.nextRevision = nextRevision_++;
	currentRevision_ = entry.nextRevision;
	undoStack_.push_back(std::move(entry));
	redoStack_.clear();
	return true;
}

bool CommandBus::undo()
{
	if (undoStack_.empty())
		return false;

	StackEntry entry = std::move(undoStack_.back());
	undoStack_.pop_back();
	if (!entry.cmd->undo())
		return false;

	ActionHistory::instance().record("EditorUndo", entry.cmd->description());
	currentRevision_ = entry.prevRevision;
	redoStack_.push_back(std::move(entry));
	return true;
}

bool CommandBus::redo()
{
	if (redoStack_.empty())
		return false;

	StackEntry entry = std::move(redoStack_.back());
	redoStack_.pop_back();
	if (!entry.cmd->execute())
		return false;

	ActionHistory::instance().record("EditorRedo", entry.cmd->description());
	currentRevision_ = entry.nextRevision;
	undoStack_.push_back(std::move(entry));
	return true;
}

void CommandBus::clear()
{
	undoStack_.clear();
	redoStack_.clear();
}

}
