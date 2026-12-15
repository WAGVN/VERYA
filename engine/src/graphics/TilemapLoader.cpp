#include <verya/graphics/TilemapLoader.h>
#include <verya/core/Log.h>
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>
#include <nlohmann/json.hpp>
#include <pugixml.hpp>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace verya {

namespace {

GridOrientation parseOrientation(const std::string &str)
{
	if (str == "isometric")
		return GridOrientation::ISOMETRIC;
	if (str == "oblique" || str == "staggered")
		return GridOrientation::OBLIQUE;
	return GridOrientation::ORTHOGONAL;
}

std::vector<uint32> parseCsvGids(const std::string &csv)
{
	std::vector<uint32> out;
	std::stringstream ss(csv);
	std::string item;
	while (std::getline(ss, item, ','))
	{
		size_t start = 0;
		while (start < item.size() && std::isspace(static_cast<unsigned char>(item[start])))
			++start;
		if (start < item.size())
			out.push_back(static_cast<uint32>(std::strtoul(item.c_str() + start, nullptr, 10)));
	}
	return out;
}

std::vector<uint8> decodeBase64(const std::string &input)
{
	static const int8 T[256] = {
		-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
		-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 62, -1, -1, -1, 63, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, -1, -1, -1, -1, -1, -1,
		-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, -1, -1, -1, -1, -1,
		-1, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, -1, -1, -1, -1, -1,
		-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
		-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
		-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
		-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1
	};

	std::vector<uint8> out;
	int val = 0;
	int valb = -8;
	for (unsigned char c : input)
	{
		const int8 d = T[c];
		if (d == -1)
			continue;
		val = (val << 6) + d;
		valb += 6;
		if (valb >= 0)
		{
			out.push_back(static_cast<uint8>((val >> valb) & 0xFF));
			valb -= 8;
		}
	}
	return out;
}

std::vector<uint32> bytesToGids(const std::vector<uint8> &raw)
{
	const size_t count = raw.size() / 4;
	std::vector<uint32> gids(count);
	for (size_t i = 0; i < count; ++i)
	{
		gids[i] = static_cast<uint32>(raw[i * 4 + 0]) |
		    (static_cast<uint32>(raw[i * 4 + 1]) << 8) |
		    (static_cast<uint32>(raw[i * 4 + 2]) << 16) |
		    (static_cast<uint32>(raw[i * 4 + 3]) << 24);
	}
	return gids;
}

bool isCollisionName(const std::string &name)
{
	std::string lower = name;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return lower.find("collision") != std::string::npos || lower.find("collider") != std::string::npos;
}

std::string resolvePathRelative(const std::string &baseDir, const std::string &rel)
{
	if (baseDir.empty() || rel.empty())
		return rel;
	const std::filesystem::path p(rel);
	if (p.is_absolute())
		return rel;
	return (std::filesystem::path(baseDir) / p).lexically_normal().string();
}

}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool TilemapLoader::loadFromFile(const std::string &filePath, TilemapData &outMap)
{
	std::ifstream in(filePath, std::ios::in | std::ios::binary);
	if (!in.is_open())
	{
		VERYA_LOG_ERROR("TilemapLoader", "Failed to open tilemap: ", filePath);
		return false;
	}
	std::ostringstream oss;
	oss << in.rdbuf();
	const std::string content = oss.str();
	const std::string baseDir = std::filesystem::path(filePath).parent_path().string();

	const std::string ext = std::filesystem::path(filePath).extension().string();
	if (ext == ".tmx" || ext == ".xml")
		return loadFromTmxString(content, outMap, baseDir);
	return loadFromJsonString(content, outMap, baseDir);
}

