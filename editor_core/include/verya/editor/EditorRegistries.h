#ifndef CLASS_VERYA_EDITOR_REGISTRIES
#define CLASS_VERYA_EDITOR_REGISTRIES

#include <verya/core/Types.h>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

/// Descriptor for a toggleable editor dock/module registered in Settings -> Modules
struct EditorModuleDescriptor
{
	std::string id;
	std::string titleKey;
	std::string defaultDockSlot;
	bool defaultVisible = true;
	bool closable = true;
};

/// Registry-driven editor module visibility manager (Settings -> Modules + right-click close)
class EditorModuleRegistry
{
  public:
	void registerModule(const EditorModuleDescriptor &desc);
	const EditorModuleDescriptor *findModule(const std::string &id) const;
	const std::vector<EditorModuleDescriptor> &modules() const { return modules_; }

	bool isVisible(const std::string &id) const;
	void setVisible(const std::string &id, bool visible);
	void resetDefaults();

	std::unordered_map<std::string, bool> exportVisibilityMap() const { return visibility_; }
	void importVisibilityMap(const std::unordered_map<std::string, bool> &map);

  private:
	std::vector<EditorModuleDescriptor> modules_;
	std::unordered_map<std::string, bool> visibility_;
};

/// Up to 3 ordered keys (e.g. W, Shift+W, Ctrl+Shift+S)
struct KeyChord
{
	std::vector<std::string> keys;

	std::string toString() const;
	static KeyChord parse(const std::string &str);
	bool empty() const { return keys.empty(); }
	bool operator==(const KeyChord &other) const;
	bool operator!=(const KeyChord &other) const { return !(*this == other); }
};

/// Registered configurable editor shortcut action
struct ShortcutAction
{
	std::string id;
	std::string labelKey;
	KeyChord defaultChord;
	KeyChord currentChord;
};

/// Central shortcut registry with conflict detection & persistence support
class ShortcutRegistry
{
  public:
	void registerAction(const std::string &id, const std::string &labelKey, const std::string &defaultChordStr);
	const ShortcutAction *findAction(const std::string &id) const;
	const std::vector<ShortcutAction> &actions() const { return actions_; }

	/// Returns conflicting action id (if any other action already uses chord), or empty string
	std::string findConflict(const std::string &actionId, const KeyChord &chord) const;

	/// Attempts to bind chord to actionId; fails cleanly with outConflictActionId if conflicting
	bool trySetChord(const std::string &actionId, const KeyChord &chord, std::string &outConflictActionId);

	void resetDefaults();
	std::unordered_map<std::string, std::string> exportMap() const;
	void importMap(const std::unordered_map<std::string, std::string> &map);

  private:
	std::vector<ShortcutAction> actions_;
};

/// Single item registered in an extensible context menu scope
struct ContextMenuItem
{
	std::string id;
	std::string labelKey;
	int order = 0;
	bool separatorBefore = false;
	std::function<bool()> isVisible;
	std::function<bool()> isEnabled;
	std::function<void()> onTrigger;
};

/// Reusable scoped context menu registry (Hierarchy entity, Viewport entity, Panel blank space, etc.)
class ContextMenuRegistry
{
  public:
	void registerItem(const std::string &scope, const ContextMenuItem &item);
	std::vector<ContextMenuItem> items(const std::string &scope) const;
	void clearScope(const std::string &scope);

  private:
	std::unordered_map<std::string, std::vector<ContextMenuItem>> scopes_;
};

}

#endif
