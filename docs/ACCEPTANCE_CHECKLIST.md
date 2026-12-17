# Verya Feature & Milestone Acceptance Checklist

Status Legend: `[x]` Verified & Tested | `[ ]` Pending

## Milestone 1 — Skeleton, RHI, ECS, Serialization, Logging, CI
- [x] Git repository initialized & pushed to `https://github.com/WAGVN/VERYA`
- [x] nCine `.clang-format` configured and enforced
- [x] `AGENTS.md` and `.agents/skills/` documentation complete
- [x] CMake + `FetchContent` third-party build (`glfw`, `nvrhi`, `glm`, `miniaudio`, `lua`, `box2d`, `imgui`, `nlohmann_json`, `pugixml`, `stb`, `doctest`, `miniz`, `glslang`)
- [x] Tiered logging with module filters (`core/Log`)
- [x] Windows SEH crash handler with stack trace & recent `ActionHistory` dump (`core/CrashHandler`)
- [x] Localization manager supporting ZH/EN live switch (`core/Localization`)
- [x] 2D math & Ortho/Iso/Oblique coordinate conversion (`math/Math2D`, `math/CoordConvert`)
- [x] GLFW window & input system (`platform/Window`, `platform/Input`)
- [x] NVRHI Vulkan RHI backend (windowed + headless offscreen) + `glslang` runtime SPIR-V compiler, zero depth buffer (`rhi/VulkanContext`, `rhi/ShaderCompiler`)
- [x] Generational ECS registry & component pools (`ecs/Registry`)
- [x] Versioned JSON scene (`.vscene`) & prefab (`.vprefab`) serialization (`ecs/SceneSerializer`, `ecs/Prefab`)
- [x] GitHub Actions CI workflow (`.github/workflows/ci.yml`)
- [x] M1 Unit Tests green (`test_log_crash`, `test_math_coords`, `test_ecs`, `test_scene_serialization`, `test_vulkan_rhi`)

## Milestone 2 — 2D Core Renderer
- [x] Orthographic `Camera2D` (pan, zoom, rotation, pixel-perfect, world/screen, iso/oblique)
- [x] Stable 64-bit `SortKey` (`layer -> depth -> Y`) with transparent blending, zero depth buffer
- [x] Automatic `SpriteBatch` by texture/material with draw-call telemetry, tint, UV flip, 9-slice stretching
- [x] `TextureAtlas` loader & region lookup
- [x] Frame `Animation` clips with event frames (footsteps, attack hitboxes)
- [x] M2 Unit & GPU Offscreen Tests green

## Milestone 3 — 2.5D Presentation
- [x] `ParallaxLayer` with independent X/Y scroll factors, repeat modes, infinite scrolling
- [x] Tiled TMX (XML/CSV/zlib) & JSON loader (Orthogonal, Isometric, Oblique; tile/collision/object layers)
- [x] Large-world `ChunkStreamer` (chunk load/unload around camera)
- [x] `PseudoHeight` (`zOffset`) affecting draw position, scale, shadow size while physics stays XY
- [x] 2D ground projection shadows + simple 2D occluder shadow casting
- [x] Per-pixel 2D lighting (normal maps + point/directional/spot + ambient + lightmap + cave/night)
- [x] Bitmap font + SDF font with CJK/Chinese support
- [x] Lightweight Post-Processing (tone mapping, color grading, vignette, screen shake, glitch/underwater filters)
- [x] M3 Unit & GPU Offscreen Tests green

## Milestone 4 — Full Gameplay Support
- [x] Box2D 2D physics wrapper (XY bodies, sensors, triggers, raycasts, tilemap colliders)
- [x] CPU `ParticleSystem` with fixed seed reproducibility & lighting/sorting integration
- [x] `AudioEngine` via miniaudio (pooled SFX, streaming music, master/bus volume, fade, 2D pan/attenuation, missing-asset silence fallback)
- [x] In-game 2D `UISystem` (9-slice panels, buttons, progress bars, i18n labels, inventory slots)
- [x] Lua 5.4 scripting engine with file:line error isolation & complete `verya.*` API
- [x] `.meta` UUID asset database (survives rename/move), extensible `AssetRegistry`, live `HotReload`
- [x] Unified `VFS` (`DirectoryMount` vs `ArchiveMount` `.vpak`) & standalone `GameExporter`
- [x] M4 Unit & Integration Tests green

