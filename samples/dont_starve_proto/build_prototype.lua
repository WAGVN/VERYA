-- Don't Starve-style 2.5D Survival Prototype Builder
-- Runs purely headless via `verya_cli script <emptyProjectDir> build_prototype.lua`

local projDir = editor.projectDir()
if not projDir or projDir == "" then
	projDir = "ds_proto_project"
	assert(editor.projectNew(projDir, "DontStarveProto"))
end

-- 1. Generate stylized pixel-art textures, normal maps, and WAV sound effects
assert(editor.generatePng("assets/player.png", 48, 64, 220, 200, 175, 255, "survivor"))
assert(editor.generateNormalMapPng("assets/player_n.png", 48, 64))
assert(editor.generatePng("assets/pine_tree.png", 64, 96, 38, 108, 52, 255, "pine_tree"))
assert(editor.generateNormalMapPng("assets/pine_tree_n.png", 64, 96))
assert(editor.generatePng("assets/berry_bush.png", 48, 48, 44, 132, 56, 255, "berry_bush"))
assert(editor.generatePng("assets/boulder.png", 48, 40, 132, 138, 148, 255, "boulder"))
assert(editor.generatePng("assets/campfire.png", 48, 48, 220, 120, 35, 255, "campfire"))
assert(editor.generateNormalMapPng("assets/campfire_n.png", 48, 48))
assert(editor.generatePng("assets/dropped_berry.png", 24, 24, 216, 38, 64, 255, "berry_item"))
assert(editor.generatePng("assets/tiles.png", 128, 64, 68, 122, 62, 255, "grass_tiles"))
assert(editor.generatePng("assets/clouds.png", 256, 128, 235, 242, 255, 55, "cloud_wisp"))
assert(editor.generatePng("assets/ui_panel.png", 48, 48, 22, 26, 34, 228, "ui_card"))
assert(editor.generatePng("assets/ui_button.png", 48, 36, 38, 46, 60, 235, "ui_button"))

assert(editor.generateWav("assets/chop.wav", 210.0, 0.14))
assert(editor.generateWav("assets/harvest.wav", 520.0, 0.12))
assert(editor.generateWav("assets/eat.wav", 380.0, 0.16))
assert(editor.generateWav("assets/crackle.wav", 140.0, 0.25))
assert(editor.generateWav("assets/night_wind.wav", 110.0, 0.40))

-- 2. Generate Tiled JSON world map (16x16 top-down survival clearing)
editor.writeTextFile("assets/clearing.tmj", [[{
  "orientation": "orthogonal",
  "width": 16,
  "height": 16,
  "tilewidth": 64,
  "tileheight": 64,
  "tilesets": [{"firstgid": 1, "name": "meadow", "tilewidth": 64, "tileheight": 64, "tilecount": 2, "columns": 2, "image": "tiles.png", "imagewidth": 128, "imageheight": 64}],
  "layers": [
    {"type": "tilelayer", "name": "Meadow", "width": 16, "height": 16, "data": [
      1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
      1,2,1,1,1,1,2,1,1,1,2,1,1,1,1,1,
      1,1,1,2,1,1,1,1,1,1,1,1,2,1,1,1,
      1,1,1,1,1,2,1,1,2,1,1,1,1,1,1,1,
      1,1,2,1,1,1,1,1,1,1,1,2,1,1,1,1,
      1,1,1,1,1,1,2,1,1,1,1,1,1,2,1,1,
      1,2,1,1,1,1,1,1,1,2,1,1,1,1,1,1,
      1,1,1,1,2,1,1,1,1,1,1,1,1,1,2,1,
      1,1,1,1,1,1,1,2,1,1,1,2,1,1,1,1,
      1,1,2,1,1,1,1,1,1,1,1,1,1,1,1,1,
      1,1,1,1,1,2,1,1,1,2,1,1,2,1,1,1,
      1,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
      1,1,1,2,1,1,1,2,1,1,1,1,1,2,1,1,
      1,1,1,1,1,1,1,1,1,1,2,1,1,1,1,1,
      1,1,2,1,1,2,1,1,1,1,1,1,1,1,1,1,
      1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1
    ]}
  ]
}]])

