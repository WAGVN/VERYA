#include <verya/graphics/ChunkStreamer.h>
#include <algorithm>
#include <cmath>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

ChunkStreamer::ChunkStreamer(int32 chunkSize)
    : chunkSize_(std::max(1, chunkSize))
{
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void ChunkStreamer::setMap(const TilemapData *map)
{
	if (map_ != map)
	{
		map_ = map;
		chunks_.clear();
	}
}

void ChunkStreamer::setChunkSize(int32 size)
{
	const int32 clamped = std::max(1, size);
	if (chunkSize_ != clamped)
	{
		chunkSize_ = clamped;
		chunks_.clear();
	}
}

void ChunkStreamer::update(const Rectf &cameraWorldBounds, int32 activeRadiusChunks, int16 baseSortLayer, const TilesetTextureLookupFn &lookup)
{
	if (!map_ || map_->width <= 0 || map_->height <= 0)
		return;

	++frameCounter_;
	const Vec2 center(cameraWorldBounds.x + cameraWorldBounds.w * 0.5f, cameraWorldBounds.y + cameraWorldBounds.h * 0.5f);
	const Vec2i centerTile = map_->worldToTile(center);

	auto floorDiv = [](int32 a, int32 b) -> int32 {
		int32 q = a / b;
		int32 r = a % b;
		if ((r != 0) && ((r < 0) != (b < 0)))
			--q;
		return q;
	};

	const int32 centerCx = floorDiv(centerTile.x, chunkSize_);
	const int32 centerCy = floorDiv(centerTile.y, chunkSize_);
	const int32 maxCx = (map_->width - 1) / chunkSize_;
	const int32 maxCy = (map_->height - 1) / chunkSize_;

	const int32 minReqCx = std::max(0, centerCx - activeRadiusChunks);
	const int32 maxReqCx = std::min(maxCx, centerCx + activeRadiusChunks);
	const int32 minReqCy = std::max(0, centerCy - activeRadiusChunks);
	const int32 maxReqCy = std::min(maxCy, centerCy + activeRadiusChunks);

	for (int32 cy = minReqCy; cy <= maxReqCy; ++cy)
	{
		for (int32 cx = minReqCx; cx <= maxReqCx; ++cx)
		{
			const ChunkCoord coord{ cx, cy };
			auto it = chunks_.find(coord);
			if (it == chunks_.end())
			{
				buildChunk(coord, baseSortLayer, lookup);
			}
			else
			{
				it->second.lastUsedFrame = frameCounter_;
			}
		}
	}

	// Unload chunks outside the active window
	for (auto it = chunks_.begin(); it != chunks_.end();)
	{
		if (it->second.lastUsedFrame != frameCounter_)
			it = chunks_.erase(it);
		else
			++it;
	}
}

void ChunkStreamer::submit(Renderer2D &renderer, const Vec2 &mapOffset) const
{
	for (const auto &kv : chunks_)
	{
		for (const ChunkTileEntry &tile : kv.second.tiles)
		{
			SpriteDrawItem item;
			item.position = tile.worldPos + mapOffset;
			item.size = tile.size;
			item.uvRect = tile.uvRect;
			item.albedoTexture = tile.texture;
			item.sampler = tile.sampler;
			item.sortKey = tile.sortKey;
			renderer.submitSprite(item);
		}
	}
}

void ChunkStreamer::clear()
{
	chunks_.clear();
}

bool ChunkStreamer::isChunkLoaded(int32 cx, int32 cy) const
{
	return chunks_.find(ChunkCoord{ cx, cy }) != chunks_.end();
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void ChunkStreamer::buildChunk(const ChunkCoord &coord, int16 baseSortLayer, const TilesetTextureLookupFn &lookup)
{
	LoadedTileChunk chunk;
	chunk.coord = coord;
	chunk.lastUsedFrame = frameCounter_;

	const int32 startCol = coord.cx * chunkSize_;
	const int32 startRow = coord.cy * chunkSize_;
	const int32 endCol = std::min(map_->width, startCol + chunkSize_);
	const int32 endRow = std::min(map_->height, startRow + chunkSize_);

	for (size_t layerIdx = 0; layerIdx < map_->tileLayers.size(); ++layerIdx)
	{
		const TileLayerData &layer = map_->tileLayers[layerIdx];
		if (!layer.visible || layer.isCollisionLayer)
			continue;

		for (int32 r = startRow; r < endRow; ++r)
		{
			for (int32 c = startCol; c < endCol; ++c)
			{
				const uint32 gid = layer.getTile(c, r);
				if (gid == 0)
					continue;

				const TilesetInfo *ts = nullptr;
				Rectf uvRect;
				if (!map_->resolveGid(gid, ts, uvRect))
					continue;

				ChunkTileEntry entry;
				entry.worldPos = map_->tileToWorld(c, r) + layer.offset;
				entry.size = Vec2(static_cast<float>(ts->tileWidth), static_cast<float>(ts->tileHeight));
				entry.uvRect = uvRect;
				if (lookup)
				{
					const ResolvedSpriteTextures tex = lookup(*ts);
					entry.texture = tex.albedo;
					entry.sampler = tex.sampler;
				}
				entry.sortKey = SortKey::make(baseSortLayer, static_cast<int16>(layerIdx), entry.worldPos.y);
				chunk.tiles.push_back(std::move(entry));
			}
		}
	}

	chunks_[coord] = std::move(chunk);
}

}