bool TilemapLoader::loadFromJsonString(const std::string &jsonText, TilemapData &outMap, const std::string &baseDir)
{
	try
	{
		const nlohmann::json doc = nlohmann::json::parse(jsonText);
		outMap = TilemapData{};
		outMap.orientation = parseOrientation(doc.value("orientation", "orthogonal"));
		outMap.width = doc.value("width", 0);
		outMap.height = doc.value("height", 0);
		outMap.tileWidth = doc.value("tilewidth", 32);
		outMap.tileHeight = doc.value("tileheight", 32);

		if (doc.contains("tilesets") && doc["tilesets"].is_array())
		{
			for (const auto &tsj : doc["tilesets"])
			{
				TilesetInfo ts;
				ts.firstGid = tsj.value("firstgid", 1u);
				ts.name = tsj.value("name", "");
				ts.tileWidth = tsj.value("tilewidth", static_cast<uint32>(outMap.tileWidth));
				ts.tileHeight = tsj.value("tileheight", static_cast<uint32>(outMap.tileHeight));
				ts.tileCount = tsj.value("tilecount", 0u);
				ts.columns = std::max(1u, tsj.value("columns", 1u));
				ts.imageWidth = tsj.value("imagewidth", 0u);
				ts.imageHeight = tsj.value("imageheight", 0u);
				ts.imagePath = resolvePathRelative(baseDir, tsj.value("image", ""));
				outMap.tilesets.push_back(std::move(ts));
			}
		}

		if (doc.contains("layers") && doc["layers"].is_array())
		{
			for (const auto &lj : doc["layers"])
			{
				const std::string type = lj.value("type", "");
				const std::string layerName = lj.value("name", "");

				if (type == "tilelayer")
				{
					TileLayerData layer;
					layer.name = layerName;
					layer.width = lj.value("width", outMap.width);
					layer.height = lj.value("height", outMap.height);
					layer.opacity = lj.value("opacity", 1.0f);
					layer.visible = lj.value("visible", true);
					layer.offset = Vec2(lj.value("offsetx", 0.0f), lj.value("offsety", 0.0f));
					layer.isCollisionLayer = isCollisionName(layerName);

					if (lj.contains("data") && lj["data"].is_array())
					{
						for (const auto &v : lj["data"])
							layer.gids.push_back(v.get<uint32>());
					}
					else if (lj.contains("data") && lj["data"].is_string())
					{
						const std::string enc = lj.value("encoding", "");
						const std::string comp = lj.value("compression", "");
						if (enc == "base64")
						{
							std::vector<uint8> bytes = decodeBase64(lj["data"].get<std::string>());
							if (comp == "zlib")
							{
								mz_ulong dstLen = static_cast<mz_ulong>(layer.width * layer.height * 4 + 64);
								std::vector<uint8> inflated(dstLen);
								if (mz_uncompress(inflated.data(), &dstLen, bytes.data(), static_cast<mz_ulong>(bytes.size())) == MZ_OK)
								{
									inflated.resize(dstLen);
									layer.gids = bytesToGids(inflated);
								}
							}
							else
							{
								layer.gids = bytesToGids(bytes);
							}
						}
					}

					if (layer.isCollisionLayer)
					{
						for (int32 r = 0; r < layer.height; ++r)
						{
							for (int32 c = 0; c < layer.width; ++c)
							{
								if (layer.getTile(c, r) != 0)
								{
									const Vec2 wp = outMap.tileToWorld(c, r);
									outMap.collisionRects.push_back(Rectf(
									    wp.x - outMap.tileWidth * 0.5f,
									    wp.y - outMap.tileHeight * 0.5f,
									    static_cast<float>(outMap.tileWidth),
									    static_cast<float>(outMap.tileHeight)));
								}
							}
						}
					}

					outMap.tileLayers.push_back(std::move(layer));
				}
				else if (type == "objectgroup" && lj.contains("objects") && lj["objects"].is_array())
				{
					const bool layerCol = isCollisionName(layerName);
					for (const auto &oj : lj["objects"])
					{
						TilemapObject obj;
						obj.id = oj.value("id", 0u);
						obj.name = oj.value("name", "");
						obj.type = oj.value("type", "");
						obj.position = Vec2(oj.value("x", 0.0f), -oj.value("y", 0.0f));
						obj.size = Vec2(oj.value("width", 0.0f), oj.value("height", 0.0f));
						obj.isCollider = layerCol || isCollisionName(obj.type) || isCollisionName(obj.name);

						if (oj.contains("properties") && oj["properties"].is_array())
						{
							for (const auto &pj : oj["properties"])
							{
								const std::string pn = pj.value("name", "");
								if (pj.contains("value"))
									obj.properties[pn] = pj["value"].is_string() ? pj["value"].get<std::string>() : pj["value"].dump();
							}
						}

						if (obj.isCollider && obj.size.x > 0.0f && obj.size.y > 0.0f)
							outMap.collisionRects.push_back(Rectf(obj.position.x, obj.position.y - obj.size.y, obj.size.x, obj.size.y));

						outMap.objects.push_back(std::move(obj));
					}
				}
			}
		}

		return outMap.width > 0 && outMap.height > 0;
	}
	catch (const std::exception &e)
	{
		VERYA_LOG_ERROR("TilemapLoader", "Failed to parse Tiled JSON: ", e.what());
		return false;
	}
}