-- 3. Author Survival Gameplay Script (pure Lua 5.4 via verya.* API)
editor.writeTextFile("scripts/survival_game.lua", [[
local state = {
	health = 100.0,
	hunger = 100.0,
	sanity = 100.0,
	wood = 0,
	berries = 2,
	dayTime = 0.15, -- [0..0.5 Day, 0.5..0.75 Dusk, 0.75..1.0 Night]
	dayCount = 1,
	campfireBuilt = false,
	campfireEntity = 0,
	flickerTime = 0.0,
	hud = {},
	lastHudKey = ""
}

local function cacheHUD()
	state.hud.lblHp = verya.entity.find("HUD_HealthLabel")
	state.hud.lblHu = verya.entity.find("HUD_HungerLabel")
	state.hud.lblSa = verya.entity.find("HUD_SanityLabel")
	state.hud.lblInv = verya.entity.find("HUD_InventoryLabel")
	state.hud.btnCraft = verya.entity.find("HUD_CraftBtn")
	state.hud.btnEat = verya.entity.find("HUD_EatBtn")
	state.hud.barHp = verya.entity.find("HUD_HealthBar")
	state.hud.barHu = verya.entity.find("HUD_HungerBar")
	state.hud.barSa = verya.entity.find("HUD_SanityBar")
end

local function updateHUD()
	local isZh = (verya.i18n.getLanguage() == "zh-CN")
	local phase = "Day"
	if state.dayTime >= 0.75 then
		phase = isZh and "夜晚" or "Night"
	elseif state.dayTime >= 0.50 then
		phase = isZh and "黄昏" or "Dusk"
	else
		phase = isZh and "白天" or "Day"
	end

	local hpInt = math.floor(state.health)
	local huInt = math.floor(state.hunger)
	local saInt = math.floor(state.sanity)
	local hudKey = string.format("%s|%s|%d|%d|%d|%d|%d|%d",
		isZh and "zh" or "en", phase, state.dayCount, hpInt, huInt, saInt, state.wood, state.berries)

	if state.hud.barHp ~= 0 then verya.ui.setProgress(state.hud.barHp, state.health / 100.0) end
	if state.hud.barHu ~= 0 then verya.ui.setProgress(state.hud.barHu, state.hunger / 100.0) end
	if state.hud.barSa ~= 0 then verya.ui.setProgress(state.hud.barSa, state.sanity / 100.0) end

	if hudKey == state.lastHudKey then return end
	state.lastHudKey = hudKey

	if state.hud.lblHp ~= 0 then
		verya.ui.setText(state.hud.lblHp, string.format("%s  %d / 100", isZh and "生命" or "Health", hpInt))
	end
	if state.hud.lblHu ~= 0 then
		verya.ui.setText(state.hud.lblHu, string.format("%s  %d / 100", isZh and "饥饿" or "Hunger", huInt))
	end
	if state.hud.lblSa ~= 0 then
		verya.ui.setText(state.hud.lblSa, string.format("%s  %d / 100", isZh and "理智" or "Sanity", saInt))
	end
	if state.hud.lblInv ~= 0 then
		verya.ui.setText(state.hud.lblInv, string.format("%s %d  |  %s: %d   %s: %d",
			phase, state.dayCount,
			isZh and "木材" or "Wood", state.wood,
			isZh and "浆果" or "Berries", state.berries))
	end
	if state.hud.btnCraft ~= 0 then
		verya.ui.setText(state.hud.btnCraft, isZh and "[C] 建造营火 (2木)" or "[C] Craft Campfire (2W)")
	end
	if state.hud.btnEat ~= 0 then
		verya.ui.setText(state.hud.btnEat, isZh and "[B] 食用浆果" or "[B] Eat Berry")
	end
end

local function craftCampfire()
	if state.wood >= 2 and not state.campfireBuilt then
		state.wood = state.wood - 2
		local px, py = verya.transform.getPosition(SELF_ENTITY)
		local cf = verya.entity.instantiatePrefab("prefabs/campfire.vprefab")
		if cf ~= 0 then
			verya.transform.setPosition(cf, px + 48.0, py)
			state.campfireBuilt = true
			state.campfireEntity = cf
			verya.particles.burst(cf, 12)
			verya.audio.playSfx2D("assets/crackle.wav", px + 48.0, py, 60.0, 600.0, 0.9)
		end
	end
end

local function eatBerry()
	if state.berries > 0 then
		state.berries = state.berries - 1
		state.hunger = math.min(100.0, state.hunger + 25.0)
		state.health = math.min(100.0, state.health + 5.0)
		verya.audio.playSfx("assets/eat.wav", "SFX", 0.9, 1.0)
	end
end

local function harvestNearest()
	local px, py = verya.transform.getPosition(SELF_ENTITY)
	local bestEnt = 0
	local bestDist = 140.0
	local bestKind = ""

	for _, tName in ipairs({"PineTree_1", "PineTree_2", "BerryBush_1", "BerryBush_2"}) do
		local e = verya.entity.find(tName)
		if e ~= 0 and verya.entity.isAlive(e) then
			local ex, ey = verya.transform.getPosition(e)
			local d = math.sqrt((ex - px) * (ex - px) + (ey - py) * (ey - py))
			if d < bestDist then
				bestDist = d
				bestEnt = e
				bestKind = tName
			end
		end
	end

	if bestEnt ~= 0 then
		local ex, ey = verya.transform.getPosition(bestEnt)
		if string.find(bestKind, "PineTree") then
			state.wood = state.wood + 2
			verya.audio.playSfx2D("assets/chop.wav", ex, ey, 60.0, 600.0, 1.0)
		else
			state.berries = state.berries + 2
			verya.audio.playSfx2D("assets/harvest.wav", ex, ey, 60.0, 600.0, 1.0)
		end
		local drop = verya.entity.instantiatePrefab("prefabs/dropped_berry.vprefab")
		if drop ~= 0 then
			verya.transform.setPosition(drop, ex + 16.0, ey - 10.0)
			verya.pseudoHeight.set(drop, 22.0, 180.0)
		end
		verya.postfx.addScreenShake(0.15)
	end
end

function onCreate()
	verya.i18n.setLanguage("en")
	verya.audio.playMusic("assets/night_wind.wav", true, 0.25, 0.3)
	cacheHUD()
	updateHUD()
end

function onUIEvent(elementName, action, eventType)
	if eventType ~= "click" then return end
	if action == "craft_campfire" then
		craftCampfire()
	elseif action == "eat_berry" then
		eatBerry()
	elseif action == "toggle_lang" then
		if verya.i18n.getLanguage() == "en" then
			verya.i18n.setLanguage("zh-CN")
		else
			verya.i18n.setLanguage("en")
		end
	end
	updateHUD()
end

function onUpdate(dt)
	-- Movement (WASD)
	local mx, my = 0.0, 0.0
	if verya.input.isKeyDown("W") then my = my + 1.0 end
	if verya.input.isKeyDown("S") then my = my - 1.0 end
	if verya.input.isKeyDown("A") then mx = mx - 1.0 end
	if verya.input.isKeyDown("D") then mx = mx + 1.0 end
	local speed = 180.0
	verya.physics.setVelocity(SELF_ENTITY, mx * speed, my * speed)
	if mx < 0 then
		verya.sprite.setFlip(SELF_ENTITY, true, false)
	elseif mx > 0 then
		verya.sprite.setFlip(SELF_ENTITY, false, false)
	end

	-- Camera follow player smoothly
	local px, py = verya.transform.getPosition(SELF_ENTITY)
	local cam = verya.entity.find("MainCamera")
	if cam ~= 0 then
		verya.camera.setPosition(cam, px, py)
	end

	-- Actions: E=Harvest, C=Craft Campfire, B=Eat Berry, N=Advance to Night, L=Toggle Lang
	if verya.input.isKeyPressed("E") then harvestNearest() end
	if verya.input.isKeyPressed("C") then craftCampfire() end
	if verya.input.isKeyPressed("B") then eatBerry() end
	if verya.input.isKeyPressed("N") then state.dayTime = 0.85 end
	if verya.input.isKeyPressed("L") then
		if verya.i18n.getLanguage() == "en" then
			verya.i18n.setLanguage("zh-CN")
		else
			verya.i18n.setLanguage("en")
		end
	end

	-- Survival stats & Day/Dusk/Night 2D lighting + sanity loop
	state.dayTime = state.dayTime + dt * 0.02
	if state.dayTime >= 1.0 then
		state.dayTime = state.dayTime - 1.0
		state.dayCount = state.dayCount + 1
	end

	state.hunger = math.max(0.0, state.hunger - dt * 1.5)
	if state.hunger <= 0.0 then
		state.health = math.max(0.0, state.health - dt * 4.0)
	end

	if state.dayTime < 0.50 then
		-- Day
		verya.light.setAmbient(0.95, 0.96, 1.0, 0.90)
		verya.postfx.setVignette(0.10, 0.0, 0.0, 0.0)
		verya.postfx.setColorGrade(1.0, 1.0, 1.05, 0.05)
	elseif state.dayTime < 0.75 then
		-- Dusk
		verya.light.setAmbient(0.85, 0.55, 0.45, 0.55)
		verya.postfx.setVignette(0.28, 0.1, 0.02, 0.02)
		verya.postfx.setColorGrade(0.95, 1.05, 0.95, 0.25)
	else
		-- Night
		verya.light.setAmbient(0.18, 0.22, 0.38, 0.22)
		verya.postfx.setVignette(0.55, 0.0, 0.0, 0.05)
		verya.postfx.setColorGrade(0.9, 1.1, 0.8, -0.25)

		local nearFire = false
		if state.campfireBuilt and state.campfireEntity ~= 0 and verya.entity.isAlive(state.campfireEntity) then
			local fx, fy = verya.transform.getPosition(state.campfireEntity)
			local dist = math.sqrt((fx - px) * (fx - px) + (fy - py) * (fy - py))
			if dist < 240.0 then
				nearFire = true
			end
		end
		if nearFire then
			state.sanity = math.min(100.0, state.sanity + dt * 8.0)
		else
			state.sanity = math.max(0.0, state.sanity - dt * 6.0)
		end
	end

	-- Campfire flicker
	if state.campfireBuilt and state.campfireEntity ~= 0 then
		state.flickerTime = state.flickerTime + dt
		local pulse = 2.0 + math.sin(state.flickerTime * 11.0) * 0.35
		verya.light.setIntensity(state.campfireEntity, pulse)
	end

	updateHUD()
end
]])