## Milestone 5 — Editor & Feature Showcase
- [x] Undoable/redoable `CommandBus` covering 100% of editor operations
- [x] `verya_cli` & Lua editor automation scripting (fully AI-controllable)
- [x] ImGui + NVRHI Docking GUI Editor (ZH/EN live toggle, Viewport, Hierarchy, Inspector, Asset Browser, Console, Debug Draw, Export)
- [x] Comprehensive Feature Showcase scene exercising every component & full Lua API
- [x] M5 Tests & Editor smoke test green

## Milestone 6 — Don't Starve Survival Prototype
- [x] Built & exported purely via CLI/Lua automation from an empty project directory
- [x] Playable survival loop: movement, harvesting, animation events, pseudo-height drops, day/dusk/night 2D lighting, flickering campfire light + particles + spatial audio, hunger/sanity/health UI in ZH/EN
- [x] Exported standalone `DontStarveProto.exe` + `game.vpak` verified green
- [x] Final full test suite, `clang-format`, and code review complete

## Milestone 7 — Release Portability, Event Wiring, Exporter Hardening & CI (Phase A)
- [x] A1: Build-time `verya_shader_baker` generates embedded Vulkan SPIR-V headers; zero `VERYA_SOURCE_DIR` dependency in `verya_core` and `verya_runtime`
- [x] A2: `platform/Paths` using Win32 wide-char `GetModuleFileNameW`, `GetCommandLineW`, `%LOCALAPPDATA%` user data & rotated logs, UTF-8/Unicode path support across `VFS`/`PakArchive`/`Log`/`CrashHandler`
- [x] A3: Deferred `PhysicsWorld2D` contact queue safely dispatching Lua `onCollisionEnter`/`onCollisionExit`/`onTriggerEnter`/`onTriggerExit` in both Runtime and Editor PIE
- [x] A4/A6: Explicit Runtime initialization/config failure handling (non-zero exit codes), VFS font lookup before system fallback, bounded `FixedStepRunner`, and automatic `VulkanContext` swapchain `OUT_OF_DATE`/`SUBOPTIMAL` recovery
- [x] A5: Hardened `GameExporter` with blacklist/whitelist filtering, deterministic archive sorting, `.vscene`/`.vprefab` missing asset validation, and atomic staging swap
- [x] A7: Honest `VERYA_REQUIRE_GPU` test skip/enforce gating, Debug/Release/Runtime-only CI matrix, and full M7 portability test suite (`40/40` green)

## Milestone 8 (M8.0) — Unified RenderPipeline2D, World Transforms, Subsystems & Security Baseline
- [x] `B1/B4a/D4`: Unified `RenderPipeline2D` shared by Runtime & Editor (`R8_UNORM` shadow mask, swapchain/viewport resize target invalidation across all 5 passes, world-space `Text2DComponent` with i18n & outline)
- [x] `B2/B3`: `WorldTransform2DComponent` hierarchical composition & `activeInHierarchy` propagation, cycle-rejecting `Scene::setParent`, O(1) `Scene::findByUUID` index, and dual-component `Registry::each<A, B>` views
- [x] `B4b/c/e`: `AnimationLibrary::loadFromVFS`, `Localization::loadFromVFS`, and `AudioSource2DComponent` auto-play/spatial tracking/destruction cleanup
- [x] `B5/B8`: Lua VFS `require` searcher, `onDestroy` lifecycle hooks, scratch vector reuse; `PhysicsWorld2D` Static/Kinematic vs Dynamic transform sync, runtime collider mutation rebuild, O(1) `overlapAABB`
- [x] `B7/C6/E3`: Undoable `SetParentCmd` and `InstantiatePrefabCmd` in `EditorSession`, `AnimationSystem` in PIE `stepSimulation`, expanded `EditorApp` Inspector & live hot-reload polling
- [x] `C3/C4/D7/D1`: VFS `..`/drive traversal rejection, `PakArchive::open` bounds/size validation, `Texture2D` `R8_UNORM` in-place `SDFFont` GPU atlas upload, O(1) `Log` ring buffer, and standalone `verya_bench` CLI
- [x] Verification (`VERYA_REQUIRE_GPU=1`, local NVIDIA GeForce RTX 4060): Debug `ctest` 100% green, Release `verya_tests.exe` `47/47` test cases (`1324/1324` assertions, `0` skipped), `verya_bench` baseline recorded in `docs/PERF_BASELINE.md`

