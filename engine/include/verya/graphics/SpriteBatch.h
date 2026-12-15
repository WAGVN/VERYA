#ifndef CLASS_VERYA_SPRITE_BATCH
#define CLASS_VERYA_SPRITE_BATCH

#include <verya/core/Types.h>
#include <verya/ecs/Components.h>
#include <verya/graphics/SortKey.h>
#include <verya/math/Math2D.h>
#include <nvrhi/nvrhi.h>
#include <vector>

namespace verya {

/// GPU vertex format for pure 2D sprites, tiles, and particles
struct SpriteVertex
{
	Vec2 pos;
	Vec2 uv;
	Color color;
};

/// Renderable 2D sprite submission item before sorting and batching
struct SpriteDrawItem
{
	Vec2 position{ 0.0f, 0.0f };
	Vec2 size{ 64.0f, 64.0f };
	Vec2 pivot{ 0.5f, 0.5f };
	float rotationDeg = 0.0f;
	Vec2 scale{ 1.0f, 1.0f };
	Color tint = Color::white();
	Rectf uvRect{ 0.0f, 0.0f, 1.0f, 1.0f };
	bool flipX = false;
	bool flipY = false;

	/// 2.5D pseudo-height visual offset (Y shift + subtle scale, never alters physics XY)
	float zOffset = 0.0f;
	float heightScaleFactor = 0.0005f;

	nvrhi::ITexture *albedoTexture = nullptr;
	nvrhi::ITexture *normalTexture = nullptr;
	nvrhi::ISampler *sampler = nullptr;
	Vec2 texturePixelSize{ 64.0f, 64.0f };

	bool additive = false;
	bool useNineSlice = false;
	NineSliceBorders nineSlice;

	SortKey sortKey;
};

/// Merged draw call range sharing identical texture & blend state
struct SpriteDrawBatch
{
	uint32 indexOffset = 0;
	uint32 indexCount = 0;
	nvrhi::ITexture *albedoTexture = nullptr;
	nvrhi::ITexture *normalTexture = nullptr;
	nvrhi::ISampler *sampler = nullptr;
	bool additive = false;
};

/// Telemetry counters produced per frame by SpriteBatch
struct SpriteBatchStats
{
	uint32 submittedSprites = 0;
	uint32 emittedQuads = 0;
	uint32 drawCalls = 0;
	uint32 culledSprites = 0;
};

/// CPU-side stable sorter and vertex/index batcher for 2D quads and 9-slice sprites
class SpriteBatch
{
  public:
	void clear();

	/// Queues a sprite draw item into the current batch list
	void submit(const SpriteDrawItem &item);

	/// Records how many sprites were frustum-culled prior to batching
	void setCulledCount(uint32 culled) { culledSprites_ = culled; }

	/// Stably sorts items by SortKey, builds vertices/indices (including 9-slice expansion), and merges consecutive draw calls
	void buildBatches();

	const std::vector<SpriteVertex> &vertices() const { return vertices_; }
	const std::vector<uint32> &indices() const { return indices_; }
	const std::vector<SpriteDrawBatch> &batches() const { return batches_; }
	const SpriteBatchStats &stats() const { return stats_; }

  private:
	struct SortEntry
	{
		uint64 key = 0;
		uint32 index = 0;
	};

	void emitAxisAlignedQuad(
	    const Vec2 &localMin,
	    const Vec2 &quadSize,
	    const Vec2 &worldOrigin,
	    const Rectf &uv,
	    const Color &color);

	void emitQuad(
	    const Vec2 &centerOrOrigin,
	    const Vec2 &quadSize,
	    const Vec2 &pivotOffset,
	    float cosR,
	    float sinR,
	    const Vec2 &worldOrigin,
	    const Rectf &uv,
	    const Color &color);

	void emitSpriteQuads(const SpriteDrawItem &item);

	std::vector<SpriteDrawItem> items_;
	std::vector<SortEntry> sortEntries_;
	std::vector<SpriteVertex> vertices_;
	std::vector<uint32> indices_;
	uint32 generatedQuadLutCount_ = 0;
	uint32 culledSprites_ = 0;
	std::vector<SpriteDrawBatch> batches_;
	SpriteBatchStats stats_;
};

}

#endif
