#include <verya/rhi/ShaderCompiler.h>
#include <verya/core/Log.h>
#include <verya/generated/EmbeddedShaders.h>

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>

#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

namespace verya {

namespace {

std::mutex gGlslangMutex;
bool gGlslangInitialized = false;

EShLanguage toGlslangStage(ShaderStage stage)
{
	switch (stage)
	{
		case ShaderStage::VERTEX: return EShLangVertex;
		case ShaderStage::FRAGMENT: return EShLangFragment;
		case ShaderStage::COMPUTE: return EShLangCompute;
	}
	return EShLangVertex;
}

nvrhi::ShaderType toNvrhiShaderType(ShaderStage stage)
{
	switch (stage)
	{
		case ShaderStage::VERTEX: return nvrhi::ShaderType::Vertex;
		case ShaderStage::FRAGMENT: return nvrhi::ShaderType::Pixel;
		case ShaderStage::COMPUTE: return nvrhi::ShaderType::Compute;
	}
	return nvrhi::ShaderType::Vertex;
}

uint64 fnv1aHash64(const std::string &data)
{
	uint64 h = 14695981039346656037ULL;
	for (unsigned char c : data)
	{
		h ^= c;
		h *= 1099511628211ULL;
	}
	return h;
}

}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void ShaderCompiler::initialize()
{
	std::lock_guard<std::mutex> lock(gGlslangMutex);
	if (!gGlslangInitialized)
	{
		glslang::InitializeProcess();
		gGlslangInitialized = true;
	}
}

void ShaderCompiler::shutdown()
{
	std::lock_guard<std::mutex> lock(gGlslangMutex);
	if (gGlslangInitialized)
	{
		glslang::FinalizeProcess();
		gGlslangInitialized = false;
	}
}

ShaderCompileResult ShaderCompiler::compileGLSL(ShaderStage stage, const std::string &source, const std::string &debugName)
{
	initialize();

	ShaderCompileResult result;
	const EShLanguage lang = toGlslangStage(stage);
	glslang::TShader shader(lang);

	const char *sources[1] = { source.c_str() };
	const int lengths[1] = { static_cast<int>(source.size()) };
	const char *names[1] = { debugName.c_str() };
	shader.setStringsWithLengthsAndNames(sources, lengths, names, 1);

	shader.setEnvInput(glslang::EShSourceGlsl, lang, glslang::EShClientVulkan, 100);
	shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_2);
	shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_5);

	const EShMessages messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
	if (!shader.parse(GetDefaultResources(), 450, false, messages))
	{
		result.errorLog = std::string(shader.getInfoLog()) + "\n" + shader.getInfoDebugLog();
		VERYA_LOG_ERROR("Shader", "GLSL parse failed (", debugName, "): ", result.errorLog);
		return result;
	}

	glslang::TProgram program;
	program.addShader(&shader);
	if (!program.link(messages))
	{
		result.errorLog = std::string(program.getInfoLog()) + "\n" + program.getInfoDebugLog();
		VERYA_LOG_ERROR("Shader", "GLSL link failed (", debugName, "): ", result.errorLog);
		return result;
	}

	glslang::SpvOptions spvOptions;
	spvOptions.validate = true;
	std::vector<unsigned int> spv;
	glslang::GlslangToSpv(*program.getIntermediate(lang), spv, &spvOptions);

	result.spirv.assign(spv.begin(), spv.end());
	result.success = !result.spirv.empty();
	return result;
}

nvrhi::ShaderHandle ShaderCompiler::createShaderFromGLSL(
    nvrhi::IDevice *device,
    ShaderStage stage,
    const std::string &source,
    const std::string &debugName,
    const std::string &entryPoint)
{
	if (!device)
		return nullptr;

	const ShaderCompileResult compiled = compileGLSL(stage, source, debugName);
	if (!compiled.success)
		return nullptr;

	nvrhi::ShaderDesc desc;
	desc.shaderType = toNvrhiShaderType(stage);
	desc.debugName = debugName;
	desc.entryName = entryPoint;
	return device->createShader(desc, compiled.spirv.data(), compiled.spirv.size() * sizeof(uint32));
}

