#ifndef CLASS_VERYA_CLI_RUNNER
#define CLASS_VERYA_CLI_RUNNER

#include <verya/editor/EditorSession.h>
#include <string>
#include <vector>

namespace verya {

/// Command-line interface for driving 100% of Verya Editor operations headlessly
class CliRunner
{
  public:
	static int run(int argc, char **argv);
	static int runArgs(const std::vector<std::string> &args);
	static void printHelp();
};

}

#endif
