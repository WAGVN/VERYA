#include <doctest/doctest.h>
#include <verya/core/ActionHistory.h>
#include <verya/core/CrashHandler.h>
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/core/UUID.h>
#include <filesystem>
#include <fstream>
#include <sstream>

TEST_CASE("Log module filtering and sinks")
{
	auto &log = verya::Log::instance();
	log.reset();
	log.setConsoleOutput(false);
	log.setGlobalLevel(verya::LogLevel::INFO);
	log.setModuleLevel("Graphics", verya::LogLevel::DEBUG);
	log.setModuleLevel("Audio", verya::LogLevel::ERR);

	std::vector<verya::LogEntry> captured;
	const verya::uint32 sinkId = log.addSink([&](const verya::LogEntry &entry) {
		captured.push_back(entry);
	});

	VERYA_LOG_DEBUG("Core", "filtered out");
	VERYA_LOG_INFO("Core", "core info ", 42);
	VERYA_LOG_DEBUG("Graphics", "graphics debug");
	VERYA_LOG_WARN("Audio", "audio warn filtered out");
	VERYA_LOG_ERROR("Audio", "audio err");

	CHECK(captured.size() == 3);
	CHECK(captured[0].module == "Core");
	CHECK(captured[0].message == "core info 42");
	CHECK(captured[1].module == "Graphics");
	CHECK(captured[2].module == "Audio");
	CHECK(captured[2].level == verya::LogLevel::ERR);

	log.removeSink(sinkId);
	log.reset();
	log.setConsoleOutput(true);
}

TEST_CASE("ActionHistory ring buffer and CrashHandler report")
{
	auto &history = verya::ActionHistory::instance();
	history.clear();
	for (int i = 0; i < 70; ++i)
		history.record("Editor", "Op_" + std::to_string(i));

	const auto snap = history.snapshot();
	CHECK(snap.size() == verya::ActionHistory::DEFAULT_CAPACITY);
	CHECK(snap.front().description == "Op_6");
	CHECK(snap.back().description == "Op_69");

	const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "verya_crash_test";
	std::error_code ec;
	std::filesystem::remove_all(tempDir, ec);

	verya::CrashHandler::install(tempDir.string());
	CHECK(verya::CrashHandler::isInstalled());

	const std::string reportPath = verya::CrashHandler::writeCrashReportToFile("Unit test simulated crash");
	CHECK(std::filesystem::exists(reportPath));

	{
		std::ifstream in(reportPath);
		std::ostringstream oss;
		oss << in.rdbuf();
		const std::string content = oss.str();
		CHECK(content.find("Unit test simulated crash") != std::string::npos);
		CHECK(content.find("Call Stack:") != std::string::npos);
		CHECK(content.find("Op_69") != std::string::npos);
	}

	verya::CrashHandler::uninstall();
	CHECK_FALSE(verya::CrashHandler::isInstalled());
	std::filesystem::remove_all(tempDir, ec);
}

TEST_CASE("UUID generation and deterministic parsing")
{
	const verya::UUID a = verya::UUID::generate();
	const verya::UUID b = verya::UUID::generate();
	CHECK(a.isValid());
	CHECK(b.isValid());
	CHECK(a != b);

	const verya::UUID parsed = verya::UUID::fromString(a.toString());
	CHECK(parsed == a);

	const verya::UUID det1 = verya::UUID::fromSeed("assets/player.png");
	const verya::UUID det2 = verya::UUID::fromSeed("assets/player.png");
	CHECK(det1 == det2);
	CHECK_FALSE(verya::UUID::fromString("invalid-uuid").isValid());
}

TEST_CASE("Localization EN and ZH_CN live switch")
{
	auto &loc = verya::Localization::instance();
	loc.setLanguage(verya::Language::EN);
	CHECK(loc.get("menu.file") == "File");
	loc.setLanguage(verya::Language::ZH_CN);
	CHECK(loc.get("menu.file") == "文件");
	loc.setBilingual("custom.hp", "Health: {0}/{1}", "生命: {0}/{1}");
	CHECK(loc.format("custom.hp", "80", "100") == "生命: 80/100");
	loc.setLanguage(verya::Language::EN);
	CHECK(loc.format("custom.hp", "80", "100") == "Health: 80/100");
}