## Milestone 8.1 — Roadmap W2–W5, Unified AssetManager & Consumer Hardening
- [x] `W2/B3r`: Zero-allocation `Scene::updateWorldTransforms()` moved out of `RenderPipeline2D` into simulation/update loops (`transformVisitState_` vector, **4.5x speedup** on `ecs10k`: `1.135 -> 0.251 ms`), transform-less child `activeInHierarchy` propagation, 3-component `Registry::each<A, B, C>`, and `Prefab` UUID indexing
- [x] `W3/W4`: Full `WorldTransform2D` support in `PhysicsWorld2D` (parent-local dynamic writeback, polygon vertex value mutation rebuild, live `RigidBody2D` property sync), `ParticleSystem`, `ParallaxLayer`, `UISystem` (`activeInHierarchy`), `Shadow2D` transformed occluders, `Lighting2D` rotated directions, Tilemaps, Lua `getWorldScale`, Editor OBB picking, and stricter Localization/Animation VFS filtering
- [x] `W5/C1`: Unified `AssetManager` shared by Runtime and Editor (honoring `.meta` `filter` import settings), `RenderPipeline2D` `lightmap` pass wiring, zero-alloc frustum-culled `worldTextScratch_`, and `VulkanContext::waitIdle()` NVRHI volatile CB garbage collection
- [x] Verification (`VERYA_REQUIRE_GPU=1`, local NVIDIA GeForce RTX 4060): Debug `ctest` 100% green (`12.82s`), Release `verya_tests.exe` `50/50` test cases (`1354/1354` assertions, `0` skipped, including 50x resize soak test with `0` validation errors), Release `verya_bench.exe` updated in `docs/PERF_BASELINE.md`

## Milestone 9 — Graphical Project/File Management, Unified Settings Center & UI Polish
- [x] Native OS File/Folder Dialogs (`editor_core::FileDialog`): Win32 COM `IFileOpenDialog` / `IFileSaveDialog` isolated in `.cpp` (no external libraries), category filters (`assetImportFilters`, `sceneFilters`), silent cancellation, UTF-8 paths, headless bypass, and test override hooks (`verya_runtime` links strictly `verya_core` only)
- [x] Graphical Project Manager (Launcher): Default view without `--project` featuring `New Project...` (name + OS folder browse + preview), `Open Project...`, searchable Recent Projects list (`[Valid]`/`[Missing]`, timestamp, remove/clean missing), plus `Save / Don't Save / Cancel` unsaved guard across project switching, scene switching, and OS window close
- [x] Asset Import, Rename & Scene Management: File -> `New Project...`, `Open Project...`, `Return to Project Manager`, `New Scene`, `Open Scene`, `Save Scene`, `Save Scene As...`, `Rename Scene...`; Export `Browse...`; Asset Browser `Import...` with auto-subdir routing & `_1`/`_2` collision numbering + undoable `ImportAssetCmd`; undoable `RenameAssetCmd` preserving `.meta` UUIDs & updating active scene/`project.vproj`; `verya_cli` & Editor Lua parity
- [x] Unified Settings Center & Theme Polish: Vector gear button (`Ctrl+,` and Launcher/MenuBar top-right) replacing scattered Language/Scale/Grid menus; 4-category dialog (`General`, `Appearance`, `Paths`, `Projects`), 3 full themes (`Dark Slate`, `Light Studio`, `Midnight Blue`), live DPI/UI scaling, immediate JSON persistence (`editor_settings.json`), and complete EN/ZH localization
- [x] Verification (`VERYA_REQUIRE_GPU=1`, local NVIDIA GeForce RTX 4060): `clang-format --dry-run --Werror` clean across all modified files, Debug & Release builds 0 errors, Debug `ctest` 100% green, Release `verya_tests.exe` `54/54` test cases (`1485/1485` assertions, `0` skipped, including Win32 COM STA/MTA non-blocking dialog checks), plus 30-frame visual smoke inspection of Launcher, New Project modal, Workspace, and Settings Center (`zh-CN` & `en`)

