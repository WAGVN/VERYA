-- Comprehensive Feature Showcase builder executed via editor_core / verya_cli
-- Exercises every Verya component, 2.5D lighting/shadows, physics, audio, UI, and full Lua API

local outProj = editor.projectDir()
if not outProj or outProj == "" then
	outProj = "feature_showcase_project"
	assert(editor.projectNew(outProj, "VeryaFeatureShowcase"))
end

-- 1. Generate textures, normal maps, and audio assets
assert(editor.generatePng("assets/hero.png", 64, 64, 80, 180, 255, 255, "frame"))
assert(editor.generateNormalMapPng("assets/hero_n.png", 64, 64))
assert(editor.generatePng("assets/panel_9slice.png", 48, 48, 40, 50, 75, 230, "frame"))
assert(editor.generatePng("assets/tiles.png", 64, 32, 60, 140, 70, 255, "checker"))
assert(editor.generatePng("assets/clouds.png", 256, 128, 180, 210, 240, 120, "circle"))
assert(editor.generateWav("assets/step.wav", 330.0, 0.15))
assert(editor.generateWav("assets/ambience.wav", 180.0, 0.30))

-- 2. Write a Tiled JSON tilemap
editor.writeTextFile("assets/world.tmj", [[{
  "orientation": "orthogonal",
  "width": 8,
  "height": 8,
  "tilewidth": 32,
  "tileheight": 32,
  "tilesets": [{"firstgid": 1, "name": "tiles", "tilewidth": 32, "tileheight": 32, "tilecount": 2, "columns": 2, "image": "tiles.png", "imagewidth": 64, "imageheight": 32}],
  "layers": [
    {"type": "tilelayer", "name": "Ground", "width": 8, "height": 8, "data": [1,1,1,1,1,1,1,1, 1,2,2,1,1,2,2,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,2,1,1,1,1,2,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1]},
    {"type": "objectgroup", "name": "Collisions", "objects": [{"id": 1, "name": "Wall", "type": "Collider", "x": 128, "y": 64, "width": 32, "height": 32}]}
  ]
}]])

-- 3. Write comprehensive gameplay Lua script exercising full verya.* API
editor.writeTextFile("scripts/showcase_controller.lua", [[
local frame = 0
function onCreate()
	verya.log.info("ShowcaseController started on scene: " .. verya.scene.getName())
	verya.i18n.setLanguage("zh-CN")
	local lang = verya.i18n.getLanguage()
	verya.log.info("Language switched to: " .. lang)

	verya.pseudoHeight.set(SELF_ENTITY, 30.0, 120.0)
	verya.sprite.setTint(SELF_ENTITY, 0.9, 1.0, 1.0, 1.0)
	verya.sprite.setFlip(SELF_ENTITY, false, false)
	verya.animator.play(SELF_ENTITY, "idle", true)

	verya.audio.setBusVolume("SFX", 0.8)
	verya.audio.playSfx2D("assets/step.wav", 20.0, 0.0, 80.0, 800.0, 0.9)
	verya.audio.playSfx("assets/missing_graceful.wav", "SFX", 1.0, 1.0)
	verya.audio.playMusic("assets/ambience.wav", true, 0.4, 0.1)

	verya.postfx.setColorGrade(1.05, 1.05, 1.1, 0.05)
	verya.postfx.setVignette(0.25, 0.0, 0.0, 0.0)
	verya.postfx.addScreenShake(0.2)

	local hud = verya.entity.find("HUD_Label")
	if hud ~= 0 then
		verya.ui.setText(hud, "Verya 全特性展示 Showcase")
	end
	local bar = verya.entity.find("HUD_Bar")
	if bar ~= 0 then
		verya.ui.setProgress(bar, 0.85)
	end
end

function onUpdate(dt)
	frame = frame + 1
	verya.physics.setVelocity(SELF_ENTITY, 40.0, 0.0)
	local vx, vy = verya.physics.getVelocity(SELF_ENTITY)
	local hit, ent, hx, hy = verya.physics.raycast(-200, 0, 200, 0)
	local fire = verya.entity.find("Campfire")
	if fire ~= 0 and frame == 2 then
		verya.particles.burst(fire, 8)
		verya.light.setIntensity(fire, 2.2)
	end
end
]])

-- Isolated faulty script to prove engine error isolation
editor.writeTextFile("scripts/faulty_isolated.lua", [[
function onUpdate(dt)
	local broken = nil
	return broken.missingField + 1
end
]])

assert(editor.assetScan() >= 6)

