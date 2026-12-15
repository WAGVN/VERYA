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