assert(editor.assetScan() >= 10)

-- 4. Build Prefabs via CommandBus
editor.sceneNew("PrefabBuilder")

local pPine = editor.entityCreate("PineTree")
editor.componentSet(pPine, "Sprite", '{"texture":{"pathHint":"assets/pine_tree.png"},"normalMap":{"pathHint":"assets/pine_tree_n.png"},"size":[64,96],"pivot":[0.5,0.15],"layer":0}')
editor.componentSet(pPine, "ShadowCaster2D", '{"type":0,"baseSize":[48,16]}')
editor.componentSet(pPine, "RigidBody2D", '{"bodyType":0}')
editor.componentSet(pPine, "Collider2D", '{"shape":1,"radius":18}')
assert(editor.prefabSave(pPine, "prefabs/pine_tree.vprefab"))

local pBush = editor.entityCreate("BerryBush")
editor.componentSet(pBush, "Sprite", '{"texture":{"pathHint":"assets/berry_bush.png"},"size":[48,48],"pivot":[0.5,0.2],"layer":0}')
editor.componentSet(pBush, "ShadowCaster2D", '{"type":0,"baseSize":[38,14]}')
assert(editor.prefabSave(pBush, "prefabs/berry_bush.vprefab"))

local pDrop = editor.entityCreate("DroppedBerry")
editor.componentSet(pDrop, "Sprite", '{"texture":{"pathHint":"assets/dropped_berry.png"},"size":[24,24],"layer":1}')
editor.componentSet(pDrop, "PseudoHeight", '{"zOffset":12.0,"zVelocity":120.0,"gravityZ":-600.0,"bounceRestitution":0.4}')
editor.componentSet(pDrop, "ShadowCaster2D", '{"type":0,"baseSize":[18,8]}')
assert(editor.prefabSave(pDrop, "prefabs/dropped_berry.vprefab"))

