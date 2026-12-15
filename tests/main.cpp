#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>
#include <verya/rhi/ShaderCompiler.h>

int main(int argc, char **argv)
{
	doctest::Context context;
	context.applyCommandLine(argc, argv);
	const int res = context.run();
	verya::ShaderCompiler::shutdown();
	return res;
}
