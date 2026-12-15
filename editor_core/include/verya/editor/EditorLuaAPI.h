#ifndef CLASS_VERYA_EDITOR_LUA_API
#define CLASS_VERYA_EDITOR_LUA_API

#include <verya/editor/EditorSession.h>
#include <string>

namespace verya {

/// Executes Lua automation scripts with full `editor.*` control (zero GUI required)
class EditorLuaRunner
{
  public:
	static bool executeFile(EditorSession &session, const std::string &scriptPath, std::string &outError);
	static bool executeString(EditorSession &session, const std::string &code, const std::string &chunkName, std::string &outError);
};

}

#endif
