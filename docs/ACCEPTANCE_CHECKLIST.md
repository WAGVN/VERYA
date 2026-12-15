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
- [ ] Box2D 2D physics wrapper (XY bodies, sensors, triggers, raycasts, tilemap colliders)
- [ ] CPU `ParticleSystem` with fixed seed reproducibility & lighting/sorting integration
- [ ] `AudioEngine` via miniaudio (pooled SFX, streaming music, master/bus volume, fade, 2D pan/attenuation, missing-asset silence fallback)
- [ ] In-game 2D `UISystem` (9-slice panels, buttons, progress bars, i18n labels, inventory slots)
- [ ] Lua 5.4 scripting engine with file:line error isolation & complete `verya.*` API
- [ ] `.meta` UUID asset database (survives rename/move), extensible `AssetRegistry`, live `HotReload`
- [ ] Unified `VFS` (`DirectoryMount` vs `ArchiveMount` `.vpak`) & standalone `GameExporter`
- [ ] M4 Unit & Integration Tests green

## Milestone 5 — Editor & Feature Showcase
- [ ] Undoable/redoable `CommandBus` covering 100% of editor operations
- [ ] `verya_cli` & Lua editor automation scripting (fully AI-controllable)
- [ ] ImGui + NVRHI Docking GUI Editor (ZH/EN live toggle, Viewport, Hierarchy, Inspector, Asset Browser, Console, Debug Draw, Export)
- [ ] Comprehensive Feature Showcase scene exercising every component & full Lua API
- [ ] M5 Tests & Editor smoke test green

## Milestone 6 — Don't Starve Survival Prototype
- [ ] Built & exported purely via CLI/Lua automation from an empty project directory
- [ ] Playable survival loop: movement, harvesting, animation events, pseudo-height drops, day/dusk/night 2D lighting, flickering campfire light + particles + spatial audio, hunger/sanity/health UI in ZH/EN
- [ ] Exported standalone `DontStarveProto.exe` + `game.vpak` verified green
- [ ] Final full test suite, `clang-format`, and code review complete
