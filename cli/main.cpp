#include <verya/core/CrashHandler.h>
#include <verya/editor/CliRunner.h>

int main(int argc, char **argv)
{
	verya::CrashHandler::install("logs");
	return verya::CliRunner::run(argc, argv);
}
