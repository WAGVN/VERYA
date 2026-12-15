# Verya Architecture Overview

## Module Dependency Graph

```
+-------------------+     +-------------------+
|   verya_editor    |     |     verya_cli     |
| (ImGui + Docking) |     | (Headless Batch)  |
+---------+---------+     +---------+---------+
          |                         |
          +------------+------------+
                       |
                       v
              +-----------------+
              | verya_editor_core|  (CommandBus, CliRunner, EditorLuaAPI, EditorSession)
              +--------+--------+
                       |
                       v
+-----------------+    |
|  verya_runtime  +----+--->  +------------+  <---  verya_bench (Headless GPU/CPU Bench)
| (Standalone Exe)|           | verya_core |  (Static Library)
+-----------------+           +------------+
                                 |  Core, Math, Platform/Paths, RHI (NVRHI/Vulkan),
                                 |  Embedded SPIR-V (verya_shader_baker), ECS/WorldTransform2D,
                                 |  AssetManager/VFS/PakArchive, RenderPipeline2D, Physics (Box2D),
                                 |  Lua 5.4 Scripting, Audio (miniaudio), UI, GameExporter
```

## Simulation & Transform Dataflow

- **Simulation Tick**: Fixed-step `FixedStepRunner` + `PhysicsWorld2D` -> `PseudoHeightSystem` -> `ParallaxSystem` -> `AnimationSystem` -> `ParticleSystem` -> `UISystem` -> `LuaEngine` -> `Scene::updateWorldTransforms()` -> `AudioEngine`.
- `Scene::updateWorldTransforms()` maintains a reusable flat `transformVisitState_` table indexed by `Entity::index` (zero per-frame heap/hash allocations) and computes `WorldTransform2DComponent` (`position`, `rotationDeg`, `scale`, `activeInHierarchy`) across all alive entities, including transform-less hierarchy nodes.

## Unified Pure-2D RenderPipeline2D (Zero Depth Buffer)

Shared identically by `verya_runtime`, `verya_editor`, and `verya_bench`:

1. **Parallax & Background Pass**: Renders `ParallaxLayer` backgrounds with per-layer scroll factor, repeat mode, and `WorldTransform2D` active/offset state.
2. **Tilemap, Particle & Sprite MRT G-Buffer Pass**:
   - Collects visible `ChunkStreamer` chunks, sprites (resolved via `AssetManager` respecting `.meta` import settings), `PseudoHeight`-elevated sprites, 9-slice sprites, ground shadows, and CPU particles.
   - Stably sorts by 64-bit `SortKey` (`layer:16 | depth:16 | ySort:32`) and frustum-culls offscreen items.
   - Batches by `(albedoTexture, normalTexture, blendMode)` into `AlbedoRT` (RGBA16F) and `NormalRT` (RGBA8) with **zero depth attachment**.
3. **2D Shadow Mask Pass**: Projects transformed (`WorldTransform2D` position/rotation/scale) `ShadowOccluder2D` polygons away from frustum-culled light sources into `ShadowMaskRT` (**`R8_UNORM`**).
4. **2D Lighting Composite Pass**: Fullscreen pass evaluating ambient color, optional `LightingEnvironment::lightmap`, and directional/point/spot lights against `NormalRT` and `ShadowMaskRT` into `LitSceneRT` (RGBA16F).
5. **Post-Process Pass**: Tone mapping, color grading, vignette, screen shake, glitch/underwater filters -> `FinalRT` (RGBA8).
6. **World-Space `Text2DComponent` Pass**: Frustum-culled, layer/Y-sorted SDF labels using reusable scratch buffers and in-place `R8_UNORM` glyph atlas updates.
7. **Overlay Pass**: Screen-space `UISystem` HUD (`activeInHierarchy` aware) in Runtime, or `ImGui` viewport texture composition in Editor.
- Viewport/swapchain resizes invoke `RenderPipeline2D::invalidateTargets()` across all 5 pass classes before recreating targets, preventing stale NVRHI descriptor/pipeline bindings.

## `.vpak` Archive Binary Layout & Security

- `VFS::exists`/`readBytes` reject `..` path-traversal segments, drive prefixes, and mount-root escapes cleanly.
- `PakArchive::open` validates file size bounds, `tocOffset`, entry `count`, `pathLen`, and `dataOffset + compressedSize` before allocating or seeking.

| Offset | Field | Description |
|--------|-------|-------------|
| 0 | `magic[4]` | `"VPAK"` |
| 4 | `version` | `uint32_t` = `1` |
| 8 | `entryCount` | `uint32_t` |
| 12 | `tocOffset` | `uint64_t` offset to TOC |
| 20 | `flags` | `uint32_t` |
| ... | Payload Blocks | Raw or miniz-deflated asset bytes |
| `tocOffset` | TOC Entries | `[uuid(16B), pathLen, path, offset, rawSize, compressedSize, crc32, isCompressed]` |
