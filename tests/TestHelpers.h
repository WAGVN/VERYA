#ifndef CLASS_VERYA_TEST_HELPERS
#define CLASS_VERYA_TEST_HELPERS

#include <doctest/doctest.h>
#include <verya/core/Log.h>
#include <verya/rhi/VulkanContext.h>
#include <cctype>
#include <cstdlib>
#include <string>

namespace verya_test {

inline bool isGpuRequiredByEnv()
{
	const char *env = std::getenv("VERYA_REQUIRE_GPU");
	if (!env || !*env)
		return false;
	std::string val(env);
	for (char &c : val)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return (val == "1" || val == "true" || val == "yes" || val == "on");
}

inline bool requireGpuOrSkip(verya::VulkanContext &rhi, const verya::VulkanContextDesc &desc, const char *testName)
{
	if (rhi.initialize(desc))
		return true;

	if (isGpuRequiredByEnv())
	{
		// Wrapped in std::string: doctest streams a bare const char* as a pointer, not as text.
		FAIL("VERYA_REQUIRE_GPU is set, but VulkanContext::initialize failed in ", std::string(testName));
		return false;
	}

	MESSAGE("[SKIP][GPU] ", std::string(testName), " skipped (no Vulkan GPU available; set VERYA_REQUIRE_GPU=1 to enforce)");
	return false;
}

} // namespace verya_test

#endif