## Milestone 10 — Editor UX Polish, Full Titlebar Drag, Registries & Audio/Render Debug Panels
- [x] Dedicated Idempotency Bug Fixes: Separate `Reset Default Settings` vs thorough idempotent `Reset Default Layout` (`DockContextClearNodes` full rebuild across all split/merged dock nodes); fresh unscaled `ImGuiStyle` construction eliminating cumulative scaling/font bloat on repeated theme switches (`--test-theme-stress 25` -> `style delta=0`)
- [x] Stages 1–4 (Top Bar, Thorough Project Delete, Module Toggles & Full Title-Bar Drag): Horizontally centered `Play/Pause/Stop/Step` bar; plain-text `Settings` menu entry next to `File/Edit/View` (zero gear icons or duplicate File/Edit settings items); `EditorSession::deleteProject` removing files, handles, and recent history so same-name recreation succeeds immediately (`cli` & `lua` parity); `EditorModuleRegistry` + `Settings -> Modules` persisted checkboxes; full title-bar docking undock/snap via `ImGui::StartMouseMovingWindowOrNode`
- [x] Stages 5–7 (Hierarchy Eye, Viewport Interaction, Shortcuts & Reliable Modals): Hierarchy vector Eye visibility toggle (`TagComponent.active` undoable via `SetEntityActiveCmd`), extensible `ContextMenuRegistry` (Rename, Change Type, Add Script, Cut/Copy/Paste, Delete confirmation); Viewport left-empty/middle pan, wheel zoom, equal-aspect square grid + Top/Left Vernier rulers, dedicated bottom toolbar (`Reset Camera` before Colliders/Lights/Occluders, Move/Rotate/Scale/Shear gizmo modes, Zoom & Quads/DC stats), right-click overlap cycling + context menu; `ShortcutRegistry` 1–3 key capture with conflict rejection & persistence; one-shot popup open flags + blank-space panel close context menu
- [x] Stages 8–9 (Audio & Video/Render Debug Panels): `AudioEngine` per-bus mute/volume propagation, live RMS/peak levels, active voices/music/device inspection & `Audio Debug` panel (`Master/SFX/Music/Ambience/UI` faders, voice list, selected `AudioSource2D` audition + 2D spatial pan bar, Asset Browser audio preview + missing-asset warning); `RenderPipeline2D` intermediate target inspection (`Final`, `G-Buffer Albedo/Normal`, `ShadowMask`, `Lit`), lighting/post-process bypass toggles, PNG screenshot & zero-dep `VideoRecorder` (`MJPEG AVI` + `PNG Sequence`)
- [x] Verification (`VERYA_REQUIRE_GPU=1`, local NVIDIA GeForce RTX 4060): `clang-format --dry-run --Werror` clean across all 21 modified/added C++ files, Debug & Release builds 0 errors, `verya_runtime` isolated strictly on `verya_core`, Debug `ctest` 100% green, Release `verya_tests.exe` `59/59` test cases (`1572/1572` assertions, `0` skipped), `--test-theme-stress 25` zero drift, plus ZH-CN Launcher/Workspace/Settings visual verification

