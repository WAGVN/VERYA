#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool inferStage(const std::filesystem::path &p, EShLanguage &outStage)
{
	const std::string ext = p.extension().string();
	if (ext == ".vert")
	{
		outStage = EShLangVertex;
		return true;
	}
	if (ext == ".frag")
	{
		outStage = EShLangFragment;
		return true;
	}
	if (ext == ".comp")
	{
		outStage = EShLangCompute;
		return true;
	}
	return false;
}

std::string sanitizeIdent(const std::string &name)
{
	std::string out = "kSpv_";
	for (char c : name)
	{
		if (std::isalnum(static_cast<unsigned char>(c)))
			out.push_back(c);
		else
			out.push_back('_');
	}
	return out;
}

bool compileFileToSpirv(const std::filesystem::path &path, std::vector<uint32_t> &outSpv, std::string &outErr)
{
	EShLanguage stage = EShLangVertex;
	if (!inferStage(path, stage))
	{
		outErr = "Unsupported shader extension: " + path.string();
		return false;
	}

	std::ifstream in(path, std::ios::in | std::ios::binary);
	if (!in.is_open())
	{
		outErr = "Failed to open shader file: " + path.string();
		return false;
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	const std::string src = ss.str();
	const std::string name = path.filename().string();

	glslang::TShader shader(stage);
	const char *sources[1] = { src.c_str() };
	const int lengths[1] = { static_cast<int>(src.size()) };
	const char *names[1] = { name.c_str() };
	shader.setStringsWithLengthsAndNames(sources, lengths, names, 1);
	shader.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
	shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_2);
	shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_5);

	const EShMessages messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
	if (!shader.parse(GetDefaultResources(), 450, false, messages))
	{
		outErr = name + " parse error:\n" + shader.getInfoLog() + "\n" + shader.getInfoDebugLog();
		return false;
	}

	glslang::TProgram program;
	program.addShader(&shader);
	if (!program.link(messages))
	{
		outErr = name + " link error:\n" + program.getInfoLog() + "\n" + program.getInfoDebugLog();
		return false;
	}

	glslang::SpvOptions spvOptions;
	spvOptions.validate = true;
	outSpv.clear();
	glslang::GlslangToSpv(*program.getIntermediate(stage), outSpv, &spvOptions);
	if (outSpv.empty())
	{
		outErr = name + " produced empty SPIR-V output";
		return false;
	}
	return true;
}

} // namespace

int main(int argc, char **argv)
{
	if (argc < 3)
	{
		std::cerr << "Usage: verya_shader_baker <shadersDir> <outputHeaderPath>\n";
		return 1;
	}

	const std::filesystem::path shadersDir(argv[1]);
	const std::filesystem::path outHeader(argv[2]);

	std::error_code ec;
	if (!std::filesystem::exists(shadersDir, ec))
	{
		std::cerr << "Shader directory not found: " << shadersDir << "\n";
		return 1;
	}

	std::vector<std::filesystem::path> shaderFiles;
	for (const auto &entry : std::filesystem::directory_iterator(shadersDir, ec))
	{
		if (!entry.is_regular_file(ec))
			continue;
		EShLanguage unusedStage = EShLangVertex;
		if (inferStage(entry.path(), unusedStage))
			shaderFiles.push_back(entry.path());
	}
	std::sort(shaderFiles.begin(), shaderFiles.end(), [](const auto &a, const auto &b) {
		return a.filename().generic_string() < b.filename().generic_string();
	});

	if (shaderFiles.empty())
	{
		std::cerr << "No shaders found in " << shadersDir << "\n";
		return 1;
	}

	glslang::InitializeProcess();

	std::ostringstream hdr;
	hdr << "#ifndef VERYA_GENERATED_EMBEDDED_SHADERS\n";
	hdr << "#define VERYA_GENERATED_EMBEDDED_SHADERS\n\n";
	hdr << "#include <cstddef>\n";
	hdr << "#include <cstdint>\n";
	hdr << "#include <cstring>\n\n";
	hdr << "namespace verya {\n\n";
	hdr << "struct EmbeddedShaderEntry\n{\n\tconst char *name;\n\tconst uint32_t *words;\n\tsize_t wordCount;\n};\n\n";

	struct BakedInfo
	{
		std::string name;
		std::string ident;
		size_t count;
	};
	std::vector<BakedInfo> entries;

	for (const auto &sp : shaderFiles)
	{
		std::vector<uint32_t> spv;
		std::string err;
		if (!compileFileToSpirv(sp, spv, err))
		{
			std::cerr << "[verya_shader_baker] " << err << "\n";
			glslang::FinalizeProcess();
			return 1;
		}

		const std::string fname = sp.filename().generic_string();
		const std::string ident = sanitizeIdent(fname);
		entries.push_back({ fname, ident, spv.size() });

		hdr << "inline constexpr uint32_t " << ident << "[] = {\n";
		for (size_t i = 0; i < spv.size(); ++i)
		{
			if ((i % 8) == 0)
				hdr << "\t";
			hdr << "0x" << std::hex << spv[i] << "u" << std::dec;
			if (i + 1 < spv.size())
				hdr << ", ";
			if ((i % 8) == 7 || i + 1 == spv.size())
				hdr << "\n";
		}
		hdr << "};\n\n";
	}

	hdr << "inline const EmbeddedShaderEntry *findEmbeddedShader(const char *name)\n{\n";
	hdr << "\tif (!name)\n\t\treturn nullptr;\n";
	hdr << "\tstatic const EmbeddedShaderEntry kTable[] = {\n";
	for (size_t i = 0; i < entries.size(); ++i)
	{
		hdr << "\t\t{ \"" << entries[i].name << "\", " << entries[i].ident << ", " << entries[i].count << " }";
		if (i + 1 < entries.size())
			hdr << ",";
		hdr << "\n";
	}
	hdr << "\t};\n";
	hdr << "\tfor (const auto &entry : kTable)\n\t{\n\t\tif (std::strcmp(entry.name, name) == 0)\n\t\t\treturn &entry;\n\t}\n";
	hdr << "\treturn nullptr;\n}\n\n";
	hdr << "} // namespace verya\n\n";
	hdr << "#endif\n";

	glslang::FinalizeProcess();

	const std::string newText = hdr.str();
	if (std::filesystem::exists(outHeader, ec))
	{
		std::ifstream prev(outHeader, std::ios::in | std::ios::binary);
		std::ostringstream prevSs;
		prevSs << prev.rdbuf();
		if (prevSs.str() == newText)
			return 0;
	}

	if (!outHeader.parent_path().empty())
		std::filesystem::create_directories(outHeader.parent_path(), ec);

	std::ofstream out(outHeader, std::ios::out | std::ios::binary);
	if (!out.is_open())
	{
		std::cerr << "Failed to write embedded shaders header: " << outHeader << "\n";
		return 1;
	}
	out.write(newText.data(), static_cast<std::streamsize>(newText.size()));
	return out.good() ? 0 : 1;
}
