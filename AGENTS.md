# Verya 2D Game Engine — Agent & Developer Guide

Welcome to **Verya**, a production-grade, pure-2D C++20/CMake game engine for Windows.

## 1. Hard Architectural Boundaries

- **Pure 2D Only**: Verya is strictly a 2D engine (with 2.5D visual presentation via `PseudoHeight`, oblique/isometric projection, parallax layers, and normal-mapped 2D lighting).
  - **NEVER** add a perspective camera, depth buffer (`depthTestEnable`/`depthWriteEnable` must ALWAYS be `false`, framebuffers have color attachments only), 3D mesh importers, PBR metallic-roughness workflows, 3D shadow maps, or HRTF audio.
- **Standalone Runtime Separation**: `verya_core` is a static library. `verya_editor_core` contains editor/CLI logic and links `verya_core`. `verya_runtime` links **only** `verya_core` — zero editor code is ever compiled into exported games.
- **AI-Drivable Editor**: Every editing operation MUST go through `editor_core::CommandBus` and have a CLI (`verya_cli`) and Lua automation entrypoint. The ImGui GUI is strictly one frontend over `editor_core`.
- **Error Isolation**: Missing audio/texture assets degrade cleanly (silence or fallback checkerboard + warning log). Lua script syntax/runtime errors are caught, logged with exact `file:line`, and isolate only the offending script instance without crashing the engine.

## 2. Coding Style (nCine Convention)

All C++ code must pass `clang-format` using `.clang-format` at the repository root.

- **Indentation & Braces**:
  - Use **tabs** (`\t`, width 4) for indentation.
  - Allman brace placement (`{` on new line) for classes, functions, structs, enums, and control statements.
  - `namespace verya {` keeps `{` on the same line, with zero extra indentation inside the namespace.
  - `public:` / `protected:` / `private:` are indented 2 spaces relative to class body (`AccessModifierOffset: -2`).
- **Naming**:
  - Header guards: `#ifndef CLASS_VERYA_<UPPER_FILE_NAME>` / `#define CLASS_VERYA_<UPPER_FILE_NAME>`.
  - Types (`class`, `struct`, `enum`, `using`): `PascalCase`.
  - Enum class values: `UPPER_SNAKE_CASE`.
  - Functions, methods, local variables, parameters: `camelCase`.
  - Private/protected member variables: `camelCase_` (trailing underscore).
  - Public POD struct fields (e.g., ECS components, descriptors): `camelCase` (no trailing underscore).
- **Documentation & Structure**:
  - Use `///` Doxygen comments on public classes, structs, enums, and methods.
  - Group `.cpp` definitions with nCine section banners:
    - `///////////////////////////////////////////////////////////`
    - `// CONSTRUCTORS and DESTRUCTOR`
    - `// PUBLIC FUNCTIONS`
    - `// PROTECTED FUNCTIONS`
    - `// PRIVATE FUNCTIONS`
- **Windows Safety**:
  - All sources are UTF-8 without BOM (`/utf-8`).
  - Never include `<windows.h>` in public headers; isolate Win32 calls to `.cpp` files with `NOMINMAX` and `WIN32_LEAN_AND_MEAN`.

## 3. Build, Format & Test Commands

```powershell
# Configure (Visual Studio 2022, x64)
cmake -B build -G "Visual Studio 17 2022" -A x64 -DVERYA_BUILD_TESTS=ON

# Build all targets
cmake --build build --config Debug --parallel

# Run all automated tests
ctest --test-dir build -C Debug --output-on-failure

# Format modified C++ files
& "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin\clang-format.exe" -i <files...>
```

## 4. RHI & Shader Rules

- Graphic backend uses **NVRHI** over **Vulkan** (`NVRHI_BUILD_SHARED=OFF`).
- `VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE` lives exclusively in `engine/src/rhi/VulkanContext.cpp`.
- All Vulkan queues require Vulkan 1.2 timeline semaphores enabled during `VkDevice` creation.
- Shaders are authored in GLSL 450 in `shaders/` and compiled at runtime/load-time via `glslang` (`ShaderCompiler`) with disk caching—no external Vulkan SDK installation required.
- Both `VulkanContext` (windowed & headless offscreen) and `Renderer2D` must support headless offscreen execution for automated rendering tests.

## 5. Asset Pipeline & Serialization Rules

- Every asset file has a `.meta` JSON sidecar storing a stable `uuid`, `type`, and `importSettings`.
- `.vscene`, `.vprefab`, `.vproj`, and `.meta` files use human-readable indented JSON with `"formatVersion": 1`.
- Scene references store asset `uuid` (with optional `pathHint`) so renaming or moving assets never breaks references.
- Game code reads assets strictly through `VFS` (`DirectoryMount` in editor, `ArchiveMount` `.vpak` in exported runtime) so editor and runtime behave identically.

## 6. Milestone Discipline

Before any commit to `main`:
1. Run `clang-format` on all changed `.h`/`.cpp` files.
2. Build with zero errors and run `ctest --test-dir build -C Debug --output-on-failure` until 100% green.
3. Update `docs/ACCEPTANCE_CHECKLIST.md` to match verified capabilities.
4. Inspect `git diff` to ensure pure-2D boundaries, error isolation, RAII ownership, and test coverage.