## Milestone 11 — P0 Bug Fixes, Explorer File System Panel, Tween + Keyframe Timeline Animation & FFmpeg Video Playback
- [x] P0 Bugs 1–6 Fixed: Unified delete wording (`Delete Permanently` / `彻底删除`) across Localization and all delete modals; fixed child scroll blank-area right-click menu propagation (`checkChildBlankRightClick` + `pendingBlankCtxModule_`) across all panels (`Hierarchy`, `File System`, `Viewport`, `Console`, `Inspector`, `Profiler`, `Audio Debug`, `Render Debug`, `Timeline`); removed all visible shortcut hint text in UI menus/tooltips/dialogs while keeping `ShortcutRegistry` functional; standardized delete confirmation modal footer (bottom-right, `Cancel` left / red `Delete Permanently` right, `Esc`/`Enter`); replaced `[type]` bracket labels with vector `ImDrawList` icons + localized hover tooltips (`drawAssetTypeIcon`); hardened `Window.cpp` (`GLFW_PLATFORM_ERROR` 65544 rate-limited WARN + minimized/iconified `contentScale` cache & multi-monitor fullscreen fallback)
- [x] P1 Writable VFS & VS Code Explorer Tree File System Panel: Extended `VFS` / `IVfsMount` with `VfsDirEntry` & `listDirectory`, introduced writable `IEditableVfsMount` implemented by `DirectoryMount` with path-traversal guards while keeping `ArchiveMount` (`.vpak`) read-only; implemented undoable/redoable `CommandBus` file/folder operations (`createFolder`, `createFile`, recursive `deletePath` with `.meta` UUID snapshot/restore, `movePath` including root `""` destination preserving UUIDs & updating scenes, directory/file `renameAsset`, `copyPath` assigning fresh UUIDs) + `CliRunner` (`fs`) + `EditorLuaAPI` (`editor.fs*`) + Win32 `revealInExplorer` / `openWithDefaultApp`; built unified VS Code Explorer-style recursive tree in `Folder View` (`[chevron] [vector icon] [name]`, recursive search auto-expand, `Collapse All`, deferred drag-move/Ctrl-copy & root/folder/file/blank context menus, multi-select, type-aware open/preview modals + `Asset View`)
- [x] P2 Animation System (`TweenSystem` + Basic `KeyframeTimeline`): Implemented `TweenSystem` (22 easing curves, property tweens, Sequence/Parallel/Delay/Callback builders, loop modes `NONE`/`COUNT`/`INFINITE`/`PING_PONG`, entity-destroy cleanup, and `verya.tween.*` Lua API); implemented `KeyframeTimeline` (`Step`/`Linear`/`EaseIn`/`EaseOut`/`EaseInOut`/`CubicBezier`), `TimelinePlayerComponent`, `KeyframeTimelineSystem`, and docked Editor `Timeline` panel; synchronized updates identically in `runtime/main.cpp` and `EditorSession::stepSimulation` (Skeletal Animation 3.3 explicitly deferred to next stage)
- [x] P3 FFmpeg Video Playback (`VideoPlayer`, `VideoSystem`, `VideoPlayerComponent`): Integrated **statically linked** MSVC-compiled FFmpeg 8.1 LGPL (`avformat.lib`/`avcodec.lib`/`avutil.lib`/`swscale.lib`/`swresample.lib` built automatically via `cmake/build_ffmpeg_static.ps1` with NASM SIMD & relative paths, zero external FFmpeg DLLs or source-tree path leaks); added `Texture2D::updateRGBA8` and `AudioEngine` ring-buffer `PcmStreamVoice`; built PIMPL `VideoPlayer` decoding directly from VFS / `.vpak` via `AVIOContext` on a background thread with audio-video sync, play/pause/stop/seek/loop/rate/completion callback, Lua `verya.video.*` API, Editor `VideoPlayer` Inspector + Video Preview modal, and graceful missing/corrupt fallback
- [x] P4 Editor UX Polish, Localization, Exit Button, Console Tab Row & Viewport Upgrade: Unified delete labels to `Delete` / `删除`, renamed `视口` to `视窗`, added crisp vector top-right `×` exit button on both the Workspace menu bar (with unsaved-changes guard) and Project Manager header, defaulted `Console | Profiler | Audio Debug | Animation Timeline` into the same bottom dock tab row (`layoutSchemaVersion = 3`, giving Inspector full right-column height), added three explicit OS window display modes (`Windowed` / `Borderless Window` / `Fullscreen`) across `Window`, `EditorSettings`, View menu, Settings -> Appearance, Launcher header, `F11` toggle, and `Runtime`, and upgraded the Viewport (`视窗`) with non-overflowing Vernier rulers + `px` corner cap, sub-grid + origin dot, Primary Camera2D framing guide, hover/selected OBB outlines & corner handles, axis-constrained Move/Scale/Rotate gizmo with live readout badge & grid/angle/scale snapping (`Snap` / `Shift`), cursor-anchored exponential zoom, `Space`/middle panning, `F`/`Focus` & Hierarchy double-click framing, drag-and-drop Texture/Prefab spawning, and measured-height wrapping bottom toolbar
- [x] Verification (`VERYA_REQUIRE_GPU=1`, local NVIDIA GeForce RTX 4060): `clang-format --dry-run --Werror` clean across all modified/added C++ files, Debug & Release builds 0 errors/0 warnings, `verya_runtime` linked strictly to `verya_core`, `dumpbin /dependents` confirms 0 FFmpeg DLL imports on `verya_editor.exe` (`12.12 MB`) & `verya_runtime.exe` (`10.75 MB`), isolated single-file execution verified, Debug `ctest` 100% green, Release `verya_tests.exe` `65/65` test cases (`1780/1780` assertions, `0` failed, `0` skipped)
