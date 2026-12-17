#include <verya/editor/EditorRegistries.h>
#include <algorithm>
#include <cctype>
#include <sstream>

namespace verya {

namespace {

std::string trimCopy(const std::string &s)
{
	size_t start = 0;
	while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
		++start;
	size_t end = s.size();
	while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
		--end;
	return s.substr(start, end - start);
}

int keyOrderRank(const std::string &k)
{
	if (k == "Ctrl")
		return 0;
	if (k == "Shift")
		return 1;
	if (k == "Alt")
		return 2;
	return 3;
}

std::string normalizeSingleKey(const std::string &raw)
{
	std::string s = trimCopy(raw);
	if (s.empty())
		return {};
	std::string low = s;
	std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	if (low == "ctrl" || low == "control")
		return "Ctrl";
	if (low == "shift")
		return "Shift";
	if (low == "alt")
		return "Alt";
	if (low == "esc" || low == "escape")
		return "Esc";
	if (low == "del" || low == "delete")
		return "Delete";
	if (low == "enter" || low == "return")
		return "Enter";
	if (low == "space")
		return "Space";
	if (low == "plus" || low == "+")
		return "Plus";
	if (low == "comma" || low == ",")
		return ",";
	if (s.size() == 1)
		return std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(s[0]))));
	s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
	return s;
}

} // namespace

///////////////////////////////////////////////////////////
// EditorModuleRegistry
///////////////////////////////////////////////////////////

void EditorModuleRegistry::registerModule(const EditorModuleDescriptor &desc)
{
	for (auto &m : modules_)
	{
		if (m.id == desc.id)
		{
			m = desc;
			if (visibility_.find(desc.id) == visibility_.end())
				visibility_[desc.id] = desc.defaultVisible;
			return;
		}
	}
	modules_.push_back(desc);
	if (visibility_.find(desc.id) == visibility_.end())
		visibility_[desc.id] = desc.defaultVisible;
}

const EditorModuleDescriptor *EditorModuleRegistry::findModule(const std::string &id) const
{
	for (const auto &m : modules_)
	{
		if (m.id == id)
			return &m;
	}
	return nullptr;
}

bool EditorModuleRegistry::isVisible(const std::string &id) const
{
	auto it = visibility_.find(id);
	if (it != visibility_.end())
		return it->second;
	if (const auto *m = findModule(id))
		return m->defaultVisible;
	return true;
}

void EditorModuleRegistry::setVisible(const std::string &id, bool visible)
{
	if (const auto *m = findModule(id))
	{
		if (!m->closable && !visible)
			return;
	}
	visibility_[id] = visible;
}

void EditorModuleRegistry::resetDefaults()
{
	for (const auto &m : modules_)
		visibility_[m.id] = m.defaultVisible;
}

void EditorModuleRegistry::importVisibilityMap(const std::unordered_map<std::string, bool> &map)
{
	for (const auto &kv : map)
	{
		if (const auto *m = findModule(kv.first))
		{
			visibility_[kv.first] = (!m->closable) ? true : kv.second;
		}
		else
		{
			visibility_[kv.first] = kv.second;
		}
	}
}

///////////////////////////////////////////////////////////
// KeyChord & ShortcutRegistry
///////////////////////////////////////////////////////////

std::string KeyChord::toString() const
{
	std::string out;
	for (size_t i = 0; i < keys.size(); ++i)
	{
		if (i > 0)
			out += "+";
		out += keys[i];
	}
	return out;
}

KeyChord KeyChord::parse(const std::string &str)
{
	KeyChord chord;
	std::stringstream ss(str);
	std::string tok;
	while (std::getline(ss, tok, '+'))
	{
		const std::string nk = normalizeSingleKey(tok);
		if (nk.empty())
			continue;
		if (std::find(chord.keys.begin(), chord.keys.end(), nk) != chord.keys.end())
			continue;
		if (chord.keys.size() < 3)
			chord.keys.push_back(nk);
	}
	std::stable_sort(chord.keys.begin(), chord.keys.end(), [](const std::string &a, const std::string &b) {
		return keyOrderRank(a) < keyOrderRank(b);
	});
	return chord;
}

bool KeyChord::operator==(const KeyChord &other) const
{
	return keys == other.keys;
}

void ShortcutRegistry::registerAction(const std::string &id, const std::string &labelKey, const std::string &defaultChordStr)
{
	const KeyChord def = KeyChord::parse(defaultChordStr);
	for (auto &a : actions_)
	{
		if (a.id == id)
		{
			a.labelKey = labelKey;
			a.defaultChord = def;
			if (a.currentChord.empty())
				a.currentChord = def;
			return;
		}
	}
	ShortcutAction act;
	act.id = id;
	act.labelKey = labelKey;
	act.defaultChord = def;
	act.currentChord = def;
	actions_.push_back(std::move(act));
}

const ShortcutAction *ShortcutRegistry::findAction(const std::string &id) const
{
	for (const auto &a : actions_)
	{
		if (a.id == id)
			return &a;
	}
	return nullptr;
}

std::string ShortcutRegistry::findConflict(const std::string &actionId, const KeyChord &chord) const
{
	if (chord.empty())
		return {};
	for (const auto &a : actions_)
	{
		if (a.id != actionId && !a.currentChord.empty() && a.currentChord == chord)
			return a.id;
	}
	return {};
}

bool ShortcutRegistry::trySetChord(const std::string &actionId, const KeyChord &chord, std::string &outConflictActionId)
{
	outConflictActionId.clear();
	if (chord.empty() || chord.keys.size() > 3)
		return false;

	const std::string conflict = findConflict(actionId, chord);
	if (!conflict.empty())
	{
		outConflictActionId = conflict;
		return false;
	}

	for (auto &a : actions_)
	{
		if (a.id == actionId)
		{
			a.currentChord = chord;
			return true;
		}
	}
	return false;
}

void ShortcutRegistry::resetDefaults()
{
	for (auto &a : actions_)
		a.currentChord = a.defaultChord;
}

std::unordered_map<std::string, std::string> ShortcutRegistry::exportMap() const
{
	std::unordered_map<std::string, std::string> map;
	for (const auto &a : actions_)
	{
		if (!a.currentChord.empty())
			map[a.id] = a.currentChord.toString();
	}
	return map;
}

void ShortcutRegistry::importMap(const std::unordered_map<std::string, std::string> &map)
{
	for (const auto &kv : map)
	{
		const KeyChord c = KeyChord::parse(kv.second);
		if (!c.empty())
		{
			std::string conflict;
			trySetChord(kv.first, c, conflict);
		}
	}
}

///////////////////////////////////////////////////////////
// ContextMenuRegistry
///////////////////////////////////////////////////////////

void ContextMenuRegistry::registerItem(const std::string &scope, const ContextMenuItem &item)
{
	auto &vec = scopes_[scope];
	for (auto &existing : vec)
	{
		if (existing.id == item.id)
		{
			existing = item;
			return;
		}
	}
	vec.push_back(item);
	std::stable_sort(vec.begin(), vec.end(), [](const ContextMenuItem &a, const ContextMenuItem &b) {
		return a.order < b.order;
	});
}

std::vector<ContextMenuItem> ContextMenuRegistry::items(const std::string &scope) const
{
	auto it = scopes_.find(scope);
	if (it == scopes_.end())
		return {};
	return it->second;
}

void ContextMenuRegistry::clearScope(const std::string &scope)
{
	scopes_.erase(scope);
}

}
