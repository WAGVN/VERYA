#include <verya/ecs/SceneSerializer.h>
#include <verya/core/Log.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace verya {

namespace {

nlohmann::json vec2ToJson(const Vec2 &v)
{
	return nlohmann::json::array({ v.x, v.y });
}

Vec2 jsonToVec2(const nlohmann::json &j, const Vec2 &def = Vec2(0.0f))
{
	if (j.is_array() && j.size() >= 2)
		return Vec2(j[0].get<float>(), j[1].get<float>());
	return def;
}

nlohmann::json colorToJson(const Color &c)
{
	return nlohmann::json::array({ c.r, c.g, c.b, c.a });
}

Color jsonToColor(const nlohmann::json &j, const Color &def = Color::white())
{
	if (j.is_array() && j.size() >= 4)
		return Color(j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j[3].get<float>());
	return def;
}

nlohmann::json rectfToJson(const Rectf &r)
{
	return nlohmann::json::array({ r.x, r.y, r.w, r.h });
}

Rectf jsonToRectf(const nlohmann::json &j, const Rectf &def = Rectf(0.0f, 0.0f, 1.0f, 1.0f))
{
	if (j.is_array() && j.size() >= 4)
		return Rectf(j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j[3].get<float>());
	return def;
}

nlohmann::json assetRefToJson(const AssetRef &ref)
{
	nlohmann::json j;
	j["uuid"] = ref.uuid.isValid() ? ref.uuid.toString() : "";
	j["pathHint"] = ref.pathHint;
	return j;
}

AssetRef jsonToAssetRef(const nlohmann::json &j)
{
	AssetRef ref;
	if (j.is_string())
	{
		ref.pathHint = j.get<std::string>();
		return ref;
	}
	if (j.is_object())
	{
		if (j.contains("uuid") && j["uuid"].is_string())
			ref.uuid = UUID::fromString(j["uuid"].get<std::string>());
		if (j.contains("pathHint") && j["pathHint"].is_string())
			ref.pathHint = j["pathHint"].get<std::string>();
	}
	return ref;
}

nlohmann::json nineSliceToJson(const NineSliceBorders &n)
{
	return nlohmann::json{
		{ "left",   n.left   },
		{ "right",  n.right  },
		{ "top",    n.top    },
		{ "bottom", n.bottom }
	};
}

NineSliceBorders jsonToNineSlice(const nlohmann::json &j, const NineSliceBorders &def = NineSliceBorders{})
{
	NineSliceBorders n = def;
	if (j.is_object())
	{
		n.left = j.value("left", def.left);
		n.right = j.value("right", def.right);
		n.top = j.value("top", def.top);
		n.bottom = j.value("bottom", def.bottom);
	}
	return n;
}

}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool SceneSerializer::serializeComponentByName(const Registry &registry, Entity entity, const std::string &typeName, nlohmann::json &outJson)
{
	if (!registry.isAlive(entity))
		return false;

	if (typeName == "Tag")
	{
		const auto *c = registry.tryGet<TagComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "uuid",   c->uuid.toString() },
			{ "name",   c->name            },
			{ "tag",    c->tag             },
			{ "active", c->active          }
		};
		return true;
	}
	if (typeName == "Transform2D")
	{
		const auto *c = registry.tryGet<Transform2DComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "position",    vec2ToJson(c->position) },
			{ "rotationDeg", c->rotationDeg          },
			{ "scale",       vec2ToJson(c->scale)    }
		};
		return true;
	}
	if (typeName == "PseudoHeight")
	{
		const auto *c = registry.tryGet<PseudoHeightComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "zOffset",           c->zOffset           },
			{ "zVelocity",         c->zVelocity         },
			{ "gravityZ",          c->gravityZ          },
			{ "heightScaleFactor", c->heightScaleFactor },
			{ "bounceRestitution", c->bounceRestitution },
			{ "grounded",          c->grounded          }
		};
		return true;
	}
	if (typeName == "Hierarchy")
	{
		const auto *c = registry.tryGet<HierarchyComponent>(entity);
		if (!c || !c->parentUuid.isValid())
			return false;
		outJson = {
			{ "parentUuid", c->parentUuid.toString() }
		};
		return true;
	}
	if (typeName == "Sprite")
	{
		const auto *c = registry.tryGet<SpriteComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "texture",      assetRefToJson(c->texture)    },
			{ "normalMap",    assetRefToJson(c->normalMap)  },
			{ "tint",         colorToJson(c->tint)          },
			{ "uvRect",       rectfToJson(c->uvRect)        },
			{ "size",         vec2ToJson(c->size)           },
			{ "pivot",        vec2ToJson(c->pivot)          },
			{ "flipX",        c->flipX                      },
			{ "flipY",        c->flipY                      },
			{ "layer",        c->layer                      },
			{ "depth",        c->depth                      },
			{ "ySortOffset",  c->ySortOffset                },
			{ "additive",     c->additive                   },
			{ "useNineSlice", c->useNineSlice               },
			{ "nineSlice",    nineSliceToJson(c->nineSlice) },
			{ "visible",      c->visible                    }
		};
		return true;
	}
	if (typeName == "Animator")
	{
		const auto *c = registry.tryGet<AnimatorComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "atlas",       assetRefToJson(c->atlas) },
			{ "currentClip", c->currentClip           },
			{ "frameIndex",  c->frameIndex            },
			{ "elapsed",     c->elapsed               },
			{ "speed",       c->speed                 },
			{ "playing",     c->playing               },
			{ "loop",        c->loop                  }
		};
		return true;
	}
	if (typeName == "Camera2D")
	{
		const auto *c = registry.tryGet<Camera2DComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "zoom",           c->zoom                            },
			{ "rotationDeg",    c->rotationDeg                     },
			{ "viewportWidth",  c->viewportWidth                   },
			{ "viewportHeight", c->viewportHeight                  },
			{ "pixelsPerUnit",  c->pixelsPerUnit                   },
			{ "pixelPerfect",   c->pixelPerfect                    },
			{ "orientation",    static_cast<uint8>(c->orientation) },
			{ "primary",        c->primary                         }
		};
		return true;
	}
	if (typeName == "Tilemap")
	{
		const auto *c = registry.tryGet<TilemapComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "tilemap",            assetRefToJson(c->tilemap) },
			{ "chunkSize",          c->chunkSize               },
			{ "activeRadiusChunks", c->activeRadiusChunks      },
			{ "sortLayer",          c->sortLayer               },
			{ "generateCollisions", c->generateCollisions      },
			{ "visible",            c->visible                 }
		};
		return true;
	}
	if (typeName == "Parallax")
	{
		const auto *c = registry.tryGet<ParallaxComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "texture",      assetRefToJson(c->texture)  },
			{ "scrollFactor", vec2ToJson(c->scrollFactor) },
			{ "repeatX",      c->repeatX                  },
			{ "repeatY",      c->repeatY                  },
			{ "offset",       vec2ToJson(c->offset)       },
			{ "autoVelocity", vec2ToJson(c->autoVelocity) },
			{ "size",         vec2ToJson(c->size)         },
			{ "tint",         colorToJson(c->tint)        },
			{ "layer",        c->layer                    },
			{ "depth",        c->depth                    },
			{ "visible",      c->visible                  }
		};
		return true;
	}
	if (typeName == "Light2D")
	{
		const auto *c = registry.tryGet<Light2DComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "type",         static_cast<uint8>(c->type) },
			{ "color",        colorToJson(c->color)       },
			{ "intensity",    c->intensity                },
			{ "radius",       c->radius                   },
			{ "lightZ",       c->lightZ                   },
			{ "direction",    vec2ToJson(c->direction)    },
			{ "innerConeDeg", c->innerConeDeg             },
			{ "outerConeDeg", c->outerConeDeg             },
			{ "castShadows",  c->castShadows              },
			{ "enabled",      c->enabled                  }
		};
		return true;
	}
	if (typeName == "ShadowCaster2D")
	{
		const auto *c = registry.tryGet<ShadowCaster2DComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "type",     static_cast<uint8>(c->type) },
			{ "baseSize", vec2ToJson(c->baseSize)     },
			{ "offset",   vec2ToJson(c->offset)       },
			{ "color",    colorToJson(c->color)       },
			{ "enabled",  c->enabled                  }
		};
		return true;
	}
	if (typeName == "ShadowOccluder2D")
	{
		const auto *c = registry.tryGet<ShadowOccluder2DComponent>(entity);
		if (!c)
			return false;
		nlohmann::json verts = nlohmann::json::array();
		for (const Vec2 &v : c->vertices)
			verts.push_back(vec2ToJson(v));
		outJson = {
			{ "vertices", verts      },
			{ "enabled",  c->enabled }
		};
		return true;
	}
	if (typeName == "Text2D")
	{
		const auto *c = registry.tryGet<Text2DComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "text",         c->text                      },
			{ "i18nKey",      c->i18nKey                   },
			{ "font",         assetRefToJson(c->font)      },
			{ "isSDF",        c->isSDF                     },
			{ "fontSize",     c->fontSize                  },
			{ "color",        colorToJson(c->color)        },
			{ "outlineColor", colorToJson(c->outlineColor) },
			{ "outlineWidth", c->outlineWidth              },
			{ "maxWidth",     c->maxWidth                  },
			{ "layer",        c->layer                     },
			{ "depth",        c->depth                     },
			{ "visible",      c->visible                   }
		};
		return true;
	}
	if (typeName == "ParticleEmitter")
	{
		const auto *c = registry.tryGet<ParticleEmitterComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "seed",         c->seed                    },
			{ "rate",         c->rate                    },
			{ "burstCount",   c->burstCount              },
			{ "maxParticles", c->maxParticles            },
			{ "lifetimeMin",  c->lifetimeMin             },
			{ "lifetimeMax",  c->lifetimeMax             },
			{ "speedMin",     c->speedMin                },
			{ "speedMax",     c->speedMax                },
			{ "angleMinDeg",  c->angleMinDeg             },
			{ "angleMaxDeg",  c->angleMaxDeg             },
			{ "gravity",      vec2ToJson(c->gravity)     },
			{ "drag",         c->drag                    },
			{ "sizeStart",    c->sizeStart               },
			{ "sizeEnd",      c->sizeEnd                 },
			{ "colorStart",   colorToJson(c->colorStart) },
			{ "colorEnd",     colorToJson(c->colorEnd)   },
			{ "texture",      assetRefToJson(c->texture) },
			{ "layer",        c->layer                   },
			{ "depth",        c->depth                   },
			{ "lit",          c->lit                     },
			{ "playing",      c->playing                 },
			{ "loop",         c->loop                    }
		};
		return true;
	}
	if (typeName == "RigidBody2D")
	{
		const auto *c = registry.tryGet<RigidBody2DComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "bodyType",       static_cast<uint8>(c->bodyType) },
			{ "fixedRotation",  c->fixedRotation                },
			{ "linearDamping",  c->linearDamping                },
			{ "angularDamping", c->angularDamping               },
			{ "gravityScale",   c->gravityScale                 },
			{ "bullet",         c->bullet                       }
		};
		return true;
	}
	if (typeName == "Collider2D")
	{
		const auto *c = registry.tryGet<Collider2DComponent>(entity);
		if (!c)
			return false;
		nlohmann::json verts = nlohmann::json::array();
		for (const Vec2 &v : c->vertices)
			verts.push_back(vec2ToJson(v));
		outJson = {
			{ "shape",        static_cast<uint8>(c->shape) },
			{ "halfExtents",  vec2ToJson(c->halfExtents)   },
			{ "radius",       c->radius                    },
			{ "offset",       vec2ToJson(c->offset)        },
			{ "vertices",     verts                        },
			{ "density",      c->density                   },
			{ "friction",     c->friction                  },
			{ "restitution",  c->restitution               },
			{ "isSensor",     c->isSensor                  },
			{ "categoryBits", c->categoryBits              },
			{ "maskBits",     c->maskBits                  }
		};
		return true;
	}
	if (typeName == "Script")
	{
		const auto *c = registry.tryGet<ScriptComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "script",         assetRefToJson(c->script) },
			{ "enabled",        c->enabled                },
			{ "propertiesJson", c->propertiesJson         }
		};
		return true;
	}
	if (typeName == "AudioSource2D")
	{
		const auto *c = registry.tryGet<AudioSource2DComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "audio",       assetRefToJson(c->audio) },
			{ "bus",         c->bus                   },
			{ "volume",      c->volume                },
			{ "pitch",       c->pitch                 },
			{ "loop",        c->loop                  },
			{ "playOnStart", c->playOnStart           },
			{ "spatial2D",   c->spatial2D             },
			{ "minDistance", c->minDistance           },
			{ "maxDistance", c->maxDistance           }
		};
		return true;
	}
	if (typeName == "AudioListener2D")
	{
		const auto *c = registry.tryGet<AudioListener2DComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "active",       c->active       },
			{ "masterVolume", c->masterVolume }
		};
		return true;
	}
	if (typeName == "UICanvas")
	{
		const auto *c = registry.tryGet<UICanvasComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "referenceWidth",  c->referenceWidth  },
			{ "referenceHeight", c->referenceHeight },
			{ "sortOrder",       c->sortOrder       },
			{ "visible",         c->visible         }
		};
		return true;
	}
	if (typeName == "UIElement")
	{
		const auto *c = registry.tryGet<UIElementComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "widgetType",    static_cast<uint8>(c->widgetType) },
			{ "anchorMin",     vec2ToJson(c->anchorMin)          },
			{ "anchorMax",     vec2ToJson(c->anchorMax)          },
			{ "position",      vec2ToJson(c->position)           },
			{ "size",          vec2ToJson(c->size)               },
			{ "text",          c->text                           },
			{ "i18nKey",       c->i18nKey                        },
			{ "font",          assetRefToJson(c->font)           },
			{ "texture",       assetRefToJson(c->texture)        },
			{ "tint",          colorToJson(c->tint)              },
			{ "hoverTint",     colorToJson(c->hoverTint)         },
			{ "pressedTint",   colorToJson(c->pressedTint)       },
			{ "fillColor",     colorToJson(c->fillColor)         },
			{ "progress",      c->progress                       },
			{ "fontSize",      c->fontSize                       },
			{ "nineSlice",     nineSliceToJson(c->nineSlice)     },
			{ "onClickAction", c->onClickAction                  },
			{ "visible",       c->visible                        },
			{ "interactive",   c->interactive                    }
		};
		return true;
	}
	if (typeName == "TimelinePlayer")
	{
		const auto *c = registry.tryGet<TimelinePlayerComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "clip",           assetRefToJson(c->clip) },
			{ "inlineClipJson", c->inlineClipJson       },
			{ "elapsed",        c->elapsed              },
			{ "speed",          c->speed                },
			{ "playing",        c->playing              },
			{ "loop",           c->loop                 }
		};
		return true;
	}
	if (typeName == "VideoPlayer")
	{
		const auto *c = registry.tryGet<VideoPlayerComponent>(entity);
		if (!c)
			return false;
		outJson = {
			{ "video",        assetRefToJson(c->video) },
			{ "playOnStart",  c->playOnStart           },
			{ "loop",         c->loop                  },
			{ "volume",       c->volume                },
			{ "muted",        c->muted                 },
			{ "playbackRate", c->playbackRate          },
			{ "fullscreen",   c->fullscreen            },
			{ "size",         vec2ToJson(c->size)      },
			{ "tint",         colorToJson(c->tint)     },
			{ "layer",        c->layer                 },
			{ "depth",        c->depth                 },
			{ "visible",      c->visible               }
		};
		return true;
	}

	return false;
}