local pFire = editor.entityCreate("Campfire")
editor.componentSet(pFire, "Sprite", '{"texture":{"pathHint":"assets/campfire.png"},"normalMap":{"pathHint":"assets/campfire_n.png"},"size":[48,48],"layer":0}')
editor.componentSet(pFire, "Light2D", '{"type":0,"color":[1.0,0.62,0.2,1.0],"intensity":2.2,"radius":280.0,"castShadows":true}')
editor.componentSet(pFire, "ParticleEmitter", '{"seed":2026,"rate":30.0,"burstCount":8,"speedMin":30,"speedMax":75,"angleMinDeg":70,"angleMaxDeg":110,"sizeStart":12,"sizeEnd":3,"lit":true}')
editor.componentSet(pFire, "ShadowCaster2D", '{"type":0,"baseSize":[42,14]}')
editor.componentSet(pFire, "AudioSource2D", '{"audio":{"pathHint":"assets/crackle.wav"},"loop":true,"spatial2D":true}')
assert(editor.prefabSave(pFire, "prefabs/campfire.vprefab"))

-- 5. Assemble Main Survival Scene
editor.sceneNew("DontStarveClearing")
editor.setLighting(0.95, 0.96, 1.0, 0.90, false)
editor.setPostProcess(0.12, 1.0, 1.0, 1.05)

