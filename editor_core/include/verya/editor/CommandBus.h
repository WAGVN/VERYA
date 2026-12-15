#ifndef CLASS_VERYA_COMMAND_BUS
#define CLASS_VERYA_COMMAND_BUS

#include <verya/core/Types.h>
#include <memory>
#include <string>
#include <vector>

namespace verya {

/// Undoable/redoable editor command interface; every editor mutation passes through CommandBus
class IEditorCommand
{
  public:
	virtual ~IEditorCommand() = default;
	virtual bool execute() = 0;
	virtual bool undo() = 0;
	virtual std::string description() const = 0;
};

/// Central command dispatcher maintaining undo/redo stacks and feeding ActionHistory for crash logs
class CommandBus
{
  public:
	bool execute(std::unique_ptr<IEditorCommand> command);
	bool undo();
	bool redo();
	void clear();

	bool canUndo() const { return !undoStack_.empty(); }
	bool canRedo() const { return !redoStack_.empty(); }
	size_t undoCount() const { return undoStack_.size(); }
	size_t redoCount() const { return redoStack_.size(); }

  private:
	std::vector<std::unique_ptr<IEditorCommand>> undoStack_;
	std::vector<std::unique_ptr<IEditorCommand>> redoStack_;
};

}

#endif
