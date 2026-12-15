# Verya Performance Baseline (`verya_bench`)

All measurements captured from **Release** (`verya_bench.exe --scenario all --frames 60 --width 1280 --height 720`) after GPU warmup on reference Windows hardware.

## Reference Hardware
- **GPU**: NVIDIA GeForce RTX 4060 Laptop GPU (Vulkan 1.x via NVRHI)
- **Viewport**: `1280x720` (headless offscreen, `enableValidation = false`)
- **Frames per scenario**: `60` (plus warmup frames)

## M8.1 Results (Zero-Alloc WorldTransform Scratch Array, Shared `AssetManager`, Reusable Text Scratch)

| Scenario | Workload | Avg (ms) | P50 (ms) | P95 (ms) | P99 (ms) | FPS | Draw Calls | Notes |
|---|---|---:|---:|---:|---:|---:|---:|---|
| `ecs10k` | 10,000 entities hierarchy `updateWorldTransforms()` + `each<Transform2D, Sprite>` | 0.251 | 0.240 | 0.278 | 0.288 | 3985.5 | 0 | **4.5x speedup** vs M8.0 (`1.135 -> 0.251 ms`) via reusable `transformVisitState_` vector |
| `sprites10k` | 10,000 sprites submitted + frustum culling + 1x GPU flush/waitIdle | 0.989 | 0.976 | 1.078 | 1.097 | 1011.0 | 1 | `submittedSprites = 9300`, `culledSprites = 700` |
| `lighting2d` | 1,500 sprites + 16 point lights through full `RenderPipeline2D` | 0.484 | 0.479 | 0.520 | 0.575 | 2064.8 | 1 | `R8_UNORM` shadow mask + frustum-culled lights |
| `text_sdf` | 200 outlined world-space SDF labels (`Text2DComponent`, CJK + ASCII) | 1.901 | 1.874 | 2.006 | 2.142 | 526.0 | 1 | Reused `worldTextScratch_` + `R8_UNORM` in-place glyph atlas |

## M8.0 Baseline (Initial `verya_bench`)

| Scenario | Workload | Avg (ms) | P50 (ms) | P95 (ms) | P99 (ms) | FPS | Draw Calls | Notes |
|---|---|---:|---:|---:|---:|---:|---:|---|
| `ecs10k` | 10,000 entities hierarchy `updateWorldTransforms()` + `each<Transform2D, Sprite>` | 1.135 | 1.095 | 1.366 | 1.709 | 881.4 | 0 | Prior `unordered_map` allocation inside `updateWorldTransforms` |
| `sprites10k` | 10,000 sprites submitted + frustum culling + 1x GPU flush/waitIdle | 1.359 | 1.253 | 1.906 | 2.299 | 735.6 | 1 | `submittedSprites = 9300`, `culledSprites = 700` |
| `lighting2d` | 1,500 sprites + 16 point lights through full `RenderPipeline2D` | 0.709 | 0.613 | 1.496 | 1.573 | 1410.8 | 1 | `R8_UNORM` shadow mask + frustum-culled lights |
| `text_sdf` | 200 outlined world-space SDF labels (`Text2DComponent`, CJK + ASCII) | 2.487 | 2.280 | 3.352 | 3.416 | 402.1 | 1 | `R8_UNORM` in-place glyph atlas |
