#include <verya/core/Log.h>
#include <verya/editor/EditorSession.h>

int main(int /*argc*/, char ** /*argv*/)
{
	verya::EditorSession session;
	VERYA_LOG_INFO("CLI", "Verya CLI v", session.version(), " ready.");
	return 0;
}
