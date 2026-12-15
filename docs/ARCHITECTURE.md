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
              | verya_editor_core|  (CommandBus, CliRunner, EditorLuaAPI, ProjectManager)
              +--------+--------+
                       |
                       v
+-----------------+    |
|  verya_runtime  +----+--->  +------------+
| (Standalone Exe)|           | verya_core |  (Static Library)
+-----------------+           +------------+
                                 |  Core, Math, Platform, RHI (NVRHI/Vulkan),
                                 |  ECS, Assets/VFS/Pak, Graphics2D, Physics (Box2D),
                                 |  Lua 5.4 Scripting, Audio (miniaudio), UI, Exporter
```

## Pure 2D Render Graph (Zero Depth Buffer)

1. **Parallax & Background Pass**: Renders `ParallaxLayer` backgrounds with per-layer scroll factor and repeat mode.
2. **Tilemap & Sprite MRT G-Buffer Pass**:
   - Collects active visible chunks (`ChunkStreamer`), sprites, `PseudoHeight`-offset sprites, 9-slice sprites, ground shadow decals, and CPU particles.
   - Sorts stably by 64-bit `SortKey` (`layer:16 | depth:16 | ySort:32`).
   - Batches by `(albedoTexture, normalTexture, blendMode)` into `AlbedoRT` (RGBA16F) and `NormalRT` (RGBA8) with **no depth attachment**.
3. **2D Shadow Mask Pass**: Projects `ShadowOccluder2D` segments away from active light sources into `ShadowMaskRT` (R8).
4. **2D Lighting Composite Pass**: Fullscreen pass evaluating ambient color, optional lightmap, directional/point/spot lights against `NormalRT` and `ShadowMaskRT` into `LitSceneRT` (RGBA16F).
5. **Post-Process Pass**: Tone mapping, color grading, vignette, screen shake, glitch/underwater filters -> `PostFXRT` (RGBA8).
6. **Screen-Space UI & SDF/Bitmap CJK Text Pass**: Renders `UICanvas` widgets and `TextRenderer` into `PostFXRT` / Swapchain.
7. **Editor Overlay (Editor Only)**: Renders `DebugDraw2D` gizmos and Dear ImGui docking panels over swapchain.

## `.vpak` Archive Binary Layout

| Offset | Field | Description |
|--------|-------|-------------|
| 0 | `magic[4]` | `"VPAK"` |
| 4 | `version` | `uint32_t` = `1` |
| 8 | `entryCount` | `uint32_t` |
| 12 | `tocOffset` | `uint64_t` offset to TOC |
| 20 | `flags` | `uint32_t` |
| ... | Payload Blocks | Raw or miniz-deflated asset bytes |
| `tocOffset` | TOC Entries | `[uuid(16B), pathLen, path, offset, rawSize, compressedSize, crc32, isCompressed]` |
