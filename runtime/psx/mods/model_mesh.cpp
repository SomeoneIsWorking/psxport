#include "model_mesh.h"

#include <lucent/json.h>
#include <lucent/log.h>

#include <algorithm>
#include <cstring>
#include <limits>

namespace psx::mods {
namespace {

constexpr std::uint32_t kMagic = 0x46546C67u; // "glTF"
constexpr std::uint32_t kJsonChunk = 0x4E4F534Au;
constexpr std::uint32_t kBinChunk = 0x004E4942u;
constexpr int kFloat = 5126;
constexpr int kUnsignedByte = 5121;
constexpr int kUnsignedShort = 5123;
constexpr int kUnsignedInt = 5125;

void put32(std::vector<std::uint8_t> &out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

template <typename T> void append(std::vector<std::uint8_t> &out, const T &value) {
  const auto *bytes = reinterpret_cast<const std::uint8_t *>(&value);
  out.insert(out.end(), bytes, bytes + sizeof(T));
}

void pad(std::vector<std::uint8_t> &out, std::uint8_t with) {
  while ((out.size() & 3u) != 0u) {
    out.push_back(with);
  }
}

std::uint32_t get32(const std::vector<std::uint8_t> &in, std::size_t at) {
  std::uint32_t value = 0;
  std::memcpy(&value, in.data() + at, sizeof value);
  return value;
}

// One accessor's view of the binary chunk: its first byte, stride and count.
struct View {
  std::size_t offset = 0;
  std::size_t stride = 0;
  std::size_t count = 0;
  int componentType = 0;
};

std::optional<std::int64_t> integerAt(const lucent::json::Value &object, std::string_view key) {
  const lucent::json::Value *value = object.find(key);
  return value != nullptr ? value->integer() : std::nullopt;
}

std::optional<View> accessorView(const lucent::json::Value &root,
                                 std::int64_t index,
                                 std::size_t componentBytes,
                                 std::size_t components,
                                 std::size_t binBytes) {
  const lucent::json::Array *accessors = root.find("accessors") ? root.find("accessors")->array() : nullptr;
  const lucent::json::Array *views = root.find("bufferViews") ? root.find("bufferViews")->array() : nullptr;
  if (accessors == nullptr || views == nullptr || index < 0 || static_cast<std::size_t>(index) >= accessors->size()) {
    return std::nullopt;
  }
  const lucent::json::Value &accessor = (*accessors)[static_cast<std::size_t>(index)];
  const std::optional<std::int64_t> viewIndex = integerAt(accessor, "bufferView");
  const std::optional<std::int64_t> count = integerAt(accessor, "count");
  const std::optional<std::int64_t> type = integerAt(accessor, "componentType");
  if (!viewIndex || !count || !type || *viewIndex < 0 || static_cast<std::size_t>(*viewIndex) >= views->size()) {
    return std::nullopt;
  }
  const lucent::json::Value &view = (*views)[static_cast<std::size_t>(*viewIndex)];
  const std::size_t offset = static_cast<std::size_t>(integerAt(view, "byteOffset").value_or(0)) +
                             static_cast<std::size_t>(integerAt(accessor, "byteOffset").value_or(0));
  const std::size_t stride =
      static_cast<std::size_t>(integerAt(view, "byteStride").value_or(static_cast<std::int64_t>(componentBytes * components)));
  const auto n = static_cast<std::size_t>(*count);
  if (n != 0 && offset + (stride * (n - 1)) + (componentBytes * components) > binBytes) {
    return std::nullopt;
  }
  return View{offset, stride, n, static_cast<int>(*type)};
}

} // namespace

std::vector<std::uint8_t> writeGlb(const ModelMesh &mesh, std::string_view extras) {
  std::vector<std::uint8_t> bin;
  std::array<float, 3> low{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                           std::numeric_limits<float>::max()};
  std::array<float, 3> high{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                            std::numeric_limits<float>::lowest()};
  for (const ModelVertex &vertex : mesh.vertices) {
    for (std::size_t axis = 0; axis != 3; ++axis) {
      append(bin, vertex.position[axis]);
      low[axis] = std::min(low[axis], vertex.position[axis]);
      high[axis] = std::max(high[axis], vertex.position[axis]);
    }
  }
  const std::size_t texelAt = bin.size();
  for (const ModelVertex &vertex : mesh.vertices) {
    append(bin, vertex.texel[0] / kTexelSpan);
    append(bin, vertex.texel[1] / kTexelSpan);
  }
  const std::size_t colourAt = bin.size();
  for (const ModelVertex &vertex : mesh.vertices) {
    bin.insert(bin.end(), vertex.colour.begin(), vertex.colour.end());
    bin.push_back(255);
  }
  const std::size_t recordAt = bin.size();
  for (const ModelVertex &vertex : mesh.vertices) {
    append(bin, vertex.record);
  }
  pad(bin, 0);
  const std::size_t indexAt = bin.size();
  for (const std::uint32_t index : mesh.indices) {
    append(bin, index);
  }
  const std::size_t n = mesh.vertices.size();
  std::string json = std::string(R"({"asset":{"version":"2.0","generator":"psxport"},"scene":0,"scenes":[{"nodes":[0]}],)") +
                     R"("nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1,)" +
                     R"("COLOR_0":2,"_RECORD":3},"indices":4,"mode":4}])";
  if (!extras.empty()) {
    json += ",\"extras\":";
    json += extras;
  }
  json += "}],\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + "}],\"bufferViews\":[";
  const auto viewText = [](std::size_t offset, std::size_t length, std::size_t stride, bool indices) {
    std::string text = "{\"buffer\":0,\"byteOffset\":" + std::to_string(offset) +
                       ",\"byteLength\":" + std::to_string(length);
    if (stride != 0) {
      text += ",\"byteStride\":" + std::to_string(stride);
    }
    text += indices ? ",\"target\":34963}" : ",\"target\":34962}";
    return text;
  };
  json += viewText(0, n * 12u, 12, false) + "," + viewText(texelAt, n * 8u, 8, false) + "," +
          viewText(colourAt, n * 4u, 4, false) + "," + viewText(recordAt, n * 2u, 0, false) + "," +
          viewText(indexAt, mesh.indices.size() * 4u, 0, true) + "],\"accessors\":[";
  const auto number = [](float value) {
    return std::to_string(value);
  };
  json += "{\"bufferView\":0,\"componentType\":" + std::to_string(kFloat) + ",\"count\":" + std::to_string(n) +
          ",\"type\":\"VEC3\",\"min\":[" + number(low[0]) + "," + number(low[1]) + "," + number(low[2]) + "],\"max\":[" +
          number(high[0]) + "," + number(high[1]) + "," + number(high[2]) + "]},";
  json += "{\"bufferView\":1,\"componentType\":" + std::to_string(kFloat) + ",\"count\":" + std::to_string(n) +
          ",\"type\":\"VEC2\"},";
  json += "{\"bufferView\":2,\"componentType\":" + std::to_string(kUnsignedByte) +
          ",\"normalized\":true,\"count\":" + std::to_string(n) + ",\"type\":\"VEC4\"},";
  json += "{\"bufferView\":3,\"componentType\":" + std::to_string(kUnsignedShort) + ",\"count\":" + std::to_string(n) +
          ",\"type\":\"SCALAR\"},";
  json += "{\"bufferView\":4,\"componentType\":" + std::to_string(kUnsignedInt) +
          ",\"count\":" + std::to_string(mesh.indices.size()) + ",\"type\":\"SCALAR\"}]}";
  std::vector<std::uint8_t> jsonBytes(json.begin(), json.end());
  pad(jsonBytes, ' ');
  std::vector<std::uint8_t> out;
  put32(out, kMagic);
  put32(out, 2);
  put32(out, static_cast<std::uint32_t>(12u + 8u + jsonBytes.size() + 8u + bin.size()));
  put32(out, static_cast<std::uint32_t>(jsonBytes.size()));
  put32(out, kJsonChunk);
  out.insert(out.end(), jsonBytes.begin(), jsonBytes.end());
  put32(out, static_cast<std::uint32_t>(bin.size()));
  put32(out, kBinChunk);
  out.insert(out.end(), bin.begin(), bin.end());
  return out;
}

