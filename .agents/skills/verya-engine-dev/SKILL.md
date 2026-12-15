---
name: verya-engine-dev
description: Development rules, nCine coding style, ECS/RHI/Shader patterns, and verification workflow for contributing to the Verya 2D game engine.
---

# Verya Engine Development Skill

Use this skill whenever modifying C++ engine source, shaders, CMake files, or unit tests inside `Verya`.

## 1. Strict nCine Code Style Checklist

- Run `clang-format` (`C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin\clang-format.exe -i`) on every touched `.h` and `.cpp`.
- Header guards follow `#ifndef CLASS_VERYA_<NAME>` / `#define CLASS_VERYA_<NAME>`.
- Tabs for indentation, Allman braces, `namespace verya {` on one line without indenting contents.
- Member variables end with `_` (`camelCase_`). Local variables/methods use `camelCase`. Classes/structs/enums use `PascalCase`. Enum values use `UPPER_SNAKE_CASE`.
- Add `///` Doxygen comments for all public symbols and keep `.cpp` files organized with `///////////////////////////////////////////////////////////` banners.

## 2. Pure 2D & NVRHI Rules

- Never enable depth testing or depth writing (`depthTestEnable = false`, `depthWriteEnable = false`). Never attach a depth buffer to any `nvrhi::FramebufferDesc`.
- Always check `VulkanContext::isValid()` in GPU tests; if running on a headless machine with no Vulkan ICD, return cleanly with a skipped diagnostic message rather than crashing, while asserting full pass on GPU-capable hosts.
- When adding a new GLSL shader in `shaders/`, write GLSL 450 compatible with `glslang` Vulkan semantics (`layout(binding = ...)` / `layout(set = ...)`), matching NVRHI's Vulkan binding layout (`VK_DESCRIPTOR_TYPE_*` via `BindingLayoutDesc`).

## 3. Adding ECS Components or Serialized Fields

1. Define the component POD/struct in `engine/include/verya/ecs/Components.h`.
2. Register serialization/deserialization in `engine/src/ecs/SceneSerializer.cpp` (preserving `formatVersion` compatibility and defaults).
3. Expose inspector property getters/setters in `editor_core` (`EditorCommands` + `CliRunner` + `EditorLuaAPI`) and the ImGui Inspector panel.
4. Expose read/write bindings in `engine/src/scripting/LuaBindings.cpp` under `verya.<module>`.
5. Add unit tests in `tests/` verifying ECS round-trip, JSON serialization, Lua access, and runtime behavior.

## 4. Verification Before Commit

```powershell
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug --output-on-failure
```

Ensure zero compiler errors, zero Vulkan validation errors, zero memory leaks, and update `docs/ACCEPTANCE_CHECKLIST.md`.