bool SceneSerializer::deserializeComponentByName(Registry &registry, Entity entity, const std::string &typeName, const nlohmann::json &j)
{
	if (!registry.isAlive(entity) || !j.is_object())
		return false;

	if (typeName == "Tag")
	{
		auto &c = registry.has<TagComponent>(entity) ? registry.get<TagComponent>(entity) : registry.emplace<TagComponent>(entity);
		if (j.contains("uuid") && j["uuid"].is_string())
		{
			const UUID parsed = UUID::fromString(j["uuid"].get<std::string>());
			if (parsed.isValid())
				c.uuid = parsed;
		}
		c.name = j.value("name", c.name);
		c.tag = j.value("tag", c.tag);
		c.active = j.value("active", c.active);
		return true;
	}
	if (typeName == "Transform2D")
	{
		auto &c = registry.has<Transform2DComponent>(entity) ? registry.get<Transform2DComponent>(entity) : registry.emplace<Transform2DComponent>(entity);
		if (j.contains("position"))
			c.position = jsonToVec2(j["position"], c.position);
		c.rotationDeg = j.value("rotationDeg", c.rotationDeg);
		if (j.contains("scale"))
			c.scale = jsonToVec2(j["scale"], c.scale);
		return true;
	}
	if (typeName == "PseudoHeight")
	{
		auto &c = registry.has<PseudoHeightComponent>(entity) ? registry.get<PseudoHeightComponent>(entity) : registry.emplace<PseudoHeightComponent>(entity);
		c.zOffset = j.value("zOffset", c.zOffset);
		c.zVelocity = j.value("zVelocity", c.zVelocity);
		c.gravityZ = j.value("gravityZ", c.gravityZ);
		c.heightScaleFactor = j.value("heightScaleFactor", c.heightScaleFactor);
		c.bounceRestitution = j.value("bounceRestitution", c.bounceRestitution);
		c.grounded = j.value("grounded", c.grounded);
		return true;
	}
	if (typeName == "Hierarchy")
	{
		auto &c = registry.has<HierarchyComponent>(entity) ? registry.get<HierarchyComponent>(entity) : registry.emplace<HierarchyComponent>(entity);
		if (j.contains("parentUuid") && j["parentUuid"].is_string())
			c.parentUuid = UUID::fromString(j["parentUuid"].get<std::string>());
		return true;
	}
	if (typeName == "Sprite")
	{
		auto &c = registry.has<SpriteComponent>(entity) ? registry.get<SpriteComponent>(entity) : registry.emplace<SpriteComponent>(entity);
		if (j.contains("texture"))
			c.texture = jsonToAssetRef(j["texture"]);
		if (j.contains("normalMap"))
			c.normalMap = jsonToAssetRef(j["normalMap"]);
		if (j.contains("tint"))
			c.tint = jsonToColor(j["tint"], c.tint);
		if (j.contains("uvRect"))
			c.uvRect = jsonToRectf(j["uvRect"], c.uvRect);
		if (j.contains("size"))
			c.size = jsonToVec2(j["size"], c.size);
		if (j.contains("pivot"))
			c.pivot = jsonToVec2(j["pivot"], c.pivot);
		c.flipX = j.value("flipX", c.flipX);
		c.flipY = j.value("flipY", c.flipY);
		c.layer = j.value("layer", c.layer);
		c.depth = j.value("depth", c.depth);
		c.ySortOffset = j.value("ySortOffset", c.ySortOffset);
		c.additive = j.value("additive", c.additive);
		c.useNineSlice = j.value("useNineSlice", c.useNineSlice);
		if (j.contains("nineSlice"))
			c.nineSlice = jsonToNineSlice(j["nineSlice"], c.nineSlice);
		c.visible = j.value("visible", c.visible);
		return true;
	}
	if (typeName == "Animator")
	{
		auto &c = registry.has<AnimatorComponent>(entity) ? registry.get<AnimatorComponent>(entity) : registry.emplace<AnimatorComponent>(entity);
		if (j.contains("atlas"))
			c.atlas = jsonToAssetRef(j["atlas"]);
		c.currentClip = j.value("currentClip", c.currentClip);
		c.frameIndex = j.value("frameIndex", c.frameIndex);
		c.elapsed = j.value("elapsed", c.elapsed);
		c.speed = j.value("speed", c.speed);
		c.playing = j.value("playing", c.playing);
		c.loop = j.value("loop", c.loop);
		return true;
	}
	if (typeName == "Camera2D")
	{
		auto &c = registry.has<Camera2DComponent>(entity) ? registry.get<Camera2DComponent>(entity) : registry.emplace<Camera2DComponent>(entity);
		c.zoom = j.value("zoom", c.zoom);
		c.rotationDeg = j.value("rotationDeg", c.rotationDeg);
		c.viewportWidth = j.value("viewportWidth", c.viewportWidth);
		c.viewportHeight = j.value("viewportHeight", c.viewportHeight);
		c.pixelsPerUnit = j.value("pixelsPerUnit", c.pixelsPerUnit);
		c.pixelPerfect = j.value("pixelPerfect", c.pixelPerfect);
		if (j.contains("orientation"))
			c.orientation = static_cast<GridOrientation>(j["orientation"].get<uint8>());
		c.primary = j.value("primary", c.primary);
		return true;
	}
	if (typeName == "Tilemap")
	{
		auto &c = registry.has<TilemapComponent>(entity) ? registry.get<TilemapComponent>(entity) : registry.emplace<TilemapComponent>(entity);
		if (j.contains("tilemap"))
			c.tilemap = jsonToAssetRef(j["tilemap"]);
		c.chunkSize = j.value("chunkSize", c.chunkSize);
		c.activeRadiusChunks = j.value("activeRadiusChunks", c.activeRadiusChunks);
		c.sortLayer = j.value("sortLayer", c.sortLayer);
		c.generateCollisions = j.value("generateCollisions", c.generateCollisions);
		c.visible = j.value("visible", c.visible);
		return true;
	}
	if (typeName == "Parallax")
	{
		auto &c = registry.has<ParallaxComponent>(entity) ? registry.get<ParallaxComponent>(entity) : registry.emplace<ParallaxComponent>(entity);
		if (j.contains("texture"))
			c.texture = jsonToAssetRef(j["texture"]);
		if (j.contains("scrollFactor"))
			c.scrollFactor = jsonToVec2(j["scrollFactor"], c.scrollFactor);
		c.repeatX = j.value("repeatX", c.repeatX);
		c.repeatY = j.value("repeatY", c.repeatY);
		if (j.contains("offset"))
			c.offset = jsonToVec2(j["offset"], c.offset);
		if (j.contains("autoVelocity"))
			c.autoVelocity = jsonToVec2(j["autoVelocity"], c.autoVelocity);
		if (j.contains("size"))
			c.size = jsonToVec2(j["size"], c.size);
		if (j.contains("tint"))
			c.tint = jsonToColor(j["tint"], c.tint);
		c.layer = j.value("layer", c.layer);
		c.depth = j.value("depth", c.depth);
		c.visible = j.value("visible", c.visible);
		return true;
	}
	if (typeName == "Light2D")
	{
		auto &c = registry.has<Light2DComponent>(entity) ? registry.get<Light2DComponent>(entity) : registry.emplace<Light2DComponent>(entity);
		if (j.contains("type"))
			c.type = static_cast<Light2DType>(j["type"].get<uint8>());
		if (j.contains("color"))
			c.color = jsonToColor(j["color"], c.color);
		c.intensity = j.value("intensity", c.intensity);
		c.radius = j.value("radius", c.radius);
		c.lightZ = j.value("lightZ", c.lightZ);
		if (j.contains("direction"))
			c.direction = jsonToVec2(j["direction"], c.direction);
		c.innerConeDeg = j.value("innerConeDeg", c.innerConeDeg);
		c.outerConeDeg = j.value("outerConeDeg", c.outerConeDeg);
		c.castShadows = j.value("castShadows", c.castShadows);
		c.enabled = j.value("enabled", c.enabled);
		return true;
	}
	if (typeName == "ShadowCaster2D")
	{
		auto &c = registry.has<ShadowCaster2DComponent>(entity) ? registry.get<ShadowCaster2DComponent>(entity) : registry.emplace<ShadowCaster2DComponent>(entity);
		if (j.contains("type"))
			c.type = static_cast<ShadowCaster2DType>(j["type"].get<uint8>());
		if (j.contains("baseSize"))
			c.baseSize = jsonToVec2(j["baseSize"], c.baseSize);
		if (j.contains("offset"))
			c.offset = jsonToVec2(j["offset"], c.offset);
		if (j.contains("color"))
			c.color = jsonToColor(j["color"], c.color);
		c.enabled = j.value("enabled", c.enabled);
		return true;
	}
	if (typeName == "ShadowOccluder2D")
	{
		auto &c = registry.has<ShadowOccluder2DComponent>(entity) ? registry.get<ShadowOccluder2DComponent>(entity) : registry.emplace<ShadowOccluder2DComponent>(entity);
		if (j.contains("vertices") && j["vertices"].is_array())
		{
			c.vertices.clear();
			for (const auto &vj : j["vertices"])
				c.vertices.push_back(jsonToVec2(vj));
		}
		c.enabled = j.value("enabled", c.enabled);
		return true;
	}
	if (typeName == "Text2D")
	{
		auto &c = registry.has<Text2DComponent>(entity) ? registry.get<Text2DComponent>(entity) : registry.emplace<Text2DComponent>(entity);
		c.text = j.value("text", c.text);
		c.i18nKey = j.value("i18nKey", c.i18nKey);
		if (j.contains("font"))
			c.font = jsonToAssetRef(j["font"]);
		c.isSDF = j.value("isSDF", c.isSDF);
		c.fontSize = j.value("fontSize", c.fontSize);
		if (j.contains("color"))
			c.color = jsonToColor(j["color"], c.color);
		if (j.contains("outlineColor"))
			c.outlineColor = jsonToColor(j["outlineColor"], c.outlineColor);
		c.outlineWidth = j.value("outlineWidth", c.outlineWidth);
		c.maxWidth = j.value("maxWidth", c.maxWidth);
		c.layer = j.value("layer", c.layer);
		c.depth = j.value("depth", c.depth);
		c.visible = j.value("visible", c.visible);
		return true;
	}
	if (typeName == "ParticleEmitter")
	{
		auto &c = registry.has<ParticleEmitterComponent>(entity) ? registry.get<ParticleEmitterComponent>(entity) : registry.emplace<ParticleEmitterComponent>(entity);
		c.seed = j.value("seed", c.seed);
		c.rate = j.value("rate", c.rate);
		c.burstCount = j.value("burstCount", c.burstCount);
		c.maxParticles = j.value("maxParticles", c.maxParticles);
		c.lifetimeMin = j.value("lifetimeMin", c.lifetimeMin);
		c.lifetimeMax = j.value("lifetimeMax", c.lifetimeMax);
		c.speedMin = j.value("speedMin", c.speedMin);
		c.speedMax = j.value("speedMax", c.speedMax);
		c.angleMinDeg = j.value("angleMinDeg", c.angleMinDeg);
		c.angleMaxDeg = j.value("angleMaxDeg", c.angleMaxDeg);
		if (j.contains("gravity"))
			c.gravity = jsonToVec2(j["gravity"], c.gravity);
		c.drag = j.value("drag", c.drag);
		c.sizeStart = j.value("sizeStart", c.sizeStart);
		c.sizeEnd = j.value("sizeEnd", c.sizeEnd);
		if (j.contains("colorStart"))
			c.colorStart = jsonToColor(j["colorStart"], c.colorStart);
		if (j.contains("colorEnd"))
			c.colorEnd = jsonToColor(j["colorEnd"], c.colorEnd);
		if (j.contains("texture"))
			c.texture = jsonToAssetRef(j["texture"]);
		c.layer = j.value("layer", c.layer);
		c.depth = j.value("depth", c.depth);
		c.lit = j.value("lit", c.lit);
		c.playing = j.value("playing", c.playing);
		c.loop = j.value("loop", c.loop);
		return true;
	}
	if (typeName == "RigidBody2D")
	{
		auto &c = registry.has<RigidBody2DComponent>(entity) ? registry.get<RigidBody2DComponent>(entity) : registry.emplace<RigidBody2DComponent>(entity);
		if (j.contains("bodyType"))
			c.bodyType = static_cast<BodyType2D>(j["bodyType"].get<uint8>());
		c.fixedRotation = j.value("fixedRotation", c.fixedRotation);
		c.linearDamping = j.value("linearDamping", c.linearDamping);
		c.angularDamping = j.value("angularDamping", c.angularDamping);
		c.gravityScale = j.value("gravityScale", c.gravityScale);
		c.bullet = j.value("bullet", c.bullet);
		return true;
	}
	if (typeName == "Collider2D")
	{
		auto &c = registry.has<Collider2DComponent>(entity) ? registry.get<Collider2DComponent>(entity) : registry.emplace<Collider2DComponent>(entity);
		if (j.contains("shape"))
			c.shape = static_cast<ColliderShape2D>(j["shape"].get<uint8>());
		if (j.contains("halfExtents"))
			c.halfExtents = jsonToVec2(j["halfExtents"], c.halfExtents);
		c.radius = j.value("radius", c.radius);
		if (j.contains("offset"))
			c.offset = jsonToVec2(j["offset"], c.offset);
		if (j.contains("vertices") && j["vertices"].is_array())
		{
			c.vertices.clear();
			for (const auto &vj : j["vertices"])
				c.vertices.push_back(jsonToVec2(vj));
		}
		c.density = j.value("density", c.density);
		c.friction = j.value("friction", c.friction);
		c.restitution = j.value("restitution", c.restitution);
		c.isSensor = j.value("isSensor", c.isSensor);
		c.categoryBits = j.value("categoryBits", c.categoryBits);
		c.maskBits = j.value("maskBits", c.maskBits);
		return true;
	}
	if (typeName == "Script")
	{
		auto &c = registry.has<ScriptComponent>(entity) ? registry.get<ScriptComponent>(entity) : registry.emplace<ScriptComponent>(entity);
		if (j.contains("script"))
			c.script = jsonToAssetRef(j["script"]);
		c.enabled = j.value("enabled", c.enabled);
		c.propertiesJson = j.value("propertiesJson", c.propertiesJson);
		return true;
	}
	if (typeName == "AudioSource2D")
	{
		auto &c = registry.has<AudioSource2DComponent>(entity) ? registry.get<AudioSource2DComponent>(entity) : registry.emplace<AudioSource2DComponent>(entity);
		if (j.contains("audio"))
			c.audio = jsonToAssetRef(j["audio"]);
		c.bus = j.value("bus", c.bus);
		c.volume = j.value("volume", c.volume);
		c.pitch = j.value("pitch", c.pitch);
		c.loop = j.value("loop", c.loop);
		c.playOnStart = j.value("playOnStart", c.playOnStart);
		c.spatial2D = j.value("spatial2D", c.spatial2D);
		c.minDistance = j.value("minDistance", c.minDistance);
		c.maxDistance = j.value("maxDistance", c.maxDistance);
		return true;
	}
	if (typeName == "AudioListener2D")
	{
		auto &c = registry.has<AudioListener2DComponent>(entity) ? registry.get<AudioListener2DComponent>(entity) : registry.emplace<AudioListener2DComponent>(entity);
		c.active = j.value("active", c.active);
		c.masterVolume = j.value("masterVolume", c.masterVolume);
		return true;
	}
	if (typeName == "UICanvas")
	{
		auto &c = registry.has<UICanvasComponent>(entity) ? registry.get<UICanvasComponent>(entity) : registry.emplace<UICanvasComponent>(entity);
		c.referenceWidth = j.value("referenceWidth", c.referenceWidth);
		c.referenceHeight = j.value("referenceHeight", c.referenceHeight);
		c.sortOrder = j.value("sortOrder", c.sortOrder);
		c.visible = j.value("visible", c.visible);
		return true;
	}
	if (typeName == "UIElement")
	{
		auto &c = registry.has<UIElementComponent>(entity) ? registry.get<UIElementComponent>(entity) : registry.emplace<UIElementComponent>(entity);
		if (j.contains("widgetType"))
			c.widgetType = static_cast<UIWidgetType>(j["widgetType"].get<uint8>());
		if (j.contains("anchorMin"))
			c.anchorMin = jsonToVec2(j["anchorMin"], c.anchorMin);
		if (j.contains("anchorMax"))
			c.anchorMax = jsonToVec2(j["anchorMax"], c.anchorMax);
		if (j.contains("position"))
			c.position = jsonToVec2(j["position"], c.position);
		if (j.contains("size"))
			c.size = jsonToVec2(j["size"], c.size);
		c.text = j.value("text", c.text);
		c.i18nKey = j.value("i18nKey", c.i18nKey);
		if (j.contains("font"))
			c.font = jsonToAssetRef(j["font"]);
		if (j.contains("texture"))
			c.texture = jsonToAssetRef(j["texture"]);
		if (j.contains("tint"))
			c.tint = jsonToColor(j["tint"], c.tint);
		if (j.contains("hoverTint"))
			c.hoverTint = jsonToColor(j["hoverTint"], c.hoverTint);
		if (j.contains("pressedTint"))
			c.pressedTint = jsonToColor(j["pressedTint"], c.pressedTint);
		if (j.contains("fillColor"))
			c.fillColor = jsonToColor(j["fillColor"], c.fillColor);
		c.progress = j.value("progress", c.progress);
		c.fontSize = j.value("fontSize", c.fontSize);
		if (j.contains("nineSlice"))
			c.nineSlice = jsonToNineSlice(j["nineSlice"], c.nineSlice);
		c.onClickAction = j.value("onClickAction", c.onClickAction);
		c.visible = j.value("visible", c.visible);
		c.interactive = j.value("interactive", c.interactive);
		return true;
	}
	if (typeName == "TimelinePlayer")
	{
		auto &c = registry.has<TimelinePlayerComponent>(entity) ? registry.get<TimelinePlayerComponent>(entity) : registry.emplace<TimelinePlayerComponent>(entity);
		if (j.contains("clip"))
			c.clip = jsonToAssetRef(j["clip"]);
		c.inlineClipJson = j.value("inlineClipJson", c.inlineClipJson);
		c.elapsed = j.value("elapsed", c.elapsed);
		c.speed = j.value("speed", c.speed);
		c.playing = j.value("playing", c.playing);
		c.loop = j.value("loop", c.loop);
		return true;
	}
	if (typeName == "VideoPlayer")
	{
		auto &c = registry.has<VideoPlayerComponent>(entity) ? registry.get<VideoPlayerComponent>(entity) : registry.emplace<VideoPlayerComponent>(entity);
		if (j.contains("video"))
			c.video = jsonToAssetRef(j["video"]);
		c.playOnStart = j.value("playOnStart", c.playOnStart);
		c.loop = j.value("loop", c.loop);
		c.volume = j.value("volume", c.volume);
		c.muted = j.value("muted", c.muted);
		c.playbackRate = j.value("playbackRate", c.playbackRate);
		c.fullscreen = j.value("fullscreen", c.fullscreen);
		if (j.contains("size"))
			c.size = jsonToVec2(j["size"], c.size);
		if (j.contains("tint"))
			c.tint = jsonToColor(j["tint"], c.tint);
		c.layer = j.value("layer", c.layer);
		c.depth = j.value("depth", c.depth);
		c.visible = j.value("visible", c.visible);
		return true;
	}

	return false;
}

