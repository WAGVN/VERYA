#ifndef CLASS_VERYA_TILEMAP_LOADER
#define CLASS_VERYA_TILEMAP_LOADER

#include "Tilemap.h"
#include <string>

namespace verya {

/// Loads Tiled TMX (XML: CSV/base64/zlib) and JSON (.tmj/.json) maps into TilemapData
class TilemapLoader
{
  public:
	static bool loadFromFile(const std::string &filePath, TilemapData &outMap);
	static bool loadFromJsonString(const std::string &jsonText, TilemapData &outMap, const std::string &baseDir = "");
	static bool loadFromTmxString(const std::string &xmlText, TilemapData &outMap, const std::string &baseDir = "");
};

}

#endif
