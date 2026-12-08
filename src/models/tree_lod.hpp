#pragma once
#include "rendering/mesh.hpp"
#include <array>
#include <filesystem>
// CPU-only, source-content-addressed baking. Never changes source models.
using TreeLodMeshes = std::array<MeshData, 3>;
TreeLodMeshes bakeTreeLODs(const MeshData& source, const std::filesystem::path& cacheDirectory);
