#include "EditorApp.h"
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/editor/FileDialog.h>
#include <verya/platform/Paths.h>
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>

namespace verya {

namespace {

std::string toLowerCopy(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	return s;
}

std::string formatFileSize(uint64 bytes)
{
	char buf[32] = {};
	if (bytes < 1024ULL)
		std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
	else if (bytes < 1024ULL * 1024ULL)
		std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
	else
		std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
	return std::string(buf);
}

std::string parentVirtualDir(const std::string &vpath)
{
	const std::string norm = VFS::normalizePath(vpath);
	const size_t slash = norm.find_last_of('/');
	return (slash == std::string::npos) ? std::string() : norm.substr(0, slash);
}

void copyStrToBuf(char *dst, size_t dstSize, const std::string &src)
{
	if (dst && dstSize > 0)
		std::snprintf(dst, dstSize, "%s", src.c_str());
}

bool containsCaseInsensitive(const std::string &haystack, const char *needle)
{
	if (!needle || needle[0] == '\0')
		return true;
	return toLowerCopy(haystack).find(toLowerCopy(needle)) != std::string::npos;
}

} // namespace

///////////////////////////////////////////////////////////
// PUBLIC / MEMBER FUNCTIONS
///////////////////////////////////////////////////////////

void EditorApp::navigateFsTo(const std::string &dirVirtualPath, bool recordHistory)
{
	const std::string norm = VFS::normalizePath(dirVirtualPath);
	if (norm == fsCurrentDir_)
		return;
	if (recordHistory)
	{
		fsBackHistory_.push_back(fsCurrentDir_);
		fsForwardHistory_.clear();
	}
	fsCurrentDir_ = norm;
	fsSelectedPaths_.clear();
	fsLastClickedPath_.clear();
}

void EditorApp::openFsPathAction(const std::string &virtualPath, bool isDirectory)
{
	auto &loc = Localization::instance();
	if (isDirectory)
	{
		navigateFsTo(virtualPath, true);
		return;
	}

	const AssetType type = AssetMeta::inferTypeFromExtension(virtualPath);
	if (type == AssetType::SCENE)
	{
		requestGuardedAction(PendingAction::OPEN_SCENE_PATH, virtualPath);
		return;
	}
	if (type == AssetType::AUDIO)
	{
		if (session_.audio().playSfx(virtualPath, AudioBus::UI) == 0)
		{
			assetFeedbackMsg_ = loc.get("audio.preview_missing") + virtualPath;
			assetFeedbackIsError_ = true;
		}
		else
		{
			audioPreviewPath_ = virtualPath;
			assetFeedbackMsg_.clear();
		}
		return;
	}
	if (type == AssetType::TEXTURE)
	{
		std::vector<uint8> imgBytes;
		rhi_.waitIdle();
		imguiBackend_.clearTextureBindingCache();
		if (session_.vfs().readBytes(virtualPath, imgBytes))
		{
			nvrhi::CommandListHandle cmd = rhi_.device()->createCommandList();
			if (texPreviewGpu_.loadFromMemory(rhi_.device(), cmd.Get(), imgBytes.data(), imgBytes.size(), TextureFilter::LINEAR, virtualPath))
			{
				texPreviewPath_ = virtualPath;
				showTexPreviewModal_ = true;
				openTexPreviewPopup_ = true;
				assetFeedbackMsg_.clear();
				return;
			}
		}
		assetFeedbackMsg_ = loc.get("fs.preview_missing") + virtualPath;
		assetFeedbackIsError_ = true;
		return;
	}
	if (type == AssetType::VIDEO)
	{
		if (videoPreviewPlayer_.openFromVFS(session_.vfs(), virtualPath, &session_.audio()))
		{
			videoPreviewPlayer_.setLoop(true);
			videoPreviewPlayer_.play();
			videoPreviewPath_ = virtualPath;
			showVideoPreviewModal_ = true;
			openVideoPreviewPopup_ = true;
			assetFeedbackMsg_.clear();
		}
		else
		{
			assetFeedbackMsg_ = loc.get("fs.preview_missing") + virtualPath;
			assetFeedbackIsError_ = true;
		}
		return;
	}

	if (session_.hasProject())
	{
		const std::string full = session_.resolveProjectPath(virtualPath);
		FileDialog::openWithDefaultApp(full);
	}
}

void EditorApp::requestDeleteFsPaths(const std::vector<std::string> &paths)
{
	deleteFsTargets_.clear();
	for (const std::string &p : paths)
	{
		if (!p.empty())
			deleteFsTargets_.push_back(p);
	}
	if (deleteFsTargets_.empty())
		return;
	showDeleteFsModal_ = true;
	openDeleteFsPopup_ = true;
}

void EditorApp::pasteFsClipboard(const std::string &destDir)
{
	if (!session_.hasProject() || fsClipboardPaths_.empty())
		return;
	auto &loc = Localization::instance();
	for (const std::string &src : fsClipboardPaths_)
	{
		const FileOpResult r = fsClipboardIsCut_
		    ? session_.movePath(src, destDir)
		    : session_.copyPath(src, destDir);
		if (!r.success)
		{
			assetFeedbackMsg_ = r.errorMessage;
			assetFeedbackIsError_ = true;
			return;
		}
	}
	if (fsClipboardIsCut_)
	{
		fsClipboardPaths_.clear();
		fsClipboardIsCut_ = false;
	}
	assetFeedbackMsg_.clear();
	(void)loc;
}

void EditorApp::drawFileSystemPanel()
{
	if (!moduleRegistry_.isVisible("assets"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.filesystem") + "###Assets";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();

		if (!session_.hasProject())
		{
			ImGui::TextDisabled("%s", loc.get("asset.no_project").c_str());
			drawPanelBlankContextMenu("assets", [&]() {
				if (ImGui::MenuItem(loc.get("asset.import").c_str()))
					promptImportAssetDialog();
			});
			ImGui::End();
			if (!visible)
			{
				moduleRegistry_.setVisible("assets", false);
				saveModuleVisibilitySettings();
			}
			return;
		}

		auto targetDirForNewItem = [&]() -> std::string {
			if (!fsSelectedPaths_.empty())
			{
				const std::string &sel = fsSelectedPaths_.front();
				if (session_.vfs().directoryExists(sel))
					return sel;
				return parentVirtualDir(sel);
			}
			return fsCurrentDir_;
		};

		if (ImGui::BeginTabBar("##FileSystemTabs"))
		{
			if (ImGui::BeginTabItem(loc.get("fs.tab.folder").c_str()))
			{
				const float fsToolbarRightEdge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
				auto toolbarWrapOrSameLine = [&](const char *nextLabel, bool firstBtn = false) {
					if (firstBtn)
						return;
					const float needW = ImGui::CalcTextSize(nextLabel).x + ImGui::GetStyle().FramePadding.x * 2.0f;
					if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + needW <= fsToolbarRightEdge)
						ImGui::SameLine();
				};

				toolbarWrapOrSameLine(loc.get("fs.new_folder").c_str(), true);
				if (ImGui::SmallButton(loc.get("fs.new_folder").c_str()))
				{
					createFsIsFolder_ = true;
					createFsParentDir_ = targetDirForNewItem();
					copyStrToBuf(createFsNameBuf_, sizeof(createFsNameBuf_), "NewFolder");
					createFsError_.clear();
					showCreateFsModal_ = true;
					openCreateFsPopup_ = true;
				}
				toolbarWrapOrSameLine(loc.get("fs.new_file").c_str());
				if (ImGui::SmallButton(loc.get("fs.new_file").c_str()))
				{
					createFsIsFolder_ = false;
					createFsParentDir_ = targetDirForNewItem();
					copyStrToBuf(createFsNameBuf_, sizeof(createFsNameBuf_), "new_script.lua");
					createFsError_.clear();
					showCreateFsModal_ = true;
					openCreateFsPopup_ = true;
				}
				toolbarWrapOrSameLine(loc.get("asset.import").c_str());
				if (ImGui::SmallButton(loc.get("asset.import").c_str()))
					promptImportAssetDialog();
				toolbarWrapOrSameLine(loc.get("fs.refresh").c_str());
				if (ImGui::SmallButton(loc.get("fs.refresh").c_str()))
					session_.scanAssets();
				toolbarWrapOrSameLine(loc.get("fs.collapse_all").c_str());
				if (ImGui::SmallButton(loc.get("fs.collapse_all").c_str()))
				{
					fsCollapseAllRequested_ = true;
					fsExpandedSet_.clear();
					settings_.data().fsExpandedDirs.clear();
					settings_.save();
				}

				ImGui::SetNextItemWidth(-1.0f);
				ImGui::InputTextWithHint("##FsSearch", loc.get("fs.search").c_str(), assetSearchBuf_, sizeof(assetSearchBuf_));

				if (!assetFeedbackMsg_.empty())
				{
					ImGui::PushStyleColor(ImGuiCol_Text, assetFeedbackIsError_ ? ImVec4(dangerColor_.x, dangerColor_.y, dangerColor_.z, 1.0f) : ImVec4(successColor_.x, successColor_.y, successColor_.z, 1.0f));
					ImGui::TextWrapped("%s", assetFeedbackMsg_.c_str());
					ImGui::PopStyleColor();
				}
				ImGui::Separator();

				// Single unified VS Code Explorer-style recursive tree view (folders + files inline)
				if (ImGui::BeginChild("FsExplorerTree", ImVec2(0.0f, 0.0f), true))
				{
					ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * appliedUiScale_, 2.0f * appliedUiScale_));
					ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * appliedUiScale_, 2.0f * appliedUiScale_));
					checkChildBlankRightClick("assets");

					if (ImGui::IsWindowFocused())
					{
						if (!fsSelectedPaths_.empty() && ImGui::IsKeyPressed(ImGuiKey_F2, false))
						{
							renameAssetOldPath_ = fsSelectedPaths_.front();
							copyStrToBuf(renameAssetNewBuf_, sizeof(renameAssetNewBuf_), Paths::toUtf8(Paths::fromUtf8(renameAssetOldPath_).filename()));
							renameAssetError_.clear();
							showRenameAssetModal_ = true;
							openRenameAssetPopup_ = true;
						}
						if (!fsSelectedPaths_.empty() && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
							requestDeleteFsPaths(fsSelectedPaths_);
						const ImGuiIO &io = ImGui::GetIO();
						if (io.KeyCtrl && !fsSelectedPaths_.empty() && ImGui::IsKeyPressed(ImGuiKey_C, false))
						{
							fsClipboardPaths_ = fsSelectedPaths_;
							fsClipboardIsCut_ = false;
						}
						if (io.KeyCtrl && !fsSelectedPaths_.empty() && ImGui::IsKeyPressed(ImGuiKey_X, false))
						{
							fsClipboardPaths_ = fsSelectedPaths_;
							fsClipboardIsCut_ = true;
						}
						if (io.KeyCtrl && !fsClipboardPaths_.empty() && ImGui::IsKeyPressed(ImGuiKey_V, false))
							pasteFsClipboard(targetDirForNewItem());
					}

					const bool hasFilter = (assetSearchBuf_[0] != '\0');
					std::unordered_map<std::string, std::vector<VfsDirEntry>> dirCache;
					auto getDirEntries = [&](const std::string &dirRel) -> const std::vector<VfsDirEntry> & {
						auto it = dirCache.find(dirRel);
						if (it != dirCache.end())
							return it->second;
						return dirCache.emplace(dirRel, session_.vfs().listDirectory(dirRel, false)).first->second;
					};

					std::unordered_map<std::string, bool> filterCache;
					std::function<bool(const std::string &)> dirMatchesFilter = [&](const std::string &dirRel) -> bool {
						if (!hasFilter)
							return true;
						auto it = filterCache.find(dirRel);
						if (it != filterCache.end())
							return it->second;
						bool matched = (!dirRel.empty() && containsCaseInsensitive(Paths::toUtf8(Paths::fromUtf8(dirRel).filename()), assetSearchBuf_));
						if (!matched)
						{
							for (const VfsDirEntry &child : getDirEntries(dirRel))
							{
								if (containsCaseInsensitive(child.name, assetSearchBuf_) || (child.isDirectory && dirMatchesFilter(child.virtualPath)))
								{
									matched = true;
									break;
								}
							}
						}
						filterCache[dirRel] = matched;
						return matched;
					};

					enum class PendingTreeOpKind : uint8
					{
						NONE = 0,
						OPEN_FILE,
						CREATE_FOLDER,
						CREATE_FILE,
						PASTE,
						MOVE_PATHS,
						COPY_PATHS,
						RENAME,
						DELETE_PATHS
					};
					struct PendingTreeOp
					{
						PendingTreeOpKind kind = PendingTreeOpKind::NONE;
						std::string targetPath;
						std::vector<std::string> sources;
					};

					std::vector<PendingTreeOp> pendingOps;
					std::vector<std::string> visibleOrder;
					struct DeferredClick
					{
						bool triggered = false;
						std::string path;
						bool isDir = false;
					} deferredClick;

					auto isCutPath = [&](const std::string &vpath) {
						return fsClipboardIsCut_ && (std::find(fsClipboardPaths_.begin(), fsClipboardPaths_.end(), vpath) != fsClipboardPaths_.end());
					};

					std::function<void(const std::string &, const std::string &, bool, uint64)> drawTreeEntry =
					    [&](const std::string &vpath, const std::string &displayName, bool isDir, uint64 fileSize) {
						    const bool isRoot = vpath.empty() && isDir;
						    if (!isRoot)
						    {
							    if (hasFilter)
							    {
								    if (isDir)
								    {
									    if (!dirMatchesFilter(vpath))
										    return;
								    }
								    else if (!containsCaseInsensitive(displayName, assetSearchBuf_) && !containsCaseInsensitive(vpath, assetSearchBuf_))
								    {
									    return;
								    }
							    }
							    visibleOrder.push_back(vpath);
						    }

						    const std::vector<VfsDirEntry> *childrenPtr = isDir ? &getDirEntries(vpath) : nullptr;
						    const bool isSel = isRoot
						        ? (fsSelectedPaths_.empty() && fsCurrentDir_.empty())
						        : (std::find(fsSelectedPaths_.begin(), fsSelectedPaths_.end(), vpath) != fsSelectedPaths_.end());

						    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding;
						    if (isDir)
							    flags |= ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
						    else
							    flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
						    if (isSel)
							    flags |= ImGuiTreeNodeFlags_Selected;

						    if (isDir)
						    {
							    if (fsCollapseAllRequested_)
								    ImGui::SetNextItemOpen(isRoot, ImGuiCond_Always);
							    else if (hasFilter)
								    ImGui::SetNextItemOpen(true, ImGuiCond_Always);
							    else if (isRoot || fsExpandedSet_.count(vpath) > 0)
								    ImGui::SetNextItemOpen(true, ImGuiCond_Once);
						    }

						    // Capture indented cursor X before TreeNodeEx (SpanAvailWidth sets ItemRectMin.x to content left)
						    const float indentScreenX = ImGui::GetCursorScreenPos().x;
						    const std::string nodeId = std::string("##FsTree_") + (isRoot ? "__root__" : vpath);
						    const bool opened = ImGui::TreeNodeEx(nodeId.c_str(), flags);

						    const ImVec2 rMin = ImGui::GetItemRectMin();
						    const ImVec2 rMax = ImGui::GetItemRectMax();
						    const float rowH = rMax.y - rMin.y;
						    const float textH = ImGui::GetTextLineHeight();
						    const float iconSz = std::min(textH, std::max(12.0f, rowH - 2.0f));
						    const float iconX = indentScreenX + ImGui::GetTreeNodeToLabelSpacing();
						    const float iconY = rMin.y + (rowH - iconSz) * 0.5f;
						    const AssetType assetType = isDir ? AssetType::UNKNOWN : AssetMeta::inferTypeFromExtension(displayName);
						    ImDrawList *dl = ImGui::GetWindowDrawList();
						    drawAssetTypeIcon(assetType, isDir, iconSz, ImVec2(iconX, iconY), dl);

						    const float labelX = iconX + iconSz + 6.0f * appliedUiScale_;
						    const float labelY = rMin.y + (rowH - textH) * 0.5f;
						    ImVec4 txtCol = isCutPath(vpath) ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled) : ImGui::GetStyleColorVec4(ImGuiCol_Text);
						    dl->PushClipRect(ImVec2(labelX, rMin.y), ImVec2(std::max(labelX + 4.0f, rMax.x - 4.0f), rMax.y), true);
						    dl->AddText(ImVec2(labelX, labelY), ImGui::ColorConvertFloat4ToU32(txtCol), displayName.c_str());
						    dl->PopClipRect();

						    if (ImGui::IsItemHovered())
						    {
							    const std::string typeKey = isDir ? "asset.type.folder" : (std::string("asset.type.") + AssetMeta::typeToString(assetType));
							    if (isRoot)
								    ImGui::SetTooltip("%s", loc.get("fs.root_name").c_str());
							    else if (isDir)
								    ImGui::SetTooltip("%s (%s)", vpath.c_str(), loc.get(typeKey).c_str());
							    else
								    ImGui::SetTooltip("%s (%s, %s)", vpath.c_str(), loc.get(typeKey).c_str(), formatFileSize(fileSize).c_str());
						    }

						    if (isDir && !isRoot && ImGui::IsItemToggledOpen())
						    {
							    if (opened)
								    fsExpandedSet_.insert(vpath);
							    else
								    fsExpandedSet_.erase(vpath);
							    settings_.data().fsExpandedDirs.assign(fsExpandedSet_.begin(), fsExpandedSet_.end());
							    settings_.save();
						    }

						    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
						    {
							    if (isRoot)
							    {
								    fsCurrentDir_.clear();
								    fsSelectedPaths_.clear();
								    fsLastClickedPath_.clear();
								    selectedAssetPath_.clear();
							    }
							    else
							    {
								    deferredClick = { true, vpath, isDir };
								    if (!isDir && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
									    pendingOps.push_back({ PendingTreeOpKind::OPEN_FILE, vpath, {} });
							    }
						    }

						    if (!isRoot && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
						    {
							    if (!isSel)
								    fsSelectedPaths_ = { vpath };
							    ImGui::SetDragDropPayload("VERYA_FS_PATHS", nullptr, 0);
							    ImGui::Text("%s (%zu)", displayName.c_str(), fsSelectedPaths_.size());
							    ImGui::EndDragDropSource();
						    }

						    if (isDir && ImGui::BeginDragDropTarget())
						    {
							    if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("VERYA_FS_PATHS"))
							    {
								    (void)pl;
								    const bool isCopy = ImGui::GetIO().KeyCtrl;
								    PendingTreeOp op;
								    op.kind = isCopy ? PendingTreeOpKind::COPY_PATHS : PendingTreeOpKind::MOVE_PATHS;
								    op.targetPath = vpath;
								    op.sources = fsSelectedPaths_;
								    pendingOps.push_back(std::move(op));
							    }
							    ImGui::EndDragDropTarget();
						    }

						    if (ImGui::BeginPopupContextItem())
						    {
							    if (!isRoot && !isSel)
							    {
								    fsSelectedPaths_ = { vpath };
								    fsLastClickedPath_ = vpath;
								    selectedAssetPath_ = vpath;
								    fsCurrentDir_ = isDir ? vpath : parentVirtualDir(vpath);
							    }

							    if (isDir)
							    {
								    if (ImGui::MenuItem(loc.get("fs.new_folder").c_str()))
									    pendingOps.push_back({ PendingTreeOpKind::CREATE_FOLDER, vpath, {} });
								    if (ImGui::MenuItem(loc.get("fs.new_file").c_str()))
									    pendingOps.push_back({ PendingTreeOpKind::CREATE_FILE, vpath, {} });
								    ImGui::Separator();
								    if (!isRoot)
								    {
									    if (ImGui::MenuItem(loc.get("fs.cut").c_str()))
									    {
										    fsClipboardPaths_ = fsSelectedPaths_;
										    fsClipboardIsCut_ = true;
									    }
									    if (ImGui::MenuItem(loc.get("fs.copy").c_str()))
									    {
										    fsClipboardPaths_ = fsSelectedPaths_;
										    fsClipboardIsCut_ = false;
									    }
								    }
								    if (ImGui::MenuItem(loc.get("fs.paste").c_str(), nullptr, false, !fsClipboardPaths_.empty()))
									    pendingOps.push_back({ PendingTreeOpKind::PASTE, vpath, {} });
								    if (!isRoot)
								    {
									    ImGui::Separator();
									    if (ImGui::MenuItem(loc.get("fs.rename").c_str()))
										    pendingOps.push_back({ PendingTreeOpKind::RENAME, vpath, {} });
									    if (ImGui::MenuItem(loc.get("action.delete").c_str()))
										    pendingOps.push_back({ PendingTreeOpKind::DELETE_PATHS, vpath, fsSelectedPaths_ });
								    }
								    else
								    {
									    ImGui::Separator();
									    if (ImGui::MenuItem(loc.get("asset.import").c_str()))
										    promptImportAssetDialog();
									    if (ImGui::MenuItem(loc.get("fs.refresh").c_str()))
										    session_.scanAssets();
								    }
								    ImGui::Separator();
								    if (ImGui::MenuItem(loc.get("fs.reveal_explorer").c_str()))
									    FileDialog::revealInExplorer(isRoot ? session_.projectDir() : session_.resolveProjectPath(vpath));
							    }
							    else
							    {
								    if (ImGui::MenuItem(loc.get("fs.open").c_str()))
									    pendingOps.push_back({ PendingTreeOpKind::OPEN_FILE, vpath, {} });
								    ImGui::Separator();
								    if (ImGui::MenuItem(loc.get("fs.cut").c_str()))
								    {
									    fsClipboardPaths_ = fsSelectedPaths_;
									    fsClipboardIsCut_ = true;
								    }
								    if (ImGui::MenuItem(loc.get("fs.copy").c_str()))
								    {
									    fsClipboardPaths_ = fsSelectedPaths_;
									    fsClipboardIsCut_ = false;
								    }
								    ImGui::Separator();
								    if (ImGui::MenuItem(loc.get("fs.rename").c_str()))
									    pendingOps.push_back({ PendingTreeOpKind::RENAME, vpath, {} });
								    if (ImGui::MenuItem(loc.get("action.delete").c_str()))
									    pendingOps.push_back({ PendingTreeOpKind::DELETE_PATHS, vpath, fsSelectedPaths_ });
								    ImGui::Separator();
								    if (ImGui::MenuItem(loc.get("fs.reveal_explorer").c_str()))
									    FileDialog::revealInExplorer(session_.resolveProjectPath(vpath));
							    }
							    ImGui::EndPopup();
						    }

						    if (isDir && opened && childrenPtr)
						    {
							    if (childrenPtr->empty() && !hasFilter)
							    {
								    ImGui::TreePush("##EmptyBranch");
								    ImGui::TextDisabled("%s", loc.get("fs.empty_dir").c_str());
								    ImGui::TreePop();
							    }
							    else
							    {
								    for (const VfsDirEntry &child : *childrenPtr)
									    drawTreeEntry(child.virtualPath, child.name, child.isDirectory, child.fileSize);
							    }
							    ImGui::TreePop();
						    }
					    };

					drawTreeEntry("", loc.get("fs.root_name"), true, 0);
					fsCollapseAllRequested_ = false;

					// Apply click selection after visibleOrder is populated for Shift+Click range selection
					if (deferredClick.triggered)
					{
						const ImGuiIO &io = ImGui::GetIO();
						if (io.KeyShift && !fsLastClickedPath_.empty())
						{
							auto itA = std::find(visibleOrder.begin(), visibleOrder.end(), fsLastClickedPath_);
							auto itB = std::find(visibleOrder.begin(), visibleOrder.end(), deferredClick.path);
							if (itA != visibleOrder.end() && itB != visibleOrder.end())
							{
								fsSelectedPaths_.clear();
								const auto lo = std::min(itA, itB);
								const auto hi = std::max(itA, itB);
								for (auto it = lo; it <= hi; ++it)
									fsSelectedPaths_.push_back(*it);
							}
							else
							{
								fsSelectedPaths_ = { deferredClick.path };
								fsLastClickedPath_ = deferredClick.path;
							}
						}
						else if (io.KeyCtrl)
						{
							auto it = std::find(fsSelectedPaths_.begin(), fsSelectedPaths_.end(), deferredClick.path);
							if (it != fsSelectedPaths_.end())
								fsSelectedPaths_.erase(it);
							else
								fsSelectedPaths_.push_back(deferredClick.path);
							fsLastClickedPath_ = deferredClick.path;
						}
						else
						{
							fsSelectedPaths_ = { deferredClick.path };
							fsLastClickedPath_ = deferredClick.path;
						}
						selectedAssetPath_ = deferredClick.path;
						fsCurrentDir_ = deferredClick.isDir ? deferredClick.path : parentVirtualDir(deferredClick.path);
					}

					// Execute deferred tree mutations safely after traversal
					for (const PendingTreeOp &op : pendingOps)
					{
						switch (op.kind)
						{
							case PendingTreeOpKind::OPEN_FILE:
								openFsPathAction(op.targetPath, false);
								break;
							case PendingTreeOpKind::CREATE_FOLDER:
								createFsIsFolder_ = true;
								createFsParentDir_ = op.targetPath;
								copyStrToBuf(createFsNameBuf_, sizeof(createFsNameBuf_), "NewFolder");
								createFsError_.clear();
								showCreateFsModal_ = true;
								openCreateFsPopup_ = true;
								break;
							case PendingTreeOpKind::CREATE_FILE:
								createFsIsFolder_ = false;
								createFsParentDir_ = op.targetPath;
								copyStrToBuf(createFsNameBuf_, sizeof(createFsNameBuf_), "new_script.lua");
								createFsError_.clear();
								showCreateFsModal_ = true;
								openCreateFsPopup_ = true;
								break;
							case PendingTreeOpKind::PASTE:
								pasteFsClipboard(op.targetPath);
								if (!op.targetPath.empty())
								{
									fsExpandedSet_.insert(op.targetPath);
									settings_.data().fsExpandedDirs.assign(fsExpandedSet_.begin(), fsExpandedSet_.end());
									settings_.save();
								}
								break;
							case PendingTreeOpKind::MOVE_PATHS:
							case PendingTreeOpKind::COPY_PATHS:
							{
								const bool isCopy = (op.kind == PendingTreeOpKind::COPY_PATHS);
								for (const std::string &src : op.sources)
								{
									if (src == op.targetPath)
										continue;
									const FileOpResult r = isCopy ? session_.copyPath(src, op.targetPath) : session_.movePath(src, op.targetPath);
									if (!r.success)
									{
										assetFeedbackMsg_ = r.errorMessage;
										assetFeedbackIsError_ = true;
									}
									else
									{
										assetFeedbackMsg_.clear();
									}
								}
								if (!op.targetPath.empty())
								{
									fsExpandedSet_.insert(op.targetPath);
									settings_.data().fsExpandedDirs.assign(fsExpandedSet_.begin(), fsExpandedSet_.end());
									settings_.save();
								}
								break;
							}
							case PendingTreeOpKind::RENAME:
								renameAssetOldPath_ = op.targetPath;
								copyStrToBuf(renameAssetNewBuf_, sizeof(renameAssetNewBuf_), Paths::toUtf8(Paths::fromUtf8(op.targetPath).filename()));
								renameAssetError_.clear();
								showRenameAssetModal_ = true;
								openRenameAssetPopup_ = true;
								break;
							case PendingTreeOpKind::DELETE_PATHS:
								requestDeleteFsPaths(op.sources);
								break;
							case PendingTreeOpKind::NONE:
								break;
						}
					}
					ImGui::PopStyleVar(2);
				}
				ImGui::EndChild();
				ImGui::EndTabItem();
			}

