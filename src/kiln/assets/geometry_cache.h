#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kiln/assets/disk_cache.h"
#include "kiln/assets/geometry.h"

namespace kiln {

// Meshes that are ready to draw, with their levels, on disk. Making them takes many times longer
// than reading them.
const DiskCache& geometry_cache();

// Below this many indices, making a mesh takes less than a frame.
constexpr size_t kWorthKeeping = 3 * 5000;

using GeometryParts = std::vector<std::shared_ptr<const Geometry>>;

std::string pack_geometry(const GeometryParts& parts);
// Nothing if the file is not complete.
std::optional<GeometryParts> unpack_geometry(const std::string& file);

// Of everything that is made from a file that needs no others. It says nothing about what is in the
// file, only when somebody has last written to it, so that it does not have to be read. Nothing if
// there is no such file.
std::optional<DiskCache::Key> geometry_key(const std::filesystem::path& file);

// Fills in the levels of a mesh, but only the first time on this computer if that takes long.
void add_levels(Geometry& geometry, const DiskCache& cache);

}  // namespace kiln
