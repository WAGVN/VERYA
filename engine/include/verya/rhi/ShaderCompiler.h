#ifndef CLASS_VERYA_SHADER_COMPILER
#define CLASS_VERYA_SHADER_COMPILER

#include <verya/core/Types.h>
#include <nvrhi/nvrhi.h>
#include <string>
#include <vector>

namespace verya {

/// Shader stage for GLSL 450 -> SPIR-V compilation
enum class ShaderStage : uint8
{
	VERTEX = 0,
	FRAGMENT,
	COMPUTE
};

/// Result of compiling GLSL source to Vulkan SPIR-V bytecode
struct ShaderCompileResult
{
	bool success = false;
	std::vector<uint32> spirv;
	std::string errorLog;
};

/// In-process GLSL 450 to SPIR-V compiler powered by glslang with optional disk caching
class ShaderCompiler
{
  public:
	/// Initializes glslang process-wide state (safe to call multiple times)
	static void initialize();
	/// Finalizes glslang process-wide state
	static void shutdown();

	/// Compiles GLSL 450 source string into Vulkan SPIR-V words
	static ShaderCompileResult compileGLSL(ShaderStage stage, const std::string &source, const std::string &debugName = "shader");

	/// Compiles a GLSL file (with optional SPIR-V cache directory) and creates an NVRHI shader handle
	static nvrhi::ShaderHandle createShaderFromGLSL(
	    nvrhi::IDevice *device,
	    ShaderStage stage,
	    const std::string &source,
	    const std::string &debugName = "shader",
	    const std::string &entryPoint = "main");

	/// Loads GLSL from disk, compiles (or uses SPIR-V cache), and creates an NVRHI shader handle
	static nvrhi::ShaderHandle loadShaderFromFile(
	    nvrhi::IDevice *device,
	    ShaderStage stage,
	    const std::string &glslPath,
	    const std::string &cacheDir = "");

	/// Creates an NVRHI shader directly from precompiled Vulkan SPIR-V words
	static nvrhi::ShaderHandle createShaderFromSpirv(
	    nvrhi::IDevice *device,
	    ShaderStage stage,
	    const uint32 *spirvWords,
	    size_t wordCount,
	    const std::string &debugName,
	    const std::string &entryPoint = "main");

	/// Loads a baked embedded SPIR-V shader compiled at build time (zero disk/source dependency)
	static nvrhi::ShaderHandle loadEmbeddedShader(
	    nvrhi::IDevice *device,
	    ShaderStage stage,
	    const std::string &shaderName,
	    const std::string &entryPoint = "main");

	/// Loads a shader from optional disk directory override, or falls back to baked embedded SPIR-V
	static nvrhi::ShaderHandle loadShader(
	    nvrhi::IDevice *device,
	    ShaderStage stage,
	    const std::string &shaderName,
	    const std::string &optionalDiskDir = "",
	    const std::string &entryPoint = "main");
};

}

#endif