bool SceneSerializer::removeComponentByName(Registry &registry, Entity entity, const std::string &typeName)
{
	if (!registry.isAlive(entity))
		return false;

	if (typeName == "PseudoHeight")
	{
		registry.remove<PseudoHeightComponent>(entity);
		return true;
	}
	if (typeName == "Sprite")
	{
		registry.remove<SpriteComponent>(entity);
		return true;
	}
	if (typeName == "Animator")
	{
		registry.remove<AnimatorComponent>(entity);
		return true;
	}
	if (typeName == "Camera2D")
	{
		registry.remove<Camera2DComponent>(entity);
		return true;
	}
	if (typeName == "Tilemap")
	{
		registry.remove<TilemapComponent>(entity);
		return true;
	}
	if (typeName == "Parallax")
	{
		registry.remove<ParallaxComponent>(entity);
		return true;
	}
	if (typeName == "Light2D")
	{
		registry.remove<Light2DComponent>(entity);
		return true;
	}
	if (typeName == "ShadowCaster2D")
	{
		registry.remove<ShadowCaster2DComponent>(entity);
		return true;
	}
	if (typeName == "ShadowOccluder2D")
	{
		registry.remove<ShadowOccluder2DComponent>(entity);
		return true;
	}
	if (typeName == "Text2D")
	{
		registry.remove<Text2DComponent>(entity);
		return true;
	}
	if (typeName == "ParticleEmitter")
	{
		registry.remove<ParticleEmitterComponent>(entity);
		return true;
	}
	if (typeName == "RigidBody2D")
	{
		registry.remove<RigidBody2DComponent>(entity);
		return true;
	}
	if (typeName == "Collider2D")
	{
		registry.remove<Collider2DComponent>(entity);
		return true;
	}
	if (typeName == "Script")
	{
		registry.remove<ScriptComponent>(entity);
		return true;
	}
	if (typeName == "AudioSource2D")
	{
		registry.remove<AudioSource2DComponent>(entity);
		return true;
	}
	if (typeName == "AudioListener2D")
	{
		registry.remove<AudioListener2DComponent>(entity);
		return true;
	}
	if (typeName == "UICanvas")
	{
		registry.remove<UICanvasComponent>(entity);
		return true;
	}
	if (typeName == "UIElement")
	{
		registry.remove<UIElementComponent>(entity);
		return true;
	}
	if (typeName == "TimelinePlayer")
	{
		registry.remove<TimelinePlayerComponent>(entity);
		return true;
	}
	if (typeName == "VideoPlayer")
	{
		registry.remove<VideoPlayerComponent>(entity);
		return true;
	}
	return false;
}