bool TilemapLoader::loadFromTmxString(const std::string &xmlText, TilemapData &outMap, const std::string &baseDir)
{
	pugi::xml_document doc;
	const pugi::xml_parse_result res = doc.load_string(xmlText.c_str());
	if (!res)
	{
		VERYA_LOG_ERROR("TilemapLoader", "Failed to parse TMX XML: ", res.description());
		return false;
	}

	const pugi::xml_node mapNode = doc.child("map");
	if (!mapNode)
		return false;

	outMap = TilemapData{};
	outMap.orientation = parseOrientation(mapNode.attribute("orientation").as_string("orthogonal"));
	outMap.width = mapNode.attribute("width").as_int(0);
	outMap.height = mapNode.attribute("height").as_int(0);
	outMap.tileWidth = mapNode.attribute("tilewidth").as_int(32);
	outMap.tileHeight = mapNode.attribute("tileheight").as_int(32);

	for (const pugi::xml_node tsNode : mapNode.children("tileset"))
	{
		TilesetInfo ts;
		ts.firstGid = tsNode.attribute("firstgid").as_uint(1);
		ts.name = tsNode.attribute("name").as_string("");
		ts.tileWidth = tsNode.attribute("tilewidth").as_uint(static_cast<uint32>(outMap.tileWidth));
		ts.tileHeight = tsNode.attribute("tileheight").as_uint(static_cast<uint32>(outMap.tileHeight));
		ts.tileCount = tsNode.attribute("tilecount").as_uint(0);
		ts.columns = std::max(1u, tsNode.attribute("columns").as_uint(1));
		if (const pugi::xml_node imgNode = tsNode.child("image"))
		{
			ts.imagePath = resolvePathRelative(baseDir, imgNode.attribute("source").as_string(""));
			ts.imageWidth = imgNode.attribute("width").as_uint(0);
			ts.imageHeight = imgNode.attribute("height").as_uint(0);
		}
		outMap.tilesets.push_back(std::move(ts));
	}

	for (const pugi::xml_node layerNode : mapNode.children("layer"))
	{
		TileLayerData layer;
		layer.name = layerNode.attribute("name").as_string("");
		layer.width = layerNode.attribute("width").as_int(outMap.width);
		layer.height = layerNode.attribute("height").as_int(outMap.height);
		layer.opacity = layerNode.attribute("opacity").as_float(1.0f);
		layer.visible = layerNode.attribute("visible").as_int(1) != 0;
		layer.offset = Vec2(layerNode.attribute("offsetx").as_float(0.0f), layerNode.attribute("offsety").as_float(0.0f));
		layer.isCollisionLayer = isCollisionName(layer.name);

		if (const pugi::xml_node dataNode = layerNode.child("data"))
		{
			const std::string enc = dataNode.attribute("encoding").as_string("xml");
			const std::string comp = dataNode.attribute("compression").as_string("");
			if (enc == "csv")
			{
				layer.gids = parseCsvGids(dataNode.text().as_string(""));
			}
			else if (enc == "base64")
			{
				std::vector<uint8> bytes = decodeBase64(dataNode.text().as_string(""));
				if (comp == "zlib")
				{
					mz_ulong dstLen = static_cast<mz_ulong>(layer.width * layer.height * 4 + 64);
					std::vector<uint8> inflated(dstLen);
					if (mz_uncompress(inflated.data(), &dstLen, bytes.data(), static_cast<mz_ulong>(bytes.size())) == MZ_OK)
					{
						inflated.resize(dstLen);
						layer.gids = bytesToGids(inflated);
					}
				}
				else
				{
					layer.gids = bytesToGids(bytes);
				}
			}
			else
			{
				for (const pugi::xml_node tileNode : dataNode.children("tile"))
					layer.gids.push_back(tileNode.attribute("gid").as_uint(0));
			}
		}

		if (layer.isCollisionLayer)
		{
			for (int32 r = 0; r < layer.height; ++r)
			{
				for (int32 c = 0; c < layer.width; ++c)
				{
					if (layer.getTile(c, r) != 0)
					{
						const Vec2 wp = outMap.tileToWorld(c, r);
						outMap.collisionRects.push_back(Rectf(
						    wp.x - outMap.tileWidth * 0.5f,
						    wp.y - outMap.tileHeight * 0.5f,
						    static_cast<float>(outMap.tileWidth),
						    static_cast<float>(outMap.tileHeight)));
					}
				}
			}
		}

		outMap.tileLayers.push_back(std::move(layer));
	}

	for (const pugi::xml_node ogNode : mapNode.children("objectgroup"))
	{
		const std::string layerName = ogNode.attribute("name").as_string("");
		const bool layerCol = isCollisionName(layerName);

		for (const pugi::xml_node objNode : ogNode.children("object"))
		{
			TilemapObject obj;
			obj.id = objNode.attribute("id").as_uint(0);
			obj.name = objNode.attribute("name").as_string("");
			obj.type = objNode.attribute("type").as_string("");
			obj.position = Vec2(objNode.attribute("x").as_float(0.0f), -objNode.attribute("y").as_float(0.0f));
			obj.size = Vec2(objNode.attribute("width").as_float(0.0f), objNode.attribute("height").as_float(0.0f));
			obj.isCollider = layerCol || isCollisionName(obj.type) || isCollisionName(obj.name);

			if (const pugi::xml_node propsNode = objNode.child("properties"))
			{
				for (const pugi::xml_node prop : propsNode.children("property"))
					obj.properties[prop.attribute("name").as_string("")] = prop.attribute("value").as_string("");
			}

			if (obj.isCollider && obj.size.x > 0.0f && obj.size.y > 0.0f)
				outMap.collisionRects.push_back(Rectf(obj.position.x, obj.position.y - obj.size.y, obj.size.x, obj.size.y));

			outMap.objects.push_back(std::move(obj));
		}
	}

	return outMap.width > 0 && outMap.height > 0;
}

}