			if (ImGui::BeginTabItem(loc.get("fs.tab.assets").c_str()))
			{
				const float assetToolbarRightEdge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
				if (ImGui::Button(loc.get("asset.import").c_str()))
					promptImportAssetDialog();
				const float rescanNeed = ImGui::CalcTextSize(loc.get("asset.rescan").c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
				if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + rescanNeed <= assetToolbarRightEdge)
					ImGui::SameLine();
				if (ImGui::Button(loc.get("asset.rescan").c_str()))
					session_.scanAssets();
				if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + 140.0f * appliedUiScale_ <= assetToolbarRightEdge)
					ImGui::SameLine();
				ImGui::SetNextItemWidth(-1.0f);
				ImGui::InputTextWithHint("##AssetFilterTab", loc.get("asset.filter").c_str(), assetSearchBuf_, sizeof(assetSearchBuf_));

				ImGui::Separator();
				ImGui::BeginChild("AssetScroll");
				checkChildBlankRightClick("assets");

				if (ImGui::IsWindowFocused() && !selectedAssetPath_.empty() && ImGui::IsKeyPressed(ImGuiKey_F2, false))
				{
					renameAssetOldPath_ = selectedAssetPath_;
					copyStrToBuf(renameAssetNewBuf_, sizeof(renameAssetNewBuf_), Paths::toUtf8(Paths::fromUtf8(selectedAssetPath_).filename()));
					renameAssetError_.clear();
					showRenameAssetModal_ = true;
					openRenameAssetPopup_ = true;
				}

