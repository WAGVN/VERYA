#include <doctest/doctest.h>
#include <verya/core/Log.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/ShaderCompiler.h>
#include <verya/rhi/Texture2D.h>
#include <verya/rhi/VulkanContext.h>
#include <nvrhi/utils.h>

TEST_CASE("ShaderCompiler compiles pure-2D GLSL 450 to SPIR-V")
{
	const std::string vertSrc = R"(
#version 450
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 0) out vec2 vUV;
void main() {
	vUV = aUV;
	gl_Position = vec4(aPos, 0.0, 1.0);
}
)";
	const std::string fragSrc = R"(
#version 450
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oColor;
void main() {
	oColor = vec4(vUV, 0.5, 1.0);
}
)";

	const auto vs = verya::ShaderCompiler::compileGLSL(verya::ShaderStage::VERTEX, vertSrc, "test_2d.vert");
	const auto ps = verya::ShaderCompiler::compileGLSL(verya::ShaderStage::FRAGMENT, fragSrc, "test_2d.frag");
	CHECK(vs.success);
	CHECK_FALSE(vs.spirv.empty());
	CHECK(ps.success);
	CHECK_FALSE(ps.spirv.empty());
}

TEST_CASE("Headless VulkanContext + NVRHI creates pure-2D RenderTarget2D, compiles shader, clears and reads back RGBA8")
{
	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.appName = "VeryaRhiTest";
	desc.headless = true;
	desc.enableValidation = true;

	if (!rhi.initialize(desc))
	{
		WARN("Vulkan ICD unavailable in this environment; skipping GPU execution test");
		return;
	}

	REQUIRE(rhi.isValid());
	REQUIRE(rhi.device() != nullptr);
	REQUIRE(rhi.commandList() != nullptr);

	{
		auto vs = verya::ShaderCompiler::createShaderFromGLSL(
		    rhi.device(),
		    verya::ShaderStage::VERTEX,
		    "#version 450\nvoid main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n",
		    "headless_test.vert");
		CHECK(vs != nullptr);

		verya::Texture2D tex;
		CHECK(tex.createSolidColor(rhi.device(), rhi.commandList(), 64, 128, 255, 255, "TestSolid"));
		CHECK(tex.isValid());

		verya::RenderTarget2D rt;
		CHECK(rt.create(rhi.device(), 32, 32, nvrhi::Format::RGBA8_UNORM, "TestRT"));
		CHECK(rt.isValid());

		auto *cmd = rhi.commandList();
		cmd->open();
		nvrhi::utils::ClearColorAttachment(cmd, rt.framebuffer(), 0, nvrhi::Color(0.2f, 0.4f, 0.8f, 1.0f));
		cmd->close();
		rhi.device()->executeCommandList(cmd);

		std::vector<verya::uint8> pixels;
		CHECK(rt.readbackRGBA8(rhi.device(), cmd, pixels));
		REQUIRE(pixels.size() == 32 * 32 * 4);
		CHECK(pixels[0] == doctest::Approx(51).epsilon(2));
		CHECK(pixels[1] == doctest::Approx(102).epsilon(2));
		CHECK(pixels[2] == doctest::Approx(204).epsilon(2));
		CHECK(pixels[3] == 255);
		CHECK(rhi.validationErrorCount() == 0);
	}

	rhi.waitIdle();
	rhi.shutdown();
}