nvrhi::ShaderHandle ShaderCompiler::loadShaderFromFile(
    nvrhi::IDevice *device,
    ShaderStage stage,
    const std::string &glslPath,
    const std::string &cacheDir)
{
	if (!device)
		return nullptr;

	std::ifstream in(glslPath, std::ios::in | std::ios::binary);
	if (!in.is_open())
	{
		VERYA_LOG_ERROR("Shader", "Failed to open GLSL shader file: ", glslPath);
		return nullptr;
	}
	std::ostringstream oss;
	oss << in.rdbuf();
	const std::string source = oss.str();

	std::filesystem::path cachePath;
	if (!cacheDir.empty())
	{
		const uint64 hash = fnv1aHash64(source);
		const std::string filename = std::filesystem::path(glslPath).filename().string();
		std::ostringstream nameOss;
		nameOss << filename << "." << std::hex << hash << ".spv";
		cachePath = std::filesystem::path(cacheDir) / nameOss.str();

		if (std::filesystem::exists(cachePath))
		{
			std::ifstream spvIn(cachePath, std::ios::in | std::ios::binary | std::ios::ate);
			if (spvIn.is_open())
			{
				const std::streamsize size = spvIn.tellg();
				spvIn.seekg(0, std::ios::beg);
				if (size > 0 && (size % 4) == 0)
				{
					std::vector<uint32> spv(static_cast<size_t>(size / 4));
					spvIn.read(reinterpret_cast<char *>(spv.data()), size);
					nvrhi::ShaderDesc desc;
					desc.shaderType = toNvrhiShaderType(stage);
					desc.debugName = glslPath;
					desc.entryName = "main";
					return device->createShader(desc, spv.data(), spv.size() * sizeof(uint32));
				}
			}
		}
	}

	const ShaderCompileResult compiled = compileGLSL(stage, source, glslPath);
	if (!compiled.success)
		return nullptr;

	if (!cachePath.empty())
	{
		std::error_code ec;
		std::filesystem::create_directories(cachePath.parent_path(), ec);
		std::ofstream spvOut(cachePath, std::ios::out | std::ios::binary);
		if (spvOut.is_open())
			spvOut.write(reinterpret_cast<const char *>(compiled.spirv.data()), static_cast<std::streamsize>(compiled.spirv.size() * sizeof(uint32)));
	}

	nvrhi::ShaderDesc desc;
	desc.shaderType = toNvrhiShaderType(stage);
	desc.debugName = glslPath;
	desc.entryName = "main";
	return device->createShader(desc, compiled.spirv.data(), compiled.spirv.size() * sizeof(uint32));
}

nvrhi::ShaderHandle ShaderCompiler::createShaderFromSpirv(
    nvrhi::IDevice *device,
    ShaderStage stage,
    const uint32 *spirvWords,
    size_t wordCount,
    const std::string &debugName,
    const std::string &entryPoint)
{
	if (!device || !spirvWords || wordCount == 0)
		return nullptr;

	nvrhi::ShaderDesc desc;
	desc.shaderType = toNvrhiShaderType(stage);
	desc.debugName = debugName;
	desc.entryName = entryPoint;
	return device->createShader(desc, spirvWords, wordCount * sizeof(uint32));
}

nvrhi::ShaderHandle ShaderCompiler::loadEmbeddedShader(
    nvrhi::IDevice *device,
    ShaderStage stage,
    const std::string &shaderName,
    const std::string &entryPoint)
{
	if (!device || shaderName.empty())
		return nullptr;

	const EmbeddedShaderEntry *entry = findEmbeddedShader(shaderName.c_str());
	if (!entry)
	{
		VERYA_LOG_ERROR("Shader", "Embedded SPIR-V shader not found: ", shaderName);
		return nullptr;
	}
	return createShaderFromSpirv(device, stage, entry->words, entry->wordCount, shaderName, entryPoint);
}

nvrhi::ShaderHandle ShaderCompiler::loadShader(
    nvrhi::IDevice *device,
    ShaderStage stage,
    const std::string &shaderName,
    const std::string &optionalDiskDir,
    const std::string &entryPoint)
{
	if (!device || shaderName.empty())
		return nullptr;

	if (!optionalDiskDir.empty())
	{
		std::error_code ec;
		const std::filesystem::path diskPath = std::filesystem::path(optionalDiskDir) / shaderName;
		if (std::filesystem::exists(diskPath, ec))
			return loadShaderFromFile(device, stage, diskPath.string(), optionalDiskDir + "/.cache");
	}
	return loadEmbeddedShader(device, stage, shaderName, entryPoint);
}

}