local cam = editor.entityCreate("MainCamera")
editor.componentSet(cam, "Camera2D", '{"primary":true,"zoom":1.0,"pixelPerfect":true}')
editor.componentSet(cam, "AudioListener2D", '{"active":true,"masterVolume":1.0}')

local clouds = editor.entityCreate("CloudParallax")
editor.componentSet(clouds, "Parallax", '{"texture":{"pathHint":"assets/clouds.png"},"scrollFactor":[0.3,0.2],"repeatX":true,"repeatY":true,"autoVelocity":[10.0,3.0],"size":[320,160],"tint":[1.0,1.0,1.0,0.20],"layer":20}')

local ground = editor.entityCreate("MeadowGround")
editor.componentSet(ground, "Transform2D", '{"position":[-512,512]}')
editor.componentSet(ground, "Tilemap", '{"tilemap":{"pathHint":"assets/clearing.tmj"},"chunkSize":8,"activeRadiusChunks":3,"sortLayer":-10}')

local player = editor.entityCreate("SurvivorPlayer")
editor.componentSet(player, "Transform2D", '{"position":[0,0]}')
editor.componentSet(player, "Sprite", '{"texture":{"pathHint":"assets/player.png"},"normalMap":{"pathHint":"assets/player_n.png"},"size":[48,64],"pivot":[0.5,0.15],"layer":0}')
editor.componentSet(player, "ShadowCaster2D", '{"type":0,"baseSize":[36,12]}')
editor.componentSet(player, "RigidBody2D", '{"bodyType":2,"fixedRotation":true,"linearDamping":6.0}')
editor.componentSet(player, "Collider2D", '{"shape":1,"radius":16}')
editor.componentSet(player, "Script", '{"script":{"pathHint":"scripts/survival_game.lua"},"enabled":true}')

-- Spawn trees, berry bushes, and boulders
local t1 = editor.prefabInstantiate("prefabs/pine_tree.vprefab")
editor.componentSet(t1, "Tag", '{"name":"PineTree_1"}')
editor.componentSet(t1, "Transform2D", '{"position":[70,20]}')

local t2 = editor.prefabInstantiate("prefabs/pine_tree.vprefab")
editor.componentSet(t2, "Tag", '{"name":"PineTree_2"}')
editor.componentSet(t2, "Transform2D", '{"position":[-140,80]}')

local b1 = editor.prefabInstantiate("prefabs/berry_bush.vprefab")
editor.componentSet(b1, "Tag", '{"name":"BerryBush_1"}')
editor.componentSet(b1, "Transform2D", '{"position":[-60,-50]}')

local b2 = editor.prefabInstantiate("prefabs/berry_bush.vprefab")
editor.componentSet(b2, "Tag", '{"name":"BerryBush_2"}')
editor.componentSet(b2, "Transform2D", '{"position":[130,-70]}')

local rock = editor.entityCreate("Boulder_1")
editor.componentSet(rock, "Transform2D", '{"position":[-180,-100]}')
editor.componentSet(rock, "Sprite", '{"texture":{"pathHint":"assets/boulder.png"},"size":[48,40],"layer":0}')
editor.componentSet(rock, "ShadowOccluder2D", '{"vertices":[[-20,-14],[20,-14],[20,14],[-20,14]],"enabled":true}')

-- Bilingual Survival HUD (clean top-left stats card, top-center world bar, bottom-center action bar)
local hud = editor.entityCreate("SurvivalHUD")
editor.componentSet(hud, "UICanvas", '{"referenceWidth":1280,"referenceHeight":720}')

local pStats = editor.entityCreate("HUD_StatsPanel", hud)
editor.componentSet(pStats, "UIElement", '{"widgetType":0,"position":[16,16],"size":[256,144],"texture":{"pathHint":"assets/ui_panel.png"},"nineSlice":{"left":8,"right":8,"top":8,"bottom":8}}')

