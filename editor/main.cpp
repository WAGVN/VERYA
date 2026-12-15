#include "EditorApp.h"
#include <verya/core/CrashHandler.h>

int main(int argc, char **argv)
{
	verya::CrashHandler::install("logs");
	verya::EditorApp app;
	return app.run(argc, argv);
}
