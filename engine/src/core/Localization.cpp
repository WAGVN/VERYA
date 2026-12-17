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
	add("action.save_scene_as", "Save Scene As...", "场景另存为...");
	add("action.rename_scene", "Rename Scene...", "重命名场景...");
	add("action.new_project", "New Project...", "新建项目...");
	add("action.open_project", "Open Project...", "打开项目...");
	add("action.return_launcher", "Return to Project Manager", "返回项目管理器");
	add("action.settings", "Settings...", "设置...");
	add("action.reset_layout", "Reset Layout", "重置布局");
	add("action.browse", "Browse...", "浏览...");
	add("action.cancel", "Cancel", "取消");
	add("action.confirm", "Confirm", "确认");
	add("action.create", "Create", "创建");
	add("action.open", "Open", "打开");
	add("action.remove", "Remove", "移除");
	add("action.delete", "Delete", "删除");
	add("action.rename", "Rename", "重命名");
	add("action.close", "Close", "关闭");
	add("action.exit", "Exit", "退出");
	add("action.reset", "Reset", "重置");
	add("action.undo", "Undo", "撤销");
	add("action.redo", "Redo", "重做");
	add("action.play", "Play", "运行");
	add("action.pause", "Pause", "暂停");
	add("action.stop", "Stop", "停止");
	add("action.step", "Step", "单步");
	add("action.fullscreen", "Fullscreen", "全屏");

	add("launcher.title", "Verya Project Manager", "Verya 项目管理器");
	add("launcher.subtitle", "Pure 2D Engine Workspace & Asset Launcher", "纯 2D 引擎工作区与项目启动器");
	add("launcher.quick_actions", "Start", "开始");
	add("launcher.new_project_desc", "Create a new pure-2D Verya project folder with default scene and assets layout.", "在指定目录创建包含默认场景与资源目录的新纯 2D 项目。");
	add("launcher.open_project_desc", "Open an existing Verya project directory containing project.vproj.", "打开包含 project.vproj 的已有 Verya 项目目录。");
	add("launcher.recent_projects", "Recent Projects", "最近项目");
	add("launcher.search_recent", "Search recent projects...", "搜索最近项目...");
	add("launcher.no_recent", "No recent projects yet. Create a new project or open an existing directory.", "暂无最近项目记录，请先新建或打开一个项目。");
	add("launcher.valid", "Valid", "可用");
	add("launcher.missing", "Missing", "路径失效");
	add("launcher.missing_notice", "This project directory or project.vproj no longer exists. Remove it from recent projects?", "该项目目录或 project.vproj 已不存在，是否从最近项目中移除？");
	add("launcher.clean_missing", "Clean Missing", "清理失效条目");
	add("launcher.clear_all", "Clear All", "清空记录");
	add("launcher.last_opened", "Last opened", "最近打开");
	add("launcher.project_name", "Project Name", "项目名称");
	add("launcher.project_location", "Location", "存放位置");
	add("launcher.full_path", "Full Project Path", "完整项目路径");
	add("launcher.err_empty_name", "Project name and location cannot be empty.", "项目名称和存放位置不能为空。");
	add("launcher.err_exists", "Target project.vproj already exists. Choose another name or folder.", "目标目录已存在 project.vproj，请更换名称或目录。");
	add("launcher.err_open_failed", "Failed to open selected project directory.", "无法打开所选项目目录。");
	add("launcher.err_create_failed", "Failed to create project at the specified location.", "无法在指定路径创建项目。");

	add("settings.title", "Settings", "设置中心");
	add("settings.tooltip", "Settings", "设置");
	add("settings.tab.general", "General", "通用");
	add("settings.tab.appearance", "Appearance", "外观");
	add("settings.tab.paths", "Paths", "路径");
	add("settings.tab.projects", "Projects", "项目");
	add("settings.language", "Interface Language", "界面语言");
	add("settings.ui_scale", "Manual UI Scale", "界面缩放比例");
	add("settings.follow_dpi", "Follow System DPI Scaling", "跟随系统 DPI 缩放");
	add("settings.effective_scale", "Effective Scale: %.0f%%", "实际生效缩放: %.0f%%");
	add("settings.theme", "Color Theme", "主题风格");
	add("settings.theme.dark_slate", "Dark Slate", "深空灰蓝（默认）");
	add("settings.theme.light_studio", "Light Studio", "浅色工作室");
	add("settings.theme.midnight_blue", "Midnight Blue", "午夜深蓝");
	add("settings.show_grid", "Show Viewport World Grid", "显示视窗世界网格");
	add("settings.default_project_dir", "Default New Project Location", "新建项目默认存放目录");
	add("settings.default_export_dir", "Default Game Export Directory", "默认游戏导出目录");
	add("settings.recent_section", "Recent Projects Management", "最近项目管理");
	add("settings.recent_count", "Recorded Projects: %zu", "已记录项目数: %zu");
	add("settings.confirm_clear_recent", "Confirm Clear?", "确认清空？");
	add("settings.reset_defaults", "Reset Settings to Defaults", "恢复默认设置");
	add("settings.saved_hint", "All changes take effect immediately and save automatically.", "所有设置修改后立即生效并自动保存。");

	add("unsaved.title", "Unsaved Changes", "未保存的更改");
	add("unsaved.message", "The current project/scene has unsaved changes. Save before continuing?", "当前项目或场景存在未保存的更改，是否在继续前保存？");
	add("unsaved.save", "Save", "保存");
	add("unsaved.dont_save", "Don't Save", "不保存");

	add("asset.import", "Import...", "导入...");
	add("asset.rescan", "Rescan", "重新扫描");
	add("asset.filter", "Filter assets...", "筛选资源...");
	add("asset.rename", "Rename...", "重命名...");
	add("asset.rename_title", "Rename Asset", "重命名文件");
	add("asset.new_name", "New Name", "新名称");
	add("asset.no_project", "Please create or open a project before importing or managing assets.", "请先新建或打开一个项目，再导入或管理素材。");
	add("asset.import_success", "Imported: ", "导入成功: ");
	add("asset.open_scene", "Open Scene", "打开场景");
	add("scene.new_title", "Create New Scene", "新建场景");
	add("scene.rename_title", "Rename Scene", "重命名场景");
	add("scene.name", "Scene Name", "场景名称");
	add("scene.file_path", "Scene File Path", "场景文件路径");
	add("scene.rename_file_opt", "Also rename scene file (.vscene)", "同时重命名场景文件 (.vscene)");
	add("hierarchy.rename_entity", "Rename Entity", "重命名实体");
	add("hierarchy.no_project", "Standalone Scratch Scene (Open a project to persist assets)", "临时草稿场景（打开项目以管理与持久化资产）");
	add("panel.viewport", "Viewport", "视窗");
	add("panel.hierarchy", "Scene Hierarchy", "场景层级");
	add("panel.inspector", "Inspector", "属性检查器");
	add("panel.assets", "Asset Browser", "资源浏览器");
	add("panel.console", "Console", "控制台");
	add("panel.debug", "Debug Draw", "调试绘制");
	add("entity.create", "Create Entity", "创建实体");
	add("entity.delete", "Delete", "删除");
	add("component.add", "Add Component", "添加组件");
	add("component.remove", "Remove Component", "移除组件");
	add("component.remove_type", "Remove {0}", "移除 {0}");
	add("status.scene", "Scene: %s | %.0f FPS", "场景: %s | %.0f FPS");

	add("viewport.grid", "Grid", "网格");
	add("viewport.snap", "Snap", "吸附");
	add("viewport.focus", "Focus", "聚焦");
	add("viewport.colliders", "Colliders", "碰撞体");
	add("viewport.lights", "Lights", "灯光");
	add("viewport.occluders", "Occluders", "遮挡体");
	add("viewport.reset_camera", "Reset Cam", "重置相机");
	add("viewport.stats", "| Zoom %.0f%% | DC: %u | Quads: %u (Culled: %u)", "| 缩放 %.0f%% | 绘制调用: %u | 四边形: %u (剔除: %u)");

	add("hierarchy.add_sprite", "+ Sprite", "+ 精灵");
	add("hierarchy.add_light", "+ Light", "+ 灯光");
	add("hierarchy.search", "Search entities...", "搜索实体...");
	add("hierarchy.entities", "Entities: %zu", "实体数: %zu");
	add("common.entity", "Entity", "实体");

	add("inspector.select_entity", "Select an entity in Hierarchy or Viewport", "请在层级或视窗中选择一个实体");
	add("prop.name", "Name", "名称");
	add("prop.position", "Position", "位置");
	add("prop.rotation", "Rotation", "旋转");
	add("prop.scale", "Scale", "缩放");
	add("prop.z_offset", "zOffset", "高度偏移");
	add("prop.tint", "Tint", "染色");
	add("prop.size", "Size", "尺寸");
	add("prop.layer", "Layer", "图层");
	add("prop.color", "Color", "颜色");
	add("prop.intensity", "Intensity", "强度");
	add("prop.radius", "Radius", "半径");
	add("prop.text", "Text", "文本");
	add("prop.font_size", "Font Size", "字号");
	add("prop.text_color", "Text Color", "文字颜色");
	add("prop.outline_width", "Outline Width", "描边宽度");
	add("prop.text_visible", "Text Visible", "文字可见");
	add("prop.clip", "Clip", "动画片段");
	add("prop.speed", "Speed", "速度");
	add("prop.playing", "Playing", "播放中");
	add("prop.loop", "Loop", "循环");
	add("prop.zoom", "Zoom", "缩放");
	add("prop.primary_camera", "Primary Camera", "主相机");
	add("prop.pixel_perfect", "Pixel Perfect", "像素完美");
	add("prop.body_type", "Body Type", "刚体类型");
	add("body_type.static", "Static", "静态");
	add("body_type.kinematic", "Kinematic", "运动学");
	add("body_type.dynamic", "Dynamic", "动态");
	add("prop.fixed_rotation", "Fixed Rotation", "固定旋转");
	add("prop.linear_damping", "Linear Damping", "线性阻尼");
	add("prop.shape", "Shape", "形状");
	add("shape.box", "Box", "矩形");
	add("shape.circle", "Circle", "圆形");
	add("shape.polygon", "Polygon", "多边形");
	add("prop.half_extents", "Half Extents", "半尺寸");
	add("prop.is_sensor", "Is Sensor", "传感器");
	add("prop.emission_rate", "Emission Rate", "发射速率");
	add("prop.emitter_playing", "Emitter Playing", "发射器播放");
	add("prop.audio_path", "Audio Path", "音频路径");
	add("prop.volume", "Volume", "音量");
	add("prop.play_on_start", "Play On Start", "开始时播放");
	add("prop.spatial_2d", "Spatial 2D", "2D 空间音频");
	add("prop.script_path", "Script Path", "脚本路径");
	add("prop.script_enabled", "Script Enabled", "启用脚本");
	add("prop.ui_text", "UI Text", "UI 文本");
	add("prop.progress", "Progress", "进度");
	add("prop.ui_visible", "UI Visible", "UI 可见");

	add("comp.transform2d", "Transform 2D", "2D 变换");
	add("comp.pseudo_height", "Pseudo Height", "伪高度");
	add("comp.sprite", "Sprite", "精灵");
	add("comp.light2d", "Light 2D", "2D 灯光");
	add("comp.text2d", "Text 2D", "2D 文本");
	add("comp.animator", "Animator", "动画器");
	add("comp.camera2d", "Camera 2D", "2D 相机");
	add("comp.rigidbody2d", "Rigid Body 2D", "2D 刚体");
	add("comp.collider2d", "Collider 2D", "2D 碰撞体");
	add("comp.particle_emitter", "Particle Emitter", "粒子发射器");
	add("comp.audio_source2d", "Audio Source 2D", "2D 音频源");
	add("comp.audio_listener2d", "Audio Listener 2D", "2D 音频监听器");
	add("comp.script", "Script", "脚本");
	add("comp.ui_element", "UI Element", "UI 元素");
	add("comp.ui_canvas", "UI Canvas", "UI 画布");
	add("comp.shadow_caster2d", "Shadow Caster 2D", "2D 投影源");
	add("comp.shadow_occluder2d", "Shadow Occluder 2D", "2D 阴影遮挡体");
	add("comp.tilemap", "Tilemap", "瓦片地图");
	add("comp.parallax", "Parallax", "视差层");

	add("asset.rescan", "Rescan", "重新扫描");
	add("asset.filter", "Filter assets...", "筛选资源...");
	add("asset.type.texture", "texture", "纹理");
	add("asset.type.audio", "audio", "音频");
	add("asset.type.script", "script", "脚本");
	add("asset.type.scene", "scene", "场景");
	add("asset.type.prefab", "prefab", "预制体");
	add("asset.type.tilemap", "tilemap", "瓦片地图");
	add("asset.type.font", "font", "字体");
	add("asset.type.atlas", "atlas", "图集");
	add("asset.type.video", "video", "视频");
	add("asset.type.folder", "folder", "文件夹");
	add("asset.type.unknown", "unknown", "未知");

	add("console.level", "Level", "级别");
	add("console.module", "Module", "模块");
	add("console.auto_scroll", "Auto-scroll", "自动滚动");
	add("console.lua_repl", "Lua", "Lua 命令行");
	add("loglevel.trace", "TRACE", "跟踪");
	add("loglevel.debug", "DEBUG", "调试");
	add("loglevel.info", "INFO", "信息");
	add("loglevel.warn", "WARN", "警告");
	add("loglevel.error", "ERROR", "错误");

	add("panel.profiler", "Profiler", "性能分析");
	add("profiler.fps", "FPS: %.1f (%.2f ms/frame)", "帧率: %.1f (%.2f 毫秒/帧)");
	add("profiler.gpu", "GPU: %s", "显卡: %s");
	add("profiler.submitted", "Submitted Sprites : %u", "提交精灵数量: %u");
	add("profiler.culled", "Frustum Culled    : %u", "视锥剔除数量: %u");
	add("profiler.quads", "Emitted Quads     : %u", "生成四边形数: %u");
	add("profiler.draw_calls", "Batched Draw Calls: %u", "合批绘制调用: %u");
	add("profiler.entities", "Alive ECS Entities: %zu", "存活 ECS 实体: %zu");
	add("profiler.frame_ms", "Frame ms (0-33ms)", "帧耗时 (0-33 毫秒)");

	add("export.output_dir", "Output Dir", "输出目录");
	add("export.exe_name", "Exe Name", "可执行文件名");
	add("export.action", "Export", "导出");
	add("export.close", "Close", "关闭");
	add("export.status_success", "Exported: ", "导出成功: ");
	add("export.status_failed", "Failed: ", "导出失败: ");

	// Milestone 10: UX optimization, module toggles, shortcuts, context menus, Audio & Render Debug
	add("menu.settings", "Settings", "设置");

	add("project.delete", "Delete Project...", "删除项目...");
	add("project.delete_current", "Delete Current Project...", "删除当前项目...");
	add("project.delete_title", "Confirm Delete Project", "确认删除项目");
	add("project.delete_confirm", "Delete project '%s' and all its files from disk?\nPath: %s\nThis action cannot be undone!", "确定从磁盘删除项目“%s”及其全部文件吗？\n路径: %s\n此操作不可恢复！");
	add("project.delete_failed", "Failed to delete project directory: ", "删除项目目录失败: ");

	add("settings.reset_settings", "Reset Default Settings", "恢复默认设置");
	add("settings.reset_layout", "Reset Default Layout", "恢复默认布局");
	add("settings.reset_layout_hint", "Rebuilds factory dock layout and restores all default panels.", "重新构建出厂停靠布局并恢复全部默认模块窗口。");
	add("settings.tab.modules", "Modules", "全局模块");
	add("settings.tab.shortcuts", "Shortcuts", "快捷键");
	add("settings.modules.desc", "Show or hide individual editor modules (persisted across sessions).", "全局显示或隐藏编辑器功能模块（状态自动持久化保存）：");
	add("settings.modules.restore_all", "Restore Default Modules", "恢复默认模块显示");
	add("settings.shortcuts.desc", "Click Rebind then press 1-3 keys (e.g. W, Shift+W, Ctrl+Shift+S). Conflicts block saving.", "点击“修改”后按下 1~3 个按键组合（如 W、Shift+W、Ctrl+Shift+S），存在冲突时禁止保存。");
	add("settings.shortcuts.rebind", "Rebind", "修改");
	add("settings.shortcuts.listening", "Press keys (Esc cancel)...", "请按键 (Esc 取消)...");
	add("settings.shortcuts.reset_all", "Reset Default Shortcuts", "恢复默认快捷键");
	add("settings.shortcuts.conflict", "Shortcut conflict with: %s (not saved)", "快捷键与“%s”冲突，无法保存！");

	add("shortcut.play_toggle", "Play / Pause Simulation", "运行 / 暂停模拟");
	add("shortcut.stop", "Stop Simulation", "停止模拟");
	add("shortcut.step", "Step Single Frame", "单步步进一帧");
	add("shortcut.save_scene", "Save Scene", "保存场景");
	add("shortcut.undo", "Undo", "撤销");
	add("shortcut.redo", "Redo", "重做");
	add("shortcut.open_settings", "Open Settings", "打开设置中心");
	add("shortcut.tool_move", "Viewport Tool: Move", "视窗工具：移动");
	add("shortcut.tool_rotate", "Viewport Tool: Rotate", "视窗工具：旋转");
	add("shortcut.tool_scale", "Viewport Tool: Scale", "视窗工具：缩放");
	add("shortcut.tool_shear", "Viewport Tool: Shear", "视窗工具：剪切");
	add("shortcut.reset_camera", "Viewport: Reset Camera", "视窗：重置相机");
	add("shortcut.duplicate_entity", "Copy Selected Entity", "复制选中实体");
	add("shortcut.paste_entity", "Paste Entity", "粘贴实体");

	add("hierarchy.eye_toggle", "Toggle Visibility (Active in Scene)", "切换实体可见性（睁眼可见 / 闭眼隐藏）");
	add("hierarchy.delete_title", "Delete", "删除");
	add("hierarchy.delete_confirm", "Delete entity '%s' from the scene?", "确定从场景中删除实体“%s”吗？");
	add("ctx.rename", "Rename", "重命名");
	add("ctx.change_type", "Change Type", "更改类型");
	add("ctx.add_script", "Add Script...", "添加脚本...");
	add("ctx.cut", "Cut", "剪切");
	add("ctx.copy", "Copy", "复制");
	add("ctx.paste", "Paste", "粘贴");
	add("ctx.delete", "Delete...", "删除...");
	add("ctx.close_panel", "Close / Hide Module", "关闭/隐藏此模块");
	add("ctx.cycle_overlapping", "Overlapping Entities (%zu)", "重叠物体切换 (%zu)");
	add("entity.add_script_title", "Attach / Create Script", "附加/新建实体脚本");
	add("entity.script_path", "Script VFS Path", "脚本虚拟路径");

	add("type.empty", "Empty Entity", "空实体");
	add("type.sprite", "Sprite", "2D 精灵");
	add("type.light2d", "Light 2D", "2D 光源");
	add("type.camera2d", "Camera 2D", "2D 相机");
	add("type.text2d", "Text 2D", "2D 文本");
	add("type.audio_source2d", "Audio Source 2D", "2D 音源");
	add("type.particle_emitter", "Particle Emitter", "粒子发射器");
	add("type.tilemap", "Tilemap", "瓦片地图");
	add("type.ui_element", "UI Element", "UI 元素");

	add("tool.move", "Move", "移动");
	add("tool.rotate", "Rotate", "旋转");
	add("tool.scale", "Scale", "缩放");
	add("tool.shear", "Shear", "剪切");
	add("viewport.zoom_100", "Zoom: %.0f%%", "缩放: %.0f%%");
	add("viewport.stats_short", "DC: %u | Quads: %u | Culled: %u", "绘制调用: %u | 四边形: %u | 剔除: %u");

	add("panel.audio_debug", "Audio Debug", "音频调试");
	add("audio.device", "Device: %s (%u Hz, %u ch)", "设备: %s (%u Hz, %u 声道)");
	add("audio.null_warning", "Running on Null/Silent fallback device (no hardware playback).", "当前处于虚拟/静音回退设备模式（无硬件音频输出）。");
	add("audio.stop_all", "Stop All Audio", "停止全部音频");
	add("audio.buses", "Audio Buses & Meters", "音频总线与实时电平");
	add("audio.mute", "Mute", "静音");
	add("audio.music", "Music Stream", "背景音乐流");
	add("audio.music_idle", "No background music playing", "当前无背景音乐播放");
	add("audio.stop_music", "Stop Music", "停止音乐");
	add("audio.voices", "Active SFX Voices (%zu)", "活跃音效实例 (%zu)");
	add("audio.audition_entity", "Selected Entity AudioSource2D", "当前选中实体音源调试");
	add("audio.play_preview", "Play Preview", "试听");
	add("audio.stop", "Stop", "停止");
	add("audio.spatial_info", "2D Spatial Pan: %.2f | Attenuation: %.0f%% | Min: %.0f Max: %.0f", "2D 声像: %.2f | 衰减系数: %.0f%% | 最小距离: %.0f 最大距离: %.0f");
	add("audio.preview_missing", "Audio preview failed: missing or corrupt asset -> ", "音频试听失败（资源缺失或损坏）：");

	add("panel.render_debug", "Render Debug", "渲染调试");
	add("render.target_view", "Inspect Target", "查看渲染目标");
	add("render.apply_to_viewport", "Show Target in Viewport", "在主视窗显示该目标");
	add("render.target.final", "Final Output", "最终输出 (Final)");
	add("render.target.albedo", "G-Buffer Albedo", "G-Buffer 颜色 (Albedo)");
	add("render.target.normal", "G-Buffer Normal", "G-Buffer 法线 (Normal)");
	add("render.target.shadow", "Shadow Mask (R8)", "阴影遮罩 (ShadowMask)");
	add("render.target.lit", "Lit Scene (HDR)", "光照合成 (Lit)");
	add("render.bypass_lighting", "Bypass 2D Lighting", "旁路 2D 光照");
	add("render.bypass_postprocess", "Bypass Post-Process", "旁路后处理");
	add("render.capture_png", "Capture PNG...", "单帧截图 (PNG)...");
	add("render.rec_start_avi", "Record Video (AVI)...", "录制视频 (AVI)...");
	add("render.rec_start_png", "Record PNG Sequence...", "录制 PNG 序列...");
	add("render.rec_stop", "Stop Recording (%u frames)", "停止录制 (%u 帧)");
	add("render.rec_status", "Saved capture: ", "已保存采集文件: ");

	// Milestone 11: File System Panel, Timeline Animation, Video Playback
	add("panel.filesystem", "File System", "文件系统");
	add("panel.timeline", "Animation Timeline", "动画时间轴");
	add("fs.tab.folder", "Folder View", "文件夹视图");
	add("fs.tab.assets", "Asset View", "资产视图");
	add("fs.back", "Back", "后退");
	add("fs.forward", "Forward", "前进");
	add("fs.up", "Up", "上一级");
	add("fs.refresh", "Refresh", "刷新");
	add("fs.new_folder", "New Folder...", "新建文件夹...");
	add("fs.new_file", "New File...", "新建文件...");
	add("fs.view_list", "List", "列表");
	add("fs.view_grid", "Grid", "网格");
	add("fs.search", "Search files...", "搜索文件...");
	add("fs.root_name", "Project Root", "项目根目录");
	add("fs.open", "Open", "打开");
	add("fs.cut", "Cut", "剪切");
	add("fs.copy", "Copy", "复制");
	add("fs.paste", "Paste", "粘贴");
	add("fs.rename", "Rename", "重命名");
	add("fs.reveal_explorer", "Reveal in Explorer", "在资源管理器中打开");
	add("fs.delete_title", "Delete", "删除");
	add("fs.delete_confirm", "Delete '%s'?", "确定删除“%s”吗？");
	add("fs.delete_multi_confirm", "Delete %zu selected item(s)?", "确定删除选中的 %zu 个项目吗？");
	add("fs.collapse_all", "Collapse All", "全部折叠");
	add("fs.create_folder_title", "Create New Folder", "新建文件夹");
	add("fs.create_file_title", "Create New File", "新建文件");
	add("fs.item_name", "Name", "名称");
	add("fs.empty_dir", "Folder is empty", "当前文件夹为空");
	add("fs.preview_texture", "Texture Preview", "纹理预览");
	add("fs.preview_video", "Video Preview", "视频预览");
	add("fs.preview_missing", "Preview failed: missing or unsupported file -> ", "预览失败（文件缺失或格式不支持）：");

	add("comp.timeline_player", "Timeline Player", "时间轴动画播放器");
	add("comp.video_player", "Video Player", "视频播放器");
	add("timeline.attach_prompt", "Attach a Timeline Player component to edit keyframe animations for the selected entity.", "请为当前实体添加“时间轴动画播放器”组件以编辑关键帧动画。");
	add("timeline.attach_btn", "Add Timeline Player", "添加时间轴动画组件");
	add("timeline.add_key", "+ Keyframe", "+ 添加关键帧");
	add("timeline.del_key", "Delete Keyframe", "删除关键帧");
	add("timeline.duration", "Duration (s)", "时长 (秒)");
	add("timeline.time", "Time", "当前时间");
	add("timeline.track", "Track", "属性轨道");
	add("timeline.interp", "Interpolation", "插值方式");
	add("timeline.value", "Value", "关键帧数值");
	add("timeline.curves", "Curve Preview", "曲线预览");

	add("prop.video_path", "Video Path", "视频路径");
	add("prop.muted", "Muted", "静音");
	add("prop.playback_rate", "Playback Rate", "播放倍速");
	add("prop.fullscreen_video", "Fullscreen Display", "全屏铺满显示");
	add("video.play", "Play", "播放");
	add("video.pause", "Pause", "暂停");
	add("video.stop", "Stop", "停止");
	add("video.seek", "Seek (s)", "跳转 (秒)");
	add("video.status_fmt", "%dx%d | %.2f / %.2f s", "%dx%d | %.2f / %.2f 秒");

	// Window Display Modes
	add("window.mode", "Window Mode", "窗口模式");
	add("window.mode.windowed", "Windowed", "窗口");
	add("window.mode.borderless", "Borderless Window", "无边框窗口");
	add("window.mode.fullscreen", "Fullscreen", "全屏");
}

}