nlohmann::json SceneSerializer::serializeEntity(const Registry &registry, Entity entity)
{
	static const char *COMPONENT_NAMES[] = {
		"Tag", "Transform2D", "PseudoHeight", "Hierarchy",
		"Sprite", "Animator", "Camera2D", "Tilemap", "Parallax",
		"Light2D", "ShadowCaster2D", "ShadowOccluder2D",
		"Text2D", "ParticleEmitter",
		"RigidBody2D", "Collider2D",
		"Script", "AudioSource2D", "AudioListener2D",
		"UICanvas", "UIElement",
		"TimelinePlayer", "VideoPlayer"
	};

	nlohmann::json comps = nlohmann::json::object();
	for (const char *name : COMPONENT_NAMES)
	{
		nlohmann::json compJson;
		if (serializeComponentByName(registry, entity, name, compJson))
			comps[name] = compJson;
	}
	return nlohmann::json{
		{ "components", comps }
	};
}

Entity SceneSerializer::deserializeEntity(Registry &registry, const nlohmann::json &jsonObj, bool generateNewUuid)
{
	if (!jsonObj.contains("components") || !jsonObj["components"].is_object())
		return INVALID_ENTITY;

	const Entity e = registry.create();
	const auto &comps = jsonObj["components"];
	for (auto it = comps.begin(); it != comps.end(); ++it)
	{
		deserializeComponentByName(registry, e, it.key(), it.value());
	}

	if (!registry.has<TagComponent>(e))
		registry.emplace<TagComponent>(e);
	if (!registry.has<Transform2DComponent>(e))
		registry.emplace<Transform2DComponent>(e);
	if (generateNewUuid)
		registry.get<TagComponent>(e).uuid = UUID::generate();

	return e;
}