				for (const auto &rec : session_.assetDb().allRecords())
				{
					if (!containsCaseInsensitive(rec.virtualPath, assetSearchBuf_))
						continue;

					ImGui::PushID(rec.virtualPath.c_str());
					drawAssetTypeIconInline(rec.type, false, ImGui::GetTextLineHeight());
					ImGui::SameLine();
					const std::string rowLabel = rec.virtualPath + "##Asset_" + rec.virtualPath;
					const bool isSelected = (selectedAssetPath_ == rec.virtualPath);
					if (ImGui::Selectable(rowLabel.c_str(), isSelected, ImGuiSelectableFlags_AllowDoubleClick))
					{
						selectedAssetPath_ = rec.virtualPath;
						if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
							openFsPathAction(rec.virtualPath, false);
					}
					if (ImGui::BeginPopupContextItem())
					{
						selectedAssetPath_ = rec.virtualPath;
						if (ImGui::MenuItem(loc.get("fs.open").c_str()))
							openFsPathAction(rec.virtualPath, false);
						if (rec.type == AssetType::AUDIO && ImGui::MenuItem(loc.get("audio.stop_all").c_str()))
							session_.audio().stopAll();
						if (ImGui::MenuItem(loc.get("fs.rename").c_str()))
						{
							renameAssetOldPath_ = rec.virtualPath;
							copyStrToBuf(renameAssetNewBuf_, sizeof(renameAssetNewBuf_), Paths::toUtf8(Paths::fromUtf8(rec.virtualPath).filename()));
							renameAssetError_.clear();
							showRenameAssetModal_ = true;
							openRenameAssetPopup_ = true;
						}
						if (ImGui::MenuItem(loc.get("action.delete").c_str()))
							requestDeleteFsPaths({ rec.virtualPath });
						if (ImGui::MenuItem(loc.get("fs.reveal_explorer").c_str()))
							FileDialog::revealInExplorer(session_.resolveProjectPath(rec.virtualPath));
						ImGui::EndPopup();
					}
					ImGui::PopID();
				}
				ImGui::EndChild();
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}

		drawPanelBlankContextMenu("assets", [&]() {
			const std::string blankTargetDir = targetDirForNewItem();
			if (ImGui::MenuItem(loc.get("fs.new_folder").c_str()))
			{
				createFsIsFolder_ = true;
				createFsParentDir_ = blankTargetDir;
				copyStrToBuf(createFsNameBuf_, sizeof(createFsNameBuf_), "NewFolder");
				createFsError_.clear();
				showCreateFsModal_ = true;
				openCreateFsPopup_ = true;
			}
			if (ImGui::MenuItem(loc.get("fs.new_file").c_str()))
			{
				createFsIsFolder_ = false;
				createFsParentDir_ = blankTargetDir;
				copyStrToBuf(createFsNameBuf_, sizeof(createFsNameBuf_), "new_script.lua");
				createFsError_.clear();
				showCreateFsModal_ = true;
				openCreateFsPopup_ = true;
			}
			if (ImGui::MenuItem(loc.get("fs.paste").c_str(), nullptr, false, !fsClipboardPaths_.empty()))
				pasteFsClipboard(blankTargetDir);
			ImGui::Separator();
			if (ImGui::MenuItem(loc.get("asset.import").c_str()))
				promptImportAssetDialog();
			if (ImGui::MenuItem(loc.get("fs.refresh").c_str()))
				session_.scanAssets();
			if (ImGui::MenuItem(loc.get("fs.reveal_explorer").c_str()))
				FileDialog::revealInExplorer(blankTargetDir.empty() ? session_.projectDir() : session_.resolveProjectPath(blankTargetDir));
		});
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("assets", false);
		saveModuleVisibilitySettings();
	}
}