local lblHp = editor.entityCreate("HUD_HealthLabel", hud)
editor.componentSet(lblHp, "UIElement", '{"widgetType":1,"position":[28,24],"size":[232,20],"text":"Health  100 / 100","fontSize":15}')
local barHp = editor.entityCreate("HUD_HealthBar", hud)
editor.componentSet(barHp, "UIElement", '{"widgetType":3,"position":[28,46],"size":[232,14],"fillColor":[0.86,0.25,0.28,1.0],"progress":1.0}')

local lblHu = editor.entityCreate("HUD_HungerLabel", hud)
editor.componentSet(lblHu, "UIElement", '{"widgetType":1,"position":[28,66],"size":[232,20],"text":"Hunger  100 / 100","fontSize":15}')
local barHu = editor.entityCreate("HUD_HungerBar", hud)
editor.componentSet(barHu, "UIElement", '{"widgetType":3,"position":[28,88],"size":[232,14],"fillColor":[0.92,0.68,0.20,1.0],"progress":1.0}')

local lblSa = editor.entityCreate("HUD_SanityLabel", hud)
editor.componentSet(lblSa, "UIElement", '{"widgetType":1,"position":[28,108],"size":[232,20],"text":"Sanity  100 / 100","fontSize":15}')
local barSa = editor.entityCreate("HUD_SanityBar", hud)
editor.componentSet(barSa, "UIElement", '{"widgetType":3,"position":[28,130],"size":[232,14],"fillColor":[0.34,0.66,0.96,1.0],"progress":1.0}')

local pTopBar = editor.entityCreate("HUD_TopBar", hud)
editor.componentSet(pTopBar, "UIElement", '{"widgetType":0,"position":[430,16],"size":[420,36],"texture":{"pathHint":"assets/ui_panel.png"},"nineSlice":{"left":8,"right":8,"top":8,"bottom":8}}')
local lblInv = editor.entityCreate("HUD_InventoryLabel", hud)
editor.componentSet(lblInv, "UIElement", '{"widgetType":1,"position":[442,20],"size":[396,28],"text":"Day 1  |  Wood: 0   Berries: 2","fontSize":16}')

local pActionBar = editor.entityCreate("HUD_ActionBar", hud)
editor.componentSet(pActionBar, "UIElement", '{"widgetType":0,"position":[270,654],"size":[740,50],"texture":{"pathHint":"assets/ui_panel.png"},"nineSlice":{"left":8,"right":8,"top":8,"bottom":8}}')

local btnCraft = editor.entityCreate("HUD_CraftBtn", hud)
editor.componentSet(btnCraft, "UIElement", '{"widgetType":2,"position":[284,661],"size":[216,36],"text":"[C] Craft Campfire (2W)","onClickAction":"craft_campfire","fontSize":14,"texture":{"pathHint":"assets/ui_button.png"},"nineSlice":{"left":6,"right":6,"top":6,"bottom":6}}')

local btnEat = editor.entityCreate("HUD_EatBtn", hud)
editor.componentSet(btnEat, "UIElement", '{"widgetType":2,"position":[510,661],"size":[156,36],"text":"[B] Eat Berry","onClickAction":"eat_berry","fontSize":14,"texture":{"pathHint":"assets/ui_button.png"},"nineSlice":{"left":6,"right":6,"top":6,"bottom":6}}')

local btnLang = editor.entityCreate("HUD_LangBtn", hud)
editor.componentSet(btnLang, "UIElement", '{"widgetType":2,"position":[676,661],"size":[138,36],"text":"EN / 中文 [L]","onClickAction":"toggle_lang","fontSize":14,"texture":{"pathHint":"assets/ui_button.png"},"nineSlice":{"left":6,"right":6,"top":6,"bottom":6}}')

local lblControls = editor.entityCreate("HUD_ControlsHint", hud)
editor.componentSet(lblControls, "UIElement", '{"widgetType":1,"position":[824,665],"size":[178,28],"text":"[WASD] Move  [E] Harvest","fontSize":13}')

assert(editor.sceneSave("scenes/main.vscene"))
assert(editor.assetScan() >= 15)

-- 6. Export standalone executable + game.vpak
local exportDir = os.getenv("VERYA_DS_EXPORT_DIR")
if not exportDir or exportDir == "" then
	exportDir = projDir .. "/dist"
end
local ok, exePath = editor.exportGame(exportDir, "DontStarveProto")
assert(ok, "Failed to export DontStarveProto")
print("DontStarveProto exported cleanly to: " .. exePath)