std::string SceneSerializer::serializeToString(const Scene &scene)
{
	nlohmann::json doc;
	doc["formatVersion"] = SCENE_FORMAT_VERSION;
	doc["sceneName"] = scene.name();

	const LightingEnvironment &light = scene.lighting();
	doc["lighting"] = {
		{ "ambientColor",           colorToJson(light.ambientColor)          },
		{ "ambientIntensity",       light.ambientIntensity                   },
		{ "lightmap",               assetRefToJson(light.lightmap)           },
		{ "caveMode",               light.caveMode                           },
		{ "dominantLightDirection", vec2ToJson(light.dominantLightDirection) }
	};

	const PostProcessSettings &pp = scene.postProcess();
	doc["postProcess"] = {
		{ "toneMap",            static_cast<uint8>(pp.toneMap) },
		{ "exposure",           pp.exposure                    },
		{ "contrast",           pp.contrast                    },
		{ "saturation",         pp.saturation                  },
		{ "colorTint",          colorToJson(pp.colorTint)      },
		{ "temperature",        pp.temperature                 },
		{ "vignetteIntensity",  pp.vignetteIntensity           },
		{ "vignetteSmoothness", pp.vignetteSmoothness          },
		{ "vignetteColor",      colorToJson(pp.vignetteColor)  },
		{ "shakeTrauma",        pp.shakeTrauma                 },
		{ "shakeMaxOffset",     pp.shakeMaxOffset              },
		{ "shakeMaxAngleDeg",   pp.shakeMaxAngleDeg            },
		{ "filter",             static_cast<uint8>(pp.filter)  },
		{ "filterIntensity",    pp.filterIntensity             }
	};

	nlohmann::json entities = nlohmann::json::array();
	for (Entity e : scene.registry().aliveEntities())
		entities.push_back(serializeEntity(scene.registry(), e));
	doc["entities"] = entities;

	return doc.dump(2) + "\n";
}

