#ifndef CLASS_VERYA_EDITOR_SESSION
#define CLASS_VERYA_EDITOR_SESSION

#include <verya/core/Types.h>
#include <string>

namespace verya {

/// Skeleton editor session placeholder (expanded in M5)
class EditorSession
{
  public:
	EditorSession() = default;
	std::string version() const { return "0.1.0"; }
};

}

#endif
