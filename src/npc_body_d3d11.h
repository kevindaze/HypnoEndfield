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
constexpr char kMagicV2[4]{'H', 'W', 'B', '2'};
constexpr uint32_t kTexFmtBC1Srgb = 10;
constexpr uint32_t kTexFmtBC7Srgb = 99;

#pragma pack(push, 1)
struct HwbHeader {
 char magic[4]{};
 uint32_t vertexCount = 0;
 uint32_t indexCount = 0;
 uint32_t boneCount = 0;
 uint32_t texWidth = 0;
 uint32_t texHeight = 0;
 uint32_t texFormat = 0; // 10 = BC1_UNORM_SRGB, 99 = BC7_UNORM_SRGB
 uint32_t texDataSize = 0;
 float neckY = 1.12f;
 float hipY = 0.80f;
 float maxY = 1.19f;
 float reserved = 0.f;
};

struct HwbHeaderV2 {
 char magic[4]{};
 uint32_t vertexCount = 0;
 uint32_t indexCount = 0;
 uint32_t boneCount = 0;
 uint32_t texWidth = 0;
 uint32_t texHeight = 0;
 uint32_t texFormat = 0; // 10 = BC1_UNORM_SRGB, 99 = BC7_UNORM_SRGB
 uint32_t texDataSize = 0;
 float neckY = 1.415f;
 float hipY = 0.940f;
 float maxY = 1.475f;
 uint32_t flags = 0; // bit0 = Perlica neutral skin, bit1 = measured orifices
 float vulvaPos[3]{0.f, 0.9235f, 0.0248f};
 float cleavagePos[3]{0.f, 1.2607f, 0.1068f};
 float mouthRefY = 1.505f;
 float pelvisY = 0.940f;
 float spine2Y = 1.245f;
 float headY = 1.465f;
 float baseSkinLin[3]{0.7379f, 0.5647f, 0.4564f};
 float armRestDropDeg = 50.53f;
 uint32_t pad[2]{0, 0};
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
static_assert(sizeof(HwbHeaderV2) == 112, "HwbHeaderV2 size mismatch");
static_assert(sizeof(HwbBone) == 60, "HwbBone size mismatch");
static_assert(sizeof(HwbVertex) == 52, "HwbVertex size mismatch");

struct HwbAsset {
 HwbHeader header{};
 bool isV2 = false;
 float vulvaPos[3]{0.f, 0.6644f, 0.0066f};
 float cleavagePos[3]{0.f, 0.9586f, 0.0886f};
 float pelvisY = 0.801f;
 float spine2Y = 0.930f;
 float headY = 1.163f;
 float baseSkinLin[3]{0.77f, 0.40f, 0.28f};
 float armRestDropDeg = 0.f;
 std::vector<HwbBone> bones;
 std::vector<HwbVertex> vertices;
 std::vector<uint16_t> indices;
 std::vector<uint32_t> indices32;
 std::vector<uint8_t> texBytes;
 bool Valid() const {
  const bool idxOk = isV2 ? !indices32.empty() : !indices.empty();
  return header.vertexCount > 0 && header.indexCount >= 3 && header.boneCount > 0 &&
         header.boneCount <= kMaxBones && !vertices.empty() && idxOk;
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
 char magic[4]{};
 in.read(magic, 4);
 if (!in) {
  outError = "素體檔案標頭讀取失敗";
  return false;
 }
 in.seekg(0, std::ios::beg);

 if (std::memcmp(magic, kMagicV2, 4) == 0) {
  if (fileSize < sizeof(HwbHeaderV2)) {
   outError = "HWB2 檔案過短";
   return false;
  }
  HwbHeaderV2 h2{};
  in.read(reinterpret_cast<char*>(&h2), sizeof(h2));
  if (!in || h2.vertexCount == 0 || h2.vertexCount > 250000 ||
      h2.indexCount < 3 || h2.indexCount > 750000 || (h2.indexCount % 3) != 0 ||
      h2.boneCount == 0 || h2.boneCount > kMaxBones ||
      h2.texWidth == 0 || h2.texHeight == 0 || h2.texDataSize == 0 || h2.texDataSize > 48u * 1024u * 1024u) {
   outError = "HWB2 檔案參數超出範圍";
   return false;
  }
  const uint64_t expected = uint64_t(sizeof(HwbHeaderV2)) +
                            uint64_t(h2.boneCount) * sizeof(HwbBone) +
                            uint64_t(h2.vertexCount) * sizeof(HwbVertex) +
                            uint64_t(h2.indexCount) * sizeof(uint32_t) +
                            uint64_t(h2.texDataSize);
  if (fileSize != expected) {
   outError = "HWB2 檔案長度不符";
   return false;
  }
  out.isV2 = true;
  std::memcpy(out.header.magic, h2.magic, 4);
  out.header.vertexCount = h2.vertexCount;
  out.header.indexCount = h2.indexCount;
  out.header.boneCount = h2.boneCount;
  out.header.texWidth = h2.texWidth;
  out.header.texHeight = h2.texHeight;
  out.header.texFormat = h2.texFormat;
  out.header.texDataSize = h2.texDataSize;
  out.header.neckY = h2.neckY;
  out.header.hipY = h2.hipY;
  out.header.maxY = h2.maxY;
  std::memcpy(out.vulvaPos, h2.vulvaPos, sizeof(out.vulvaPos));
  std::memcpy(out.cleavagePos, h2.cleavagePos, sizeof(out.cleavagePos));
  out.pelvisY = h2.pelvisY;
  out.spine2Y = h2.spine2Y;
  out.headY = h2.headY;
  std::memcpy(out.baseSkinLin, h2.baseSkinLin, sizeof(out.baseSkinLin));
  out.armRestDropDeg = h2.armRestDropDeg;
  out.bones.resize(h2.boneCount);
  out.vertices.resize(h2.vertexCount);
  out.indices32.resize(h2.indexCount);
  out.texBytes.resize(h2.texDataSize);
  in.read(reinterpret_cast<char*>(out.bones.data()), std::streamsize(h2.boneCount * sizeof(HwbBone)));
  in.read(reinterpret_cast<char*>(out.vertices.data()), std::streamsize(h2.vertexCount * sizeof(HwbVertex)));
  in.read(reinterpret_cast<char*>(out.indices32.data()), std::streamsize(h2.indexCount * sizeof(uint32_t)));
  in.read(reinterpret_cast<char*>(out.texBytes.data()), std::streamsize(h2.texDataSize));
  if (!in) {
   out = {};
   outError = "HWB2 檔案讀取失敗";
   return false;
  }
  return true;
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
 out.isV2 = false;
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
 float skinTint[3]{1.0f, 0.96f, 0.94f};            // For HWB2: target linear NPC skin RGB!
 float skinBase[3]{0.7379f, 0.5647f, 0.4564f};     // For HWB2: source neutral Perlica linear skin RGB
 float bodyMode = 0.f;                             // 0.0 = HWB1 Kikyo, 1.0 = HWB2 Perlica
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