bool SceneSerializer::deserializeFromString(Scene &scene, const std::string &jsonText)
{
	try
	{
		const nlohmann::json doc = nlohmann::json::parse(jsonText);
		const uint32 ver = doc.value("formatVersion", 0u);
		if (ver == 0 || ver > SCENE_FORMAT_VERSION)
		{
			VERYA_LOG_ERROR("SceneSerializer", "Unsupported scene formatVersion: ", ver);
			return false;
		}

		scene.clear();
		scene.setName(doc.value("sceneName", "UntitledScene"));

		if (doc.contains("lighting") && doc["lighting"].is_object())
		{
			const auto &l = doc["lighting"];
			auto &dst = scene.lighting();
			if (l.contains("ambientColor"))
				dst.ambientColor = jsonToColor(l["ambientColor"], dst.ambientColor);
			dst.ambientIntensity = l.value("ambientIntensity", dst.ambientIntensity);
			if (l.contains("lightmap"))
				dst.lightmap = jsonToAssetRef(l["lightmap"]);
			dst.caveMode = l.value("caveMode", dst.caveMode);
			if (l.contains("dominantLightDirection"))
				dst.dominantLightDirection = jsonToVec2(l["dominantLightDirection"], dst.dominantLightDirection);
		}

		if (doc.contains("postProcess") && doc["postProcess"].is_object())
		{
			const auto &p = doc["postProcess"];
			auto &dst = scene.postProcess();
			if (p.contains("toneMap"))
				dst.toneMap = static_cast<ToneMapMode>(p["toneMap"].get<uint8>());
			dst.exposure = p.value("exposure", dst.exposure);
			dst.contrast = p.value("contrast", dst.contrast);
			dst.saturation = p.value("saturation", dst.saturation);
			if (p.contains("colorTint"))
				dst.colorTint = jsonToColor(p["colorTint"], dst.colorTint);
			dst.temperature = p.value("temperature", dst.temperature);
			dst.vignetteIntensity = p.value("vignetteIntensity", dst.vignetteIntensity);
			dst.vignetteSmoothness = p.value("vignetteSmoothness", dst.vignetteSmoothness);
			if (p.contains("vignetteColor"))
				dst.vignetteColor = jsonToColor(p["vignetteColor"], dst.vignetteColor);
			dst.shakeTrauma = p.value("shakeTrauma", dst.shakeTrauma);
			dst.shakeMaxOffset = p.value("shakeMaxOffset", dst.shakeMaxOffset);
			dst.shakeMaxAngleDeg = p.value("shakeMaxAngleDeg", dst.shakeMaxAngleDeg);
			if (p.contains("filter"))
				dst.filter = static_cast<FullscreenFilter>(p["filter"].get<uint8>());
			dst.filterIntensity = p.value("filterIntensity", dst.filterIntensity);
		}

		if (doc.contains("entities") && doc["entities"].is_array())
		{
			for (const auto &ej : doc["entities"])
				deserializeEntity(scene.registry(), ej, false);
		}

		scene.rebuildUuidIndex();

		// Re-link HierarchyComponent parent pointers from parentUuid
		std::vector<std::pair<Entity, UUID>> pendingLinks;
		scene.registry().each<HierarchyComponent>([&](Entity child, HierarchyComponent &h) {
			if (h.parentUuid.isValid())
				pendingLinks.emplace_back(child, h.parentUuid);
		});
		for (const auto &link : pendingLinks)
		{
			const Entity parent = scene.findByUUID(link.second);
			if (parent.isValid())
				scene.setParent(link.first, parent);
		}

		return true;
	}
	catch (const std::exception &e)
	{
		VERYA_LOG_ERROR("SceneSerializer", "Failed to parse scene JSON: ", e.what());
		return false;
	}
}

bool SceneSerializer::saveToFile(const Scene &scene, const std::string &filePath)
{
	std::error_code ec;
	const std::filesystem::path parent = std::filesystem::path(filePath).parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

	const std::string data = serializeToString(scene);
	std::ofstream out(filePath, std::ios::out | std::ios::binary);
	if (!out.is_open())
	{
		VERYA_LOG_ERROR("SceneSerializer", "Failed to write scene file: ", filePath);
		return false;
	}
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
	return out.good();
}

bool SceneSerializer::loadFromFile(Scene &scene, const std::string &filePath)
{
	std::ifstream in(filePath, std::ios::in | std::ios::binary);
	if (!in.is_open())
	{
		VERYA_LOG_ERROR("SceneSerializer", "Failed to open scene file: ", filePath);
		return false;
	}
	std::ostringstream oss;
	oss << in.rdbuf();
	return deserializeFromString(scene, oss.str());
}

}
