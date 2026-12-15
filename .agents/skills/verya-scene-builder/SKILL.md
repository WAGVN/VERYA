---
name: verya-scene-builder
description: Workflow for AI agents to build, edit, test, and export complete 2D games in Verya purely from the CLI (`verya_cli`) and Lua editor automation without manual GUI interaction.
---

# Verya Scene & Game Builder Skill

Use this skill when creating a new game project, assembling scenes/prefabs, importing assets, or exporting a standalone build using Verya's headless CLI and scripting interface.

## 1. CLI & Automation Entrypoints

- `verya_cli.exe` provides full non-interactive access to `editor_core`:
  - `verya_cli project new <dir> --name <Title>`
  - `verya_cli asset scan <projectDir>` (creates `.meta` UUID sidecars for all discovered textures, audio, tilemaps, scripts, fonts)
  - `verya_cli scene new <projectDir> <scenePath>`
  - `verya_cli entity create <projectDir> <scenePath> --name <Name> [--parent <Id>]`
  - `verya_cli component add <projectDir> <scenePath> --entity <IdOrName> --type <ComponentType> [--json '<fields>']`
  - `verya_cli component set <projectDir> <scenePath> --entity <IdOrName> --type <ComponentType> --json '<fields>'`
  - `verya_cli prefab save <projectDir> <scenePath> --entity <IdOrName> --out <prefabPath>`
  - `verya_cli script <projectDir> <automation.lua>` (runs a full Lua editor automation script with `editor.*` API)
  - `verya_cli batch <projectDir> <commands.json>`
  - `verya_cli export <projectDir> --out <distDir> [--name <ExeName>]`

## 2. Asset & Reference Discipline

- Always run `asset scan` after placing raw assets (`png`, `wav`, `ogg`, `tmj`, `tmx`, `lua`, `ttf`, `fnt`) inside `<project>/assets/`.
- Reference assets in scenes, prefabs, and Lua scripts by their `.meta` UUID or virtual path (`assets/...`) so asset moves/renames remain intact.
- For 2D lighting, pair diffuse sprites (`foo.png`) with optional tangent-space normal maps (`foo_n.png`). Sprites without normal maps default to flat `(0.5, 0.5, 1.0)` normals.

## 3. Verification Loop

1. Build & assemble the project via `verya_cli` / Lua automation.
2. Export via `verya_cli export`.
3. Smoke-test the exported runtime executable (`<ExeName>.exe --smoke-frames 60 --screenshot out.png`) and inspect logs for zero Lua errors or missing-asset warnings.
