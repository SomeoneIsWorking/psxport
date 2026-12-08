// model_mesh.h — a replacement model's triangles, and their glTF binary (.glb) form (plan 0204).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace psx::mods {

// One corner: its position in the slot's own model units, its texel (fractions kept) in the page the slot samples, its
// colour, and the guest record whose words (code, flags, CLUT, page) the triangle keeps.
struct ModelVertex {
  std::array<float, 3> position{};
  std::array<float, 2> texel{};
  std::array<std::uint8_t, 3> colour{};
  std::uint16_t record = 0;
};

// Triangles, three indices each, wound as the guest winds its front faces.
struct ModelMesh {
  std::vector<ModelVertex> vertices;
  std::vector<std::uint32_t> indices;
};

// glTF 2.0 binary: POSITION, TEXCOORD_0 (texel / kTexelSpan), COLOR_0 (normalized bytes) and `_RECORD` (u16), one
// indexed triangle primitive. `extras` (a JSON object's text, or empty) goes into the mesh's extras for tools.
inline constexpr float kTexelSpan = 256.0f;
std::vector<std::uint8_t> writeGlb(const ModelMesh &mesh, std::string_view extras);
// The mesh a .glb written by writeGlb holds; none, with `error` set, for anything else.
std::optional<ModelMesh> readGlb(const std::vector<std::uint8_t> &bytes, std::string &error);

} // namespace psx::mods