std::optional<ModelMesh> readGlb(const std::vector<std::uint8_t> &bytes, std::string &error) {
  if (bytes.size() < 20u || get32(bytes, 0) != kMagic || get32(bytes, 4) != 2u) {
    error = "not a glTF 2.0 binary";
    return std::nullopt;
  }
  const std::size_t jsonBytes = get32(bytes, 12);
  if (get32(bytes, 16) != kJsonChunk || 20u + jsonBytes + 8u > bytes.size()) {
    error = "no JSON chunk";
    return std::nullopt;
  }
  const std::size_t binHeader = 20u + jsonBytes;
  const std::size_t binBytes = get32(bytes, binHeader);
  if (get32(bytes, binHeader + 4u) != kBinChunk || binHeader + 8u + binBytes > bytes.size()) {
    error = "no binary chunk";
    return std::nullopt;
  }
  const std::uint8_t *bin = bytes.data() + binHeader + 8u;
  std::string parseError;
  const std::optional<lucent::json::Value> root =
      lucent::json::parse(std::string_view(reinterpret_cast<const char *>(bytes.data() + 20), jsonBytes), parseError);
  if (!root) {
    error = "JSON: " + parseError;
    return std::nullopt;
  }
  const lucent::json::Value *meshes = root->find("meshes");
  const lucent::json::Value *primitive = nullptr;
  if (meshes != nullptr && meshes->array() != nullptr && !meshes->array()->empty()) {
    const lucent::json::Value *primitives = meshes->array()->front().find("primitives");
    if (primitives != nullptr && primitives->array() != nullptr && primitives->array()->size() == 1u) {
      primitive = &primitives->array()->front();
    }
  }
  const lucent::json::Value *attributes = primitive != nullptr ? primitive->find("attributes") : nullptr;
  if (attributes == nullptr || integerAt(*primitive, "mode").value_or(4) != 4) {
    error = "needs one triangle primitive";
    return std::nullopt;
  }
  const auto view = [&](std::string_view name, std::size_t componentBytes, std::size_t components) {
    const std::optional<std::int64_t> index = integerAt(*attributes, name);
    return index ? accessorView(*root, *index, componentBytes, components, binBytes) : std::nullopt;
  };
  const std::optional<View> positions = view("POSITION", 4, 3);
  const std::optional<View> texels = view("TEXCOORD_0", 4, 2);
  const std::optional<View> colours = view("COLOR_0", 1, 4);
  const std::optional<View> records = view("_RECORD", 2, 1);
  const std::optional<std::int64_t> indexAccessor = integerAt(*primitive, "indices");
  const std::optional<View> indices =
      indexAccessor ? accessorView(*root, *indexAccessor, 4, 1, binBytes) : std::nullopt;
  if (!positions || !texels || !colours || !records || !indices || positions->componentType != kFloat ||
      texels->componentType != kFloat || colours->componentType != kUnsignedByte ||
      records->componentType != kUnsignedShort || indices->componentType != kUnsignedInt ||
      texels->count != positions->count || colours->count != positions->count ||
      records->count != positions->count || indices->count % 3u != 0u) {
    error = "needs float POSITION and TEXCOORD_0, byte VEC4 COLOR_0, u16 _RECORD and u32 indices";
    return std::nullopt;
  }
  ModelMesh mesh;
  mesh.vertices.resize(positions->count);
  for (std::size_t i = 0; i != positions->count; ++i) {
    ModelVertex &vertex = mesh.vertices[i];
    std::memcpy(vertex.position.data(), bin + positions->offset + (i * positions->stride), 12);
    std::memcpy(vertex.texel.data(), bin + texels->offset + (i * texels->stride), 8);
    vertex.texel[0] *= kTexelSpan;
    vertex.texel[1] *= kTexelSpan;
    std::memcpy(vertex.colour.data(), bin + colours->offset + (i * colours->stride), 3);
    std::memcpy(&vertex.record, bin + records->offset + (i * records->stride), 2);
  }
  mesh.indices.resize(indices->count);
  for (std::size_t i = 0; i != indices->count; ++i) {
    std::memcpy(&mesh.indices[i], bin + indices->offset + (i * indices->stride), 4);
    if (mesh.indices[i] >= mesh.vertices.size()) {
      error = "an index past the vertices";
      return std::nullopt;
    }
  }
  return mesh;
}

} // namespace psx::mods
