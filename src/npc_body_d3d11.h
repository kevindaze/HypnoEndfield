#pragma once
#include "pose_math.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace EaiNpcBody {

constexpr uint32_t kMaxBones = 24;
constexpr char kMagic[4]{'H', 'W', 'B', '1'};

#pragma pack(push, 1)
struct HwbHeader {
 char magic[4]{};
 uint32_t vertexCount = 0;
 uint32_t indexCount = 0;
 uint32_t boneCount = 0;
 uint32_t texWidth = 0;
 uint32_t texHeight = 0;
 uint32_t texFormat = 0; // 10 = BC1/DXT1
 uint32_t texDataSize = 0;
 float neckY = 1.12f;
 float hipY = 0.80f;
 float maxY = 1.19f;
 float reserved = 0.f;
};

struct HwbBone {
 char name[48]{};
 float restPos[3]{};
};

struct HwbVertex {
 float px = 0.f, py = 0.f, pz = 0.f;
 float nx = 0.f, ny = 1.f, nz = 0.f;
 float u = 0.f, v = 0.f;
 uint8_t bIdx[4]{0, 0, 0, 0};
 float weights[4]{1.f, 0.f, 0.f, 0.f};
};
#pragma pack(pop)

static_assert(sizeof(HwbHeader) == 48, "HwbHeader size mismatch");
static_assert(sizeof(HwbBone) == 60, "HwbBone size mismatch");
static_assert(sizeof(HwbVertex) == 52, "HwbVertex size mismatch");

struct HwbAsset {
 HwbHeader header{};
 std::vector<HwbBone> bones;
 std::vector<HwbVertex> vertices;
 std::vector<uint16_t> indices;
 std::vector<uint8_t> texBytes;
 bool Valid() const {
  return header.vertexCount > 0 && header.indexCount >= 3 && header.boneCount > 0 &&
         header.boneCount <= kMaxBones && !vertices.empty() && !indices.empty();
 }
};

inline bool LoadHwbFile(const std::filesystem::path& path, HwbAsset& out, std::string& outError) {
 out = {};
 std::error_code ec;
 if (path.empty() || !std::filesystem::is_regular_file(path, ec)) {
  outError = "找不到素體檔案：" + path.string();
  return false;
 }
 const auto fileSize = std::filesystem::file_size(path, ec);
 if (ec || fileSize < sizeof(HwbHeader) || fileSize > 64u * 1024u * 1024u) {
  outError = "素體檔案大小異常";
  return false;
 }
 std::ifstream in(path, std::ios::binary);
 if (!in) {
  outError = "無法開啟素體檔案";
  return false;
 }
 HwbHeader hdr{};
 in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
 if (!in || std::memcmp(hdr.magic, kMagic, 4) != 0) {
  outError = "素體檔案標頭無效";
  return false;
 }
 if (hdr.vertexCount == 0 || hdr.vertexCount > 200000 ||
     hdr.indexCount < 3 || hdr.indexCount > 600000 || (hdr.indexCount % 3) != 0 ||
     hdr.boneCount == 0 || hdr.boneCount > kMaxBones ||
     hdr.texWidth == 0 || hdr.texHeight == 0 || hdr.texDataSize == 0 || hdr.texDataSize > 48u * 1024u * 1024u) {
  outError = "素體檔案參數超出範圍";
  return false;
 }
 const uint64_t expected = uint64_t(sizeof(HwbHeader)) +
                           uint64_t(hdr.boneCount) * sizeof(HwbBone) +
                           uint64_t(hdr.vertexCount) * sizeof(HwbVertex) +
                           uint64_t(hdr.indexCount) * sizeof(uint16_t) +
                           uint64_t(hdr.texDataSize);
 if (fileSize != expected) {
  outError = "素體檔案長度不符";
  return false;
 }
 out.header = hdr;
 out.bones.resize(hdr.boneCount);
 out.vertices.resize(hdr.vertexCount);
 out.indices.resize(hdr.indexCount);
 out.texBytes.resize(hdr.texDataSize);
 in.read(reinterpret_cast<char*>(out.bones.data()), std::streamsize(hdr.boneCount * sizeof(HwbBone)));
 in.read(reinterpret_cast<char*>(out.vertices.data()), std::streamsize(hdr.vertexCount * sizeof(HwbVertex)));
 in.read(reinterpret_cast<char*>(out.indices.data()), std::streamsize(hdr.indexCount * sizeof(uint16_t)));
 in.read(reinterpret_cast<char*>(out.texBytes.data()), std::streamsize(hdr.texDataSize));
 if (!in) {
  out = {};
  outError = "素體檔案讀取失敗";
  return false;
 }
 return true;
}

struct NpcBodyFrame {
 bool active = false;
 uint32_t boneCount = 0;
 std::array<float, kMaxBones * 16> skinMatrices{}; // column-major Unity/D3D11 4x4 matrices
 float skinTint[3]{1.0f, 0.96f, 0.94f};
 float rimStrength = 0.18f;
 float underwearMask = 0.f; // 1.0 = Stage 1 fitted bra & panties, 0.0 = Stage 2 full nude
};

struct NpcBodyStats {
 bool assetReady = false;
 bool faulted = false;
 uint64_t drawsRendered = 0;
 uint32_t lastVerts = 0;
 uint32_t lastIndices = 0;
};

} // namespace EaiNpcBody
