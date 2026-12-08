#pragma once
#include "assets/assets.hpp"

bool generateMeshLODs(const AssetManager& assets, const std::string& path);

#include "project/json_io.hpp"
// Offline, chunk-bounded simplification in source bind-node space. No files or
// renderer state are touched. Returned levels are strictly decreasing in size.
DocumentArray<Json> generateChunkLODs(const Json& part);
