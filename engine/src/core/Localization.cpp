#include <verya/core/Localization.h>
#include <verya/assets/VFS.h>
#include <verya/core/Log.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Localization::Localization()
{
	loadBuiltinStrings();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

Localization &Localization::instance()
{
	static Localization sInstance;
	return sInstance;
}

void Localization::setLanguage(Language lang)
{
	std::lock_guard<std::mutex> lock(mutex_);
	language_ = lang;
}

Language Localization::language() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return language_;
}

std::string Localization::languageCode() const
{
	return language() == Language::ZH_CN ? "zh-CN" : "en";
}

bool Localization::setLanguageByCode(const std::string &code)
{
	if (code == "en" || code == "EN" || code == "en-US")
	{
		setLanguage(Language::EN);
		return true;
	}
	if (code == "zh" || code == "zh-CN" || code == "zh_CN" || code == "ZH")
	{
		setLanguage(Language::ZH_CN);
		return true;
	}
	return false;
}

void Localization::setEntry(Language lang, const std::string &key, const std::string &value)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (lang == Language::ZH_CN)
		zhTable_[key] = value;
	else
		enTable_[key] = value;
}

void Localization::setBilingual(const std::string &key, const std::string &enValue, const std::string &zhValue)
{
	std::lock_guard<std::mutex> lock(mutex_);
	enTable_[key] = enValue;
	zhTable_[key] = zhValue;
}

bool Localization::loadFromJsonString(const std::string &jsonText)
{
	try
	{
		const nlohmann::json doc = nlohmann::json::parse(jsonText);
		std::lock_guard<std::mutex> lock(mutex_);
		if (doc.contains("en") && doc["en"].is_object())
		{
			for (auto it = doc["en"].begin(); it != doc["en"].end(); ++it)
			{
				if (it.value().is_string())
					enTable_[it.key()] = it.value().get<std::string>();
			}
		}
		if (doc.contains("zh-CN") && doc["zh-CN"].is_object())
		{
			for (auto it = doc["zh-CN"].begin(); it != doc["zh-CN"].end(); ++it)
			{
				if (it.value().is_string())
					zhTable_[it.key()] = it.value().get<std::string>();
			}
		}
		return true;
	}
	catch (...)
	{
		return false;
	}
}

bool Localization::loadFromVFS(const VFS &vfs, const std::string &baseDir)
{
	std::vector<std::string> candidates;
	std::unordered_set<std::string> seen;
	auto addCandidate = [&](const std::string &path) {
		const std::string norm = VFS::normalizePath(path);
		if (norm.empty() || !seen.insert(norm).second)
			return;
		candidates.push_back(norm);
	};

	const std::string normBase = VFS::normalizePath(baseDir);
	if (!normBase.empty())
	{
		for (const std::string &f : vfs.listFiles(normBase))
			addCandidate(f);
		addCandidate(normBase + "/strings.json");
		addCandidate(normBase + "/localization.json");
		addCandidate(normBase + "/en.json");
		addCandidate(normBase + "/zh-CN.json");
		addCandidate(normBase + "/zh.json");
	}
	for (const std::string &f : vfs.listFiles("localization"))
		addCandidate(f);
	addCandidate("localization/strings.json");
	addCandidate("localization/localization.json");

	bool anyLoaded = false;
	for (const std::string &path : candidates)
	{
		if (path.size() < 5 || path.compare(path.size() - 5, 5, ".json") != 0)
			continue;
		std::string jsonText;
		if (!vfs.readString(path, jsonText))
			continue;

		try
		{
			const nlohmann::json doc = nlohmann::json::parse(jsonText);
			if (!doc.is_object())
				continue;

			const bool hasBilingualRoots = (doc.contains("en") && doc["en"].is_object()) || (doc.contains("zh-CN") && doc["zh-CN"].is_object());
			if (hasBilingualRoots)
			{
				if (loadFromJsonString(jsonText))
					anyLoaded = true;
			}
			else
			{
				std::string lowerPath = path;
				std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), [](unsigned char c) {
					return static_cast<char>(std::tolower(c));
				});
				const size_t slash = lowerPath.find_last_of('/');
				const std::string fileName = (slash == std::string::npos) ? lowerPath : lowerPath.substr(slash + 1);
				const bool isZhFile = (fileName == "zh.json" || fileName == "zh-cn.json" || fileName == "zh_cn.json");
				const bool isEnFile = (fileName == "en.json" || fileName == "en-us.json" || fileName == "en_us.json");
				if (!isZhFile && !isEnFile)
					continue;
				const Language targetLang = isZhFile ? Language::ZH_CN : Language::EN;

				bool inserted = false;
				for (auto it = doc.begin(); it != doc.end(); ++it)
				{
					if (it.value().is_string())
					{
						setEntry(targetLang, it.key(), it.value().get<std::string>());
						inserted = true;
					}
				}
				if (inserted)
					anyLoaded = true;
			}
		}
		catch (const std::exception &e)
		{
			VERYA_LOG_WARN("Localization", "Failed to parse ", path, ": ", e.what());
		}
	}

	if (anyLoaded)
		VERYA_LOG_INFO("Localization", "Loaded project localization strings from VFS");
	return anyLoaded;
}

std::string Localization::get(const std::string &key) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto &table = (language_ == Language::ZH_CN) ? zhTable_ : enTable_;
	auto it = table.find(key);
	if (it != table.end())
		return it->second;

	auto fallback = enTable_.find(key);
	if (fallback != enTable_.end())
		return fallback->second;

	return key;
}

std::string Localization::format(const std::string &key, const std::string &arg0) const
{
	std::string text = get(key);
	const size_t pos = text.find("{0}");
	if (pos != std::string::npos)
		text.replace(pos, 3, arg0);
	return text;
}

std::string Localization::format(const std::string &key, const std::string &arg0, const std::string &arg1) const
{
	std::string text = format(key, arg0);
	const size_t pos = text.find("{1}");
	if (pos != std::string::npos)
		text.replace(pos, 3, arg1);
	return text;
}

void Localization::loadBuiltinStrings()
{
	std::lock_guard<std::mutex> lock(mutex_);
	auto add = [&](const char *k, const char *en, const char *zh) {
		enTable_[k] = en;
		zhTable_[k] = zh;
	};

	add("editor.title", "Verya 2D Engine Editor", "Verya 2D 游戏引擎编辑器");
	add("menu.file", "File", "文件");
	add("menu.edit", "Edit", "编辑");
	add("menu.view", "View", "视图");
	add("menu.scene", "Scene", "场景");
	add("menu.language", "Language", "语言");
	add("menu.export", "Export Game", "导出游戏");
	add("action.new_scene", "New Scene", "新建场景");
	add("action.open_scene", "Open Scene", "打开场景");
	add("action.save_scene", "Save Scene", "保存场景");
	add("action.undo", "Undo", "撤销");
	add("action.redo", "Redo", "重做");
	add("action.play", "Play", "运行");
	add("action.pause", "Pause", "暂停");
	add("action.stop", "Stop", "停止");
	add("action.step", "Step", "单步");
	add("panel.viewport", "Viewport", "视口");
	add("panel.hierarchy", "Scene Hierarchy", "场景层级");
	add("panel.inspector", "Inspector", "属性检查器");
	add("panel.assets", "Asset Browser", "资源浏览器");
	add("panel.console", "Console", "控制台");
	add("panel.debug", "Debug Draw", "调试绘制");
	add("entity.create", "Create Entity", "创建实体");
	add("entity.delete", "Delete Entity", "删除实体");
	add("component.add", "Add Component", "添加组件");
	add("component.remove", "Remove Component", "移除组件");
}

}
