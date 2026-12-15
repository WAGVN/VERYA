#include <verya/graphics/SpriteBatch.h>
#include <algorithm>
#include <cmath>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void SpriteBatch::clear()
{
	items_.clear();
	sortEntries_.clear();
	vertices_.clear();
	batches_.clear();
	culledSprites_ = 0;
	stats_ = SpriteBatchStats{};
}

void SpriteBatch::submit(const SpriteDrawItem &item)
{
	items_.push_back(item);
}

void SpriteBatch::buildBatches()
{
	vertices_.clear();
	batches_.clear();
	stats_ = SpriteBatchStats{};
	stats_.culledSprites = culledSprites_;

	if (items_.empty())
	{
		indices_.clear();
		generatedQuadLutCount_ = 0;
		return;
	}

	const uint32 count = static_cast<uint32>(items_.size());
	sortEntries_.resize(count);
	bool alreadySorted = true;
	uint64 prevKey = 0;
	for (uint32 i = 0; i < count; ++i)
	{
		const uint64 k = items_[i].sortKey.value;
		sortEntries_[i] = { k, i };
		if (i > 0 && k < prevKey)
			alreadySorted = false;
		prevKey = k;
	}
	if (!alreadySorted)
	{
		std::stable_sort(sortEntries_.begin(), sortEntries_.end(), [](const SortEntry &a, const SortEntry &b) {
			return a.key < b.key;
		});
	}

	vertices_.reserve(static_cast<size_t>(count) * 4);
	stats_.submittedSprites = count;

	for (const SortEntry &entry : sortEntries_)
	{
		const SpriteDrawItem &item = items_[entry.index];
		const uint32 startIdx = (static_cast<uint32>(vertices_.size()) / 4) * 6;
		emitSpriteQuads(item);
		const uint32 endIdx = (static_cast<uint32>(vertices_.size()) / 4) * 6;
		const uint32 addedIndices = endIdx - startIdx;
		if (addedIndices == 0)
			continue;

		const bool canMerge = !batches_.empty() &&
		    batches_.back().albedoTexture == item.albedoTexture &&
		    batches_.back().normalTexture == item.normalTexture &&
		    batches_.back().sampler == item.sampler &&
		    batches_.back().additive == item.additive;

		if (canMerge)
		{
			batches_.back().indexCount += addedIndices;
		}
		else
		{
			SpriteDrawBatch batch;
			batch.indexOffset = startIdx;
			batch.indexCount = addedIndices;
			batch.albedoTexture = item.albedoTexture;
			batch.normalTexture = item.normalTexture;
			batch.sampler = item.sampler;
			batch.additive = item.additive;
			batches_.push_back(batch);
		}
	}

	// Maintain sequential quad index array [0,1,2,2,3,0, ...] without regenerating already-populated entries
	const uint32 totalQuads = stats_.emittedQuads;
	const uint32 neededIndices = totalQuads * 6;
	const uint32 prevQuads = static_cast<uint32>(indices_.size() / 6);
	indices_.resize(neededIndices);
	if (totalQuads > prevQuads)
	{
		for (uint32 q = prevQuads; q < totalQuads; ++q)
		{
			const uint32 baseV = q * 4;
			const size_t baseI = static_cast<size_t>(q) * 6;
			indices_[baseI + 0] = baseV + 0;
			indices_[baseI + 1] = baseV + 1;
			indices_[baseI + 2] = baseV + 2;
			indices_[baseI + 3] = baseV + 2;
			indices_[baseI + 4] = baseV + 3;
			indices_[baseI + 5] = baseV + 0;
		}
	}

	stats_.drawCalls = static_cast<uint32>(batches_.size());
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void SpriteBatch::emitAxisAlignedQuad(
    const Vec2 &localMin,
    const Vec2 &quadSize,
    const Vec2 &worldOrigin,
    const Rectf &uv,
    const Color &color)
{
	const float x0 = worldOrigin.x + localMin.x;
	const float y0 = worldOrigin.y + localMin.y;
	const float x1 = x0 + quadSize.x;
	const float y1 = y0 + quadSize.y;

	const float u0 = uv.x;
	const float u1 = uv.x + uv.w;
	const float vTop = uv.y;
	const float vBot = uv.y + uv.h;

	vertices_.push_back({ Vec2(x0, y0), Vec2(u0, vBot), color });
	vertices_.push_back({ Vec2(x1, y0), Vec2(u1, vBot), color });
	vertices_.push_back({ Vec2(x1, y1), Vec2(u1, vTop), color });
	vertices_.push_back({ Vec2(x0, y1), Vec2(u0, vTop), color });

	++stats_.emittedQuads;
}

void SpriteBatch::emitQuad(
    const Vec2 &localMin,
    const Vec2 &quadSize,
    const Vec2 & /*pivotOffset*/,
    float cosR,
    float sinR,
    const Vec2 &worldOrigin,
    const Rectf &uv,
    const Color &color)
{
	const float x0 = localMin.x;
	const float y0 = localMin.y;
	const float x1 = localMin.x + quadSize.x;
	const float y1 = localMin.y + quadSize.y;

	auto transformPt = [&](float lx, float ly) -> Vec2 {
		return Vec2(
		    worldOrigin.x + (lx * cosR - ly * sinR),
		    worldOrigin.y + (lx * sinR + ly * cosR));
	};

	// Note: UV y=0 is top of image in stb_image, while world +Y is up -> top vertices use uv.y, bottom vertices use uv.y + uv.h
	const float u0 = uv.x;
	const float u1 = uv.x + uv.w;
	const float vTop = uv.y;
	const float vBot = uv.y + uv.h;

	vertices_.push_back({ transformPt(x0, y0), Vec2(u0, vBot), color }); // bottom-left
	vertices_.push_back({ transformPt(x1, y0), Vec2(u1, vBot), color }); // bottom-right
	vertices_.push_back({ transformPt(x1, y1), Vec2(u1, vTop), color }); // top-right
	vertices_.push_back({ transformPt(x0, y1), Vec2(u0, vTop), color }); // top-left

	++stats_.emittedQuads;
}

void SpriteBatch::emitSpriteQuads(const SpriteDrawItem &item)
{
	// Pseudo-height shifts visual Y upwards and applies subtle height scaling without modifying XY physics
	const float heightScale = 1.0f + std::max(0.0f, item.zOffset) * item.heightScaleFactor;
	const Vec2 totalSize(item.size.x * item.scale.x * heightScale, item.size.y * item.scale.y * heightScale);
	const Vec2 worldOrigin(item.position.x, item.position.y + item.zOffset);

	Rectf uv = item.uvRect;
	if (item.flipX)
	{
		uv.x = uv.x + uv.w;
		uv.w = -uv.w;
	}
	if (item.flipY)
	{
		uv.y = uv.y + uv.h;
		uv.h = -uv.h;
	}

	const Vec2 localOrigin(-item.pivot.x * totalSize.x, -item.pivot.y * totalSize.y);
	const bool axisAligned = (std::abs(item.rotationDeg) < 1e-4f);

	if (!item.useNineSlice)
	{
		if (axisAligned)
			emitAxisAlignedQuad(localOrigin, totalSize, worldOrigin, uv, item.tint);
		else
		{
			const float rad = item.rotationDeg * DEG_TO_RAD;
			emitQuad(localOrigin, totalSize, Vec2(0.0f), std::cos(rad), std::sin(rad), worldOrigin, uv, item.tint);
		}
		return;
	}

	const float rad = item.rotationDeg * DEG_TO_RAD;
	const float cosR = axisAligned ? 1.0f : std::cos(rad);
	const float sinR = axisAligned ? 0.0f : std::sin(rad);

	// Nine-slice stretching across 3 columns x 3 rows
	const float texW = std::max(1.0f, item.texturePixelSize.x);
	const float texH = std::max(1.0f, item.texturePixelSize.y);

	const float bL = std::min(item.nineSlice.left, totalSize.x * 0.5f);
	const float bR = std::min(item.nineSlice.right, totalSize.x * 0.5f);
	const float bB = std::min(item.nineSlice.bottom, totalSize.y * 0.5f);
	const float bT = std::min(item.nineSlice.top, totalSize.y * 0.5f);

	const float colWidths[3] = { bL, std::max(0.0f, totalSize.x - bL - bR), bR };
	const float rowHeights[3] = { bB, std::max(0.0f, totalSize.y - bB - bT), bT };

	const float uL = (item.nineSlice.left / texW) * uv.w;
	const float uR = (item.nineSlice.right / texW) * uv.w;
	const float vB = (item.nineSlice.bottom / texH) * uv.h;
	const float vT = (item.nineSlice.top / texH) * uv.h;

	const float uStarts[3] = { uv.x, uv.x + uL, uv.x + uv.w - uR };
	const float uWidths[3] = { uL, uv.w - uL - uR, uR };

	// Remember vTop = uv.y (row 2 = top), vBot = uv.y + uv.h (row 0 = bottom)
	const float vTops[3] = { uv.y + uv.h - vB, uv.y + vT, uv.y };
	const float vHeights[3] = { vB, uv.h - vT - vB, vT };

	float curY = localOrigin.y;
	for (int row = 0; row < 3; ++row)
	{
		float curX = localOrigin.x;
		for (int col = 0; col < 3; ++col)
		{
			const Rectf subUV(uStarts[col], vTops[row], uWidths[col], vHeights[row]);
			emitQuad(Vec2(curX, curY), Vec2(colWidths[col], rowHeights[row]), Vec2(0.0f), cosR, sinR, worldOrigin, subUV, item.tint);
			curX += colWidths[col];
		}
		curY += rowHeights[row];
	}
}

}