void EditorApp::drawDeleteFileModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("fs.delete_title") + "###DeleteFsModal";
	if (openDeleteFsPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openDeleteFsPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showDeleteFsModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showDeleteFsModal_)
		{
			showDeleteFsModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		if (deleteFsTargets_.size() == 1)
		{
			ImGui::TextWrapped(loc.get("fs.delete_confirm").c_str(), deleteFsTargets_.front().c_str());
		}
		else
		{
			ImGui::TextWrapped(loc.get("fs.delete_multi_confirm").c_str(), deleteFsTargets_.size());
		}
		ImGui::Separator();

		bool cancel = false;
		bool confirm = false;
		drawDeleteModalFooter(cancel, confirm);
		if (confirm)
		{
			for (const std::string &target : deleteFsTargets_)
			{
				const FileOpResult r = session_.deletePath(target);
				if (!r.success)
				{
					assetFeedbackMsg_ = r.errorMessage;
					assetFeedbackIsError_ = true;
				}
			}
			fsSelectedPaths_.clear();
			deleteFsTargets_.clear();
			showDeleteFsModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		else if (cancel)
		{
			deleteFsTargets_.clear();
			showDeleteFsModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawCreateFsItemModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get(createFsIsFolder_ ? "fs.create_folder_title" : "fs.create_file_title") + "###CreateFsModal";
	if (openCreateFsPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openCreateFsPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 440.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showCreateFsModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showCreateFsModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showCreateFsModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		const bool confirm = ImGui::InputText(loc.get("fs.item_name").c_str(), createFsNameBuf_, sizeof(createFsNameBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		if (!createFsError_.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(dangerColor_.x, dangerColor_.y, dangerColor_.z, 1.0f));
			ImGui::TextWrapped("%s", createFsError_.c_str());
			ImGui::PopStyleColor();
		}
		ImGui::Separator();

		if (ImGui::Button(loc.get("action.create").c_str()) || confirm)
		{
			const std::string rawName = createFsNameBuf_;
			const std::string targetRel = createFsParentDir_.empty() ? rawName : VFS::normalizePath(createFsParentDir_ + "/" + rawName);
			const FileOpResult r = createFsIsFolder_ ? session_.createFolder(targetRel) : session_.createFile(targetRel);
			if (r.success)
			{
				fsSelectedPaths_ = { r.resultPath };
				assetFeedbackMsg_.clear();
				showCreateFsModal_ = false;
				ImGui::CloseCurrentPopup();
			}
			else
			{
				createFsError_ = r.errorMessage;
			}
		}
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showCreateFsModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawTexturePreviewModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("fs.preview_texture") + "###TexPreviewModal";
	if (openTexPreviewPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openTexPreviewPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.85f, 540.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showTexPreviewModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showTexPreviewModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showTexPreviewModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextDisabled("%s (%ux%u)", texPreviewPath_.c_str(), texPreviewGpu_.width(), texPreviewGpu_.height());
		if (texPreviewGpu_.isValid())
		{
			const float maxW = modalW - 36.0f * appliedUiScale_;
			const float aspect = (texPreviewGpu_.height() > 0)
			    ? static_cast<float>(texPreviewGpu_.width()) / static_cast<float>(texPreviewGpu_.height())
			    : 1.0f;
			const float dispW = std::min(maxW, std::max(96.0f, static_cast<float>(texPreviewGpu_.width())));
			const float dispH = std::min(360.0f * appliedUiScale_, dispW / std::max(0.1f, aspect));
			ImGui::Image(reinterpret_cast<ImTextureID>(texPreviewGpu_.handle()), ImVec2(dispW, dispH));
		}
		ImGui::Separator();
		if (ImGui::Button(loc.get("action.close").c_str()))
		{
			showTexPreviewModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawVideoPreviewModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("fs.preview_video") + "###VideoPreviewModal";
	if (openVideoPreviewPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openVideoPreviewPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.88f, 620.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.88f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showVideoPreviewModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showVideoPreviewModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			videoPreviewPlayer_.close();
			showVideoPreviewModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextDisabled("%s", videoPreviewPath_.c_str());
		ImGui::Text(loc.get("video.status_fmt").c_str(),
		            static_cast<int>(videoPreviewPlayer_.width()),
		            static_cast<int>(videoPreviewPlayer_.height()),
		            videoPreviewPlayer_.currentTime(),
		            videoPreviewPlayer_.duration());

		if (videoPreviewPlayer_.texture().isValid())
		{
			const float maxW = modalW - 36.0f * appliedUiScale_;
			const float aspect = (videoPreviewPlayer_.height() > 0)
			    ? static_cast<float>(videoPreviewPlayer_.width()) / static_cast<float>(videoPreviewPlayer_.height())
			    : (16.0f / 9.0f);
			const float dispW = maxW;
			const float dispH = std::clamp(dispW / std::max(0.25f, aspect), 120.0f, 340.0f * appliedUiScale_);
			ImGui::Image(reinterpret_cast<ImTextureID>(videoPreviewPlayer_.texture().handle()), ImVec2(dispW, dispH));
		}

		if (videoPreviewPlayer_.isPlaying())
		{
			if (ImGui::Button(loc.get("video.pause").c_str()))
				videoPreviewPlayer_.pause();
		}
		else
		{
			if (ImGui::Button(loc.get("video.play").c_str()))
				videoPreviewPlayer_.play();
		}
		ImGui::SameLine();
		if (ImGui::Button(loc.get("video.stop").c_str()))
			videoPreviewPlayer_.stop();
		ImGui::SameLine();
		bool lp = videoPreviewPlayer_.isLooping();
		if (ImGui::Checkbox((loc.get("prop.loop") + "##VidPrevLoop").c_str(), &lp))
			videoPreviewPlayer_.setLoop(lp);
		ImGui::SameLine();
		float vol = videoPreviewPlayer_.volume();
		ImGui::SetNextItemWidth(110.0f * appliedUiScale_);
		if (ImGui::SliderFloat((loc.get("prop.volume") + "##VidPrevVol").c_str(), &vol, 0.0f, 1.0f, "%.2f"))
			videoPreviewPlayer_.setVolume(vol);

		if (videoPreviewPlayer_.duration() > 0.0)
		{
			float posSec = static_cast<float>(videoPreviewPlayer_.currentTime());
			if (ImGui::SliderFloat(loc.get("video.seek").c_str(), &posSec, 0.0f, static_cast<float>(videoPreviewPlayer_.duration()), "%.2f"))
				videoPreviewPlayer_.seek(posSec);
		}

		ImGui::Separator();
		if (ImGui::Button(loc.get("action.close").c_str()))
		{
			videoPreviewPlayer_.close();
			showVideoPreviewModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

}