-- 4. Build Showcase Scene via CommandBus
editor.sceneNew("FeatureShowcase")
editor.setLighting(0.35, 0.40, 0.55, 0.75, false)
editor.setPostProcess(0.25, 1.0, 1.05, 1.05)

local cam = editor.entityCreate("MainCamera")
editor.componentSet(cam, "Camera2D", '{"primary":true,"zoom":1.0,"pixelPerfect":true}')
editor.componentSet(cam, "AudioListener2D", '{"active":true,"masterVolume":1.0}')

local bg = editor.entityCreate("ParallaxClouds")
editor.componentSet(bg, "Parallax", '{"texture":{"pathHint":"assets/clouds.png"},"scrollFactor":[0.3,0.1],"repeatX":true,"size":[256,128],"layer":-50}')

local mapEnt = editor.entityCreate("WorldMap")
editor.componentSet(mapEnt, "Tilemap", '{"tilemap":{"pathHint":"assets/world.tmj"},"chunkSize":16,"activeRadiusChunks":2,"sortLayer":-10}')

local hero = editor.entityCreate("ShowcaseHero")
editor.componentSet(hero, "Transform2D", '{"position":[-40,0]}')
editor.componentSet(hero, "PseudoHeight", '{"zOffset":10.0,"gravityZ":-400.0,"bounceRestitution":0.4}')
editor.componentSet(hero, "Sprite", '{"texture":{"pathHint":"assets/hero.png"},"normalMap":{"pathHint":"assets/hero_n.png"},"size":[64,64],"layer":0}')
editor.componentSet(hero, "Animator", '{"currentClip":"idle","playing":true}')
editor.componentSet(hero, "ShadowCaster2D", '{"type":0,"baseSize":[42,14]}')
editor.componentSet(hero, "RigidBody2D", '{"bodyType":2,"linearDamping":0.0}')
editor.componentSet(hero, "Collider2D", '{"shape":0,"halfExtents":[20,20]}')
editor.componentSet(hero, "AudioSource2D", '{"audio":{"pathHint":"assets/step.wav"},"spatial2D":true}')
editor.componentSet(hero, "Script", '{"script":{"pathHint":"scripts/showcase_controller.lua"},"enabled":true}')

local fire = editor.entityCreate("Campfire")
editor.componentSet(fire, "Transform2D", '{"position":[64,0]}')
editor.componentSet(fire, "Light2D", '{"type":0,"color":[1.0,0.65,0.2,1.0],"intensity":2.0,"radius":260.0,"castShadows":true}')
editor.componentSet(fire, "ParticleEmitter", '{"seed":999,"rate":25.0,"burstCount":5,"lit":true}')
editor.componentSet(fire, "ShadowOccluder2D", '{"vertices":[[-8,-8],[8,-8],[8,8],[-8,8]],"enabled":true}')

local sensor = editor.entityCreate("TriggerZone")
editor.componentSet(sensor, "Transform2D", '{"position":[120,0]}')
editor.componentSet(sensor, "RigidBody2D", '{"bodyType":0}')
editor.componentSet(sensor, "Collider2D", '{"shape":0,"halfExtents":[24,48],"isSensor":true}')

local labelEnt = editor.entityCreate("WorldSignCJK")
editor.componentSet(labelEnt, "Transform2D", '{"position":[0,80]}')
editor.componentSet(labelEnt, "Text2D", '{"text":"Verya 2D 引擎特性展示","fontSize":24,"isSDF":true}')

local canvas = editor.entityCreate("HUD_Canvas")
editor.componentSet(canvas, "UICanvas", '{"referenceWidth":1280,"referenceHeight":720}')
local panel = editor.entityCreate("HUD_Panel", canvas)
editor.componentSet(panel, "UIElement", '{"widgetType":0,"position":[16,16],"size":[260,80],"texture":{"pathHint":"assets/panel_9slice.png"},"nineSlice":{"left":8,"right":8,"top":8,"bottom":8}}')
local hudLbl = editor.entityCreate("HUD_Label", canvas)
editor.componentSet(hudLbl, "UIElement", '{"widgetType":1,"position":[28,24],"size":[220,28],"text":"Loading...","fontSize":20}')
local hudBar = editor.entityCreate("HUD_Bar", canvas)
editor.componentSet(hudBar, "UIElement", '{"widgetType":3,"position":[28,58],"size":[220,20],"progress":1.0}')

local faulty = editor.entityCreate("FaultyTestEntity")
editor.componentSet(faulty, "Script", '{"script":{"pathHint":"scripts/faulty_isolated.lua"},"enabled":true}')

assert(editor.sceneSave("scenes/main.vscene"))
