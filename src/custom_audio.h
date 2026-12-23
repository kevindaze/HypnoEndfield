#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <vector>

namespace CustomAudio {

using Json = nlohmann::json;

enum class Category : int {
 Moan = 0,
 Climax = 1,
 Oral = 2,
 OralClimax = 3,
 Wet = 4,
 Impact = 5,
 ClimaxSfx = 6,
 Count = 7
};

constexpr int VoiceCategoryCount = 4;
constexpr int SfxCategoryCount = 3;
constexpr const char* DefaultLightPackId = "builtin:default_light";
constexpr const char* DefaultDeepPackId = "builtin:default_deep";
constexpr uintmax_t MaxAudioFileBytes = 64ull * 1024ull * 1024ull;

inline bool IsVoice(Category c) {
 const int v = static_cast<int>(c);
 return v >= 0 && v < VoiceCategoryCount;
}

inline bool IsSfx(Category c) {
 const int v = static_cast<int>(c);
 return v >= VoiceCategoryCount && v < static_cast<int>(Category::Count);
}

inline int VoiceSlotIndex(Category c) {
 return IsVoice(c) ? static_cast<int>(c) : -1;
}

inline int SfxSlotIndex(Category c) {
 return IsSfx(c) ? (static_cast<int>(c) - VoiceCategoryCount) : -1;
}

inline Category CategoryFromVoiceSlot(int slot) {
 return static_cast<Category>(std::clamp(slot, 0, VoiceCategoryCount - 1));
}

inline Category CategoryFromSfxSlot(int slot) {
 return static_cast<Category>(VoiceCategoryCount + std::clamp(slot, 0, SfxCategoryCount - 1));
}

inline const char* CategoryKey(Category c) {
 switch (c) {
  case Category::Moan: return "moan";
  case Category::Climax: return "climax";
  case Category::Oral: return "oral";
  case Category::OralClimax: return "oral_climax";
  case Category::Wet: return "wet";
  case Category::Impact: return "impact";
  case Category::ClimaxSfx: return "climax_sfx";
  default: return "moan";
 }
}

inline bool CategoryFromKey(const std::string& key, Category& out) {
 for (int i = 0; i < static_cast<int>(Category::Count); ++i) {
  const auto cat = static_cast<Category>(i);
  if (key == CategoryKey(cat)) {
   out = cat;
   return true;
  }
 }
 return false;
}

inline std::string LowerAscii(std::string s) {
 for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
 return s;
}

inline bool AllowedExtension(const std::string& ext) {
 const auto lower = LowerAscii(ext);
 return lower == ".wav" || lower == ".mp3" || lower == ".m4a" || lower == ".flac" ||
        lower == ".wma" || lower == ".aac";
}

inline std::string SanitizeName(const std::string& input) {
 std::string out;
 out.reserve(std::min<size_t>(input.size(), 96));
 for (unsigned char ch : input) {
  if (ch < 0x20 || ch == 0x7F) continue;
  out.push_back(static_cast<char>(ch));
 }
 while (!out.empty() && (out.front() == ' ' || out.front() == '\t')) out.erase(out.begin());
 while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back();
 if (out.size() > 96) out.resize(96);
 return out;
}

inline std::filesystem::path PathFromUtf8(const std::string& utf8) {
 return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

inline std::string Utf8FromPath(const std::filesystem::path& path) {
 const auto u8 = path.u8string();
 return std::string(u8.begin(), u8.end());
}

struct Asset {
 std::string id;
 Category category = Category::Moan;
 std::string name;
 std::string relativePath;
 bool builtin = false;
};

struct VoicePack {
 std::string id;
 std::string name;
 std::array<std::string, VoiceCategoryCount> slots{};
 bool builtin = false;
};

class Library {
public:
 std::vector<Asset> assets;
 std::vector<VoicePack> packs;
 std::array<std::string, VoiceCategoryCount> stagingVoiceSlots{};
 std::map<std::string, std::string> characterPackBindings;
 std::array<std::string, SfxCategoryCount> activeSfx{
  "builtin:sfx:wet",
  "builtin:sfx:impact",
  "builtin:sfx:climax_sfx"
 };

 Library() { ResetToBuiltins(); }

 void ResetToBuiltins() {
  assets.clear();
  packs.clear();
  stagingVoiceSlots = {};
  characterPackBindings.clear();
  activeSfx = {"builtin:sfx:wet", "builtin:sfx:impact", "builtin:sfx:climax_sfx"};
  EnsureBuiltins();
 }

 void EnsureBuiltins() {
  const std::vector<Asset> builtinAssets{
   {"builtin:light:moan", Category::Moan, "預設・少女叫床", "light/moan.wav", true},
   {"builtin:light:climax", Category::Climax, "預設・少女高潮", "light/climax.wav", true},
   {"builtin:light:oral", Category::Oral, "預設・少女口交", "light/oral.wav", true},
   {"builtin:light:oral_climax", Category::OralClimax, "預設・少女口交高潮", "light/oral_climax.wav", true},
   {"builtin:deep:moan", Category::Moan, "預設・御姐叫床", "deep/moan.wav", true},
   {"builtin:deep:climax", Category::Climax, "預設・御姐高潮", "deep/climax.wav", true},
   {"builtin:deep:oral", Category::Oral, "預設・御姐口交", "deep/oral.wav", true},
   {"builtin:deep:oral_climax", Category::OralClimax, "預設・御姐口交高潮", "deep/oral_climax.wav", true},
   {"builtin:sfx:wet", Category::Wet, "預設・口交水聲", "mouthAudio.wav", true},
   {"builtin:sfx:impact", Category::Impact, "預設・啪啪聲", "papaAudio.wav", true},
   {"builtin:sfx:climax_sfx", Category::ClimaxSfx, "預設・射精聲", "climaxBubble.wav", true},
  };
  std::vector<Asset> userAssets;
  for (const auto& a : assets) {
   if (!a.builtin) userAssets.push_back(a);
  }
  assets = builtinAssets;
  assets.insert(assets.end(), userAssets.begin(), userAssets.end());

  const std::vector<VoicePack> builtinPacks{
   {DefaultLightPackId, "預設套組（少女）",
    {"builtin:light:moan", "builtin:light:climax", "builtin:light:oral", "builtin:light:oral_climax"}, true},
   {DefaultDeepPackId, "預設套組（御姐）",
    {"builtin:deep:moan", "builtin:deep:climax", "builtin:deep:oral", "builtin:deep:oral_climax"}, true},
  };
  std::vector<VoicePack> userPacks;
  for (const auto& p : packs) {
   if (!p.builtin) userPacks.push_back(p);
  }
  packs = builtinPacks;
  packs.insert(packs.end(), userPacks.begin(), userPacks.end());
 }

 const Asset* FindAsset(const std::string& id) const {
  if (id.empty()) return nullptr;
  for (const auto& a : assets) {
   if (a.id == id) return &a;
  }
  return nullptr;
 }

 Asset* FindAssetMut(const std::string& id) {
  if (id.empty()) return nullptr;
  for (auto& a : assets) {
   if (a.id == id) return &a;
  }
  return nullptr;
 }

 const VoicePack* FindPack(const std::string& id) const {
  if (id.empty()) return nullptr;
  for (const auto& p : packs) {
   if (p.id == id) return &p;
  }
  return nullptr;
 }

 VoicePack* FindPackMut(const std::string& id) {
  if (id.empty()) return nullptr;
  for (auto& p : packs) {
   if (p.id == id) return &p;
  }
  return nullptr;
 }

 std::vector<Asset> AssetsInCategory(Category cat) const {
  std::vector<Asset> out;
  for (const auto& a : assets) {
   if (a.category == cat) out.push_back(a);
  }
  return out;
 }

 std::string AssetNameOrMute(const std::string& id) const {
  if (const auto* a = FindAsset(id)) return a->name;
  return "";
 }

 std::string GenerateId(const char* prefix) {
  const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
   std::chrono::system_clock::now().time_since_epoch()).count();
  ++idSeq_;
  return std::string(prefix) + "_" + std::to_string(nowMs) + "_" + std::to_string(idSeq_);
 }

 std::string UploadAsset(Category category,
                         const std::filesystem::path& sourceFile,
                         const std::filesystem::path& userAudioRoot,
                         std::string& errorOut) {
  errorOut.clear();
  std::error_code ec;
  if (!std::filesystem::is_regular_file(sourceFile, ec) || ec) {
   errorOut = "找不到指定的音檔";
   return {};
  }
  const auto size = std::filesystem::file_size(sourceFile, ec);
  if (ec || size == 0 || size > MaxAudioFileBytes) {
   errorOut = "音檔大小無效（需小於 64 MB）";
   return {};
  }
  const auto ext = LowerAscii(Utf8FromPath(sourceFile.extension()));
  if (!AllowedExtension(ext)) {
   errorOut = "不支援的音訊格式（支援 WAV / MP3 / M4A / FLAC / WMA / AAC）";
   return {};
  }

  const std::string id = GenerateId("user");
  const std::filesystem::path relPath = std::filesystem::path(CategoryKey(category)) / (id + ext);
  const std::filesystem::path dstPath = userAudioRoot / relPath;
  std::filesystem::create_directories(dstPath.parent_path(), ec);
  if (ec) {
   errorOut = "無法建立自訂音效資料夾";
   return {};
  }
  std::filesystem::copy_file(sourceFile, dstPath, std::filesystem::copy_options::overwrite_existing, ec);
  if (ec) {
   errorOut = "複製音檔失敗";
   return {};
  }

  std::string displayName = SanitizeName(Utf8FromPath(sourceFile.stem()));
  if (displayName.empty()) displayName = id;

  Asset asset;
  asset.id = id;
  asset.category = category;
  asset.name = displayName;
  asset.relativePath = Utf8FromPath(relPath);
  asset.builtin = false;
  assets.push_back(std::move(asset));
  return id;
 }

 bool RenameAsset(const std::string& id, const std::string& newName) {
  auto* a = FindAssetMut(id);
  if (!a || a->builtin) return false;
  const auto clean = SanitizeName(newName);
  if (clean.empty()) return false;
  a->name = clean;
  return true;
 }

 std::vector<std::string> FindReferencingPackNames(const std::string& assetId) const {
  std::vector<std::string> names;
  if (assetId.empty()) return names;
  for (const auto& p : packs) {
   for (const auto& slot : p.slots) {
    if (slot == assetId) {
     names.push_back(p.name);
     break;
    }
   }
  }
  return names;
 }

 bool DeleteAsset(const std::string& assetId, const std::filesystem::path& userAudioRoot) {
  auto it = std::find_if(assets.begin(), assets.end(), [&](const Asset& a) { return a.id == assetId; });
  if (it == assets.end() || it->builtin) return false;

  const auto filePath = userAudioRoot / PathFromUtf8(it->relativePath);
  assets.erase(it);

  for (auto& p : packs) {
   if (p.builtin) continue;
   for (auto& s : p.slots) {
    if (s == assetId) s.clear();
   }
  }
  for (auto& s : stagingVoiceSlots) {
   if (s == assetId) s.clear();
  }
  for (auto& s : activeSfx) {
   if (s == assetId) s.clear();
  }

  if (!userAudioRoot.empty()) {
   std::error_code ec;
   std::filesystem::remove(filePath, ec);
  }
  return true;
 }

 bool ToggleStagingVoice(int voiceSlot, const std::string& assetId) {
  if (voiceSlot < 0 || voiceSlot >= VoiceCategoryCount) return false;
  const auto* a = FindAsset(assetId);
  if (!a || VoiceSlotIndex(a->category) != voiceSlot) return false;
  if (stagingVoiceSlots[static_cast<size_t>(voiceSlot)] == assetId) {
   stagingVoiceSlots[static_cast<size_t>(voiceSlot)].clear();
  } else {
   stagingVoiceSlots[static_cast<size_t>(voiceSlot)] = assetId;
  }
  return true;
 }

 std::string NextAutoPackName() const {
  std::set<std::string> used;
  for (const auto& p : packs) used.insert(p.name);
  for (int n = 1; n < 10000; ++n) {
   std::string candidate = "自訂套組 " + std::to_string(n);
   if (!used.contains(candidate)) return candidate;
  }
  return "自訂套組";
 }

 std::string CreateEmptyPack(const std::string& optionalName) {
  VoicePack pack;
  pack.id = GenerateId("pack");
  pack.name = SanitizeName(optionalName);
  if (pack.name.empty()) pack.name = NextAutoPackName();
  pack.builtin = false;
  packs.push_back(pack);
  return pack.id;
 }

 std::string CreatePackFromStaging(const std::string& optionalName) {
  VoicePack pack;
  pack.id = GenerateId("pack");
  pack.name = SanitizeName(optionalName);
  if (pack.name.empty()) pack.name = NextAutoPackName();
  for (int i = 0; i < VoiceCategoryCount; ++i) {
   const auto& id = stagingVoiceSlots[static_cast<size_t>(i)];
   const auto* a = FindAsset(id);
   if (a && VoiceSlotIndex(a->category) == i) {
    pack.slots[static_cast<size_t>(i)] = id;
   }
  }
  pack.builtin = false;
  packs.push_back(pack);
  return pack.id;
 }

 bool RenamePack(const std::string& packId, const std::string& newName) {
  auto* p = FindPackMut(packId);
  if (!p || p->builtin) return false;
  const auto clean = SanitizeName(newName);
  if (clean.empty()) return false;
  p->name = clean;
  return true;
 }

 bool DeletePack(const std::string& packId) {
  auto it = std::find_if(packs.begin(), packs.end(), [&](const VoicePack& p) { return p.id == packId; });
  if (it == packs.end() || it->builtin) return false;
  packs.erase(it);
  for (auto& [roleId, boundPackId] : characterPackBindings) {
   if (boundPackId == packId) boundPackId.clear();
  }
  return true;
 }

 bool SetPackSlot(const std::string& packId, int voiceSlot, const std::string& assetId) {
  if (voiceSlot < 0 || voiceSlot >= VoiceCategoryCount) return false;
  auto* p = FindPackMut(packId);
  if (!p || p->builtin) return false;
  if (assetId.empty()) {
   p->slots[static_cast<size_t>(voiceSlot)].clear();
   return true;
  }
  const auto* a = FindAsset(assetId);
  if (!a || VoiceSlotIndex(a->category) != voiceSlot) return false;
  p->slots[static_cast<size_t>(voiceSlot)] = assetId;
  return true;
 }

 std::string ResolvedPackIdForCharacter(const std::string& roleId) const {
  if (roleId.empty()) return DefaultLightPackId;
  auto it = characterPackBindings.find(roleId);
  if (it == characterPackBindings.end()) return DefaultLightPackId;
  if (it->second.empty()) return {};
  return FindPack(it->second) ? it->second : std::string{};
 }

 bool ToggleCharacterPack(const std::string& roleId, const std::string& packId) {
  if (roleId.empty() || !FindPack(packId)) return false;
  const auto current = ResolvedPackIdForCharacter(roleId);
  if (current == packId) {
   characterPackBindings[roleId] = "";
  } else {
   characterPackBindings[roleId] = packId;
  }
  return true;
 }

 bool ToggleActiveSfx(int sfxSlot, const std::string& assetId) {
  if (sfxSlot < 0 || sfxSlot >= SfxCategoryCount) return false;
  const auto* a = FindAsset(assetId);
  if (!a || SfxSlotIndex(a->category) != sfxSlot) return false;
  auto& cur = activeSfx[static_cast<size_t>(sfxSlot)];
  if (cur == assetId) cur.clear();
  else cur = assetId;
  return true;
 }

 std::string ResolveVoiceAssetId(const std::string& roleId, int voiceSlot) const {
  if (voiceSlot < 0 || voiceSlot >= VoiceCategoryCount) return {};
  const auto packId = ResolvedPackIdForCharacter(roleId);
  const auto* pack = FindPack(packId);
  if (!pack) return {};
  const auto& assetId = pack->slots[static_cast<size_t>(voiceSlot)];
  const auto* asset = FindAsset(assetId);
  return (asset && VoiceSlotIndex(asset->category) == voiceSlot) ? assetId : std::string{};
 }

 std::string ResolveSfxAssetId(int sfxSlot) const {
  if (sfxSlot < 0 || sfxSlot >= SfxCategoryCount) return {};
  const auto& assetId = activeSfx[static_cast<size_t>(sfxSlot)];
  const auto* asset = FindAsset(assetId);
  return (asset && SfxSlotIndex(asset->category) == sfxSlot) ? assetId : std::string{};
 }

 std::filesystem::path ResolveAssetPath(const std::string& assetId,
                                        const std::filesystem::path& builtinAudioRoot,
                                        const std::filesystem::path& userAudioRoot) const {
  const auto* a = FindAsset(assetId);
  if (!a || a->relativePath.empty()) return {};
  const auto& root = a->builtin ? builtinAudioRoot : userAudioRoot;
  if (root.empty()) return {};
  return root / PathFromUtf8(a->relativePath);
 }

 std::filesystem::path ResolveVoicePath(const std::string& roleId,
                                        int voiceSlot,
                                        const std::filesystem::path& builtinAudioRoot,
                                        const std::filesystem::path& userAudioRoot) const {
  return ResolveAssetPath(ResolveVoiceAssetId(roleId, voiceSlot), builtinAudioRoot, userAudioRoot);
 }

 std::filesystem::path ResolveSfxPath(int sfxSlot,
                                      const std::filesystem::path& builtinAudioRoot,
                                      const std::filesystem::path& userAudioRoot) const {
  return ResolveAssetPath(ResolveSfxAssetId(sfxSlot), builtinAudioRoot, userAudioRoot);
 }

 Json Encode() const {
  Json userAssets = Json::array();
  for (const auto& a : assets) {
   if (a.builtin) continue;
   userAssets.push_back({
    {"id", a.id},
    {"category", CategoryKey(a.category)},
    {"name", a.name},
    {"path", a.relativePath}
   });
  }
  Json userPacks = Json::array();
  for (const auto& p : packs) {
   if (p.builtin) continue;
   userPacks.push_back({
    {"id", p.id},
    {"name", p.name},
    {"slots", {
     {"moan", p.slots[0]},
     {"climax", p.slots[1]},
     {"oral", p.slots[2]},
     {"oral_climax", p.slots[3]}
    }}
   });
  }
  return Json{
   {"schema", 1},
   {"assets", std::move(userAssets)},
   {"packs", std::move(userPacks)},
   {"staging", {
    {"moan", stagingVoiceSlots[0]},
    {"climax", stagingVoiceSlots[1]},
    {"oral", stagingVoiceSlots[2]},
    {"oral_climax", stagingVoiceSlots[3]}
   }},
   {"character_bindings", characterPackBindings},
   {"active_sfx", {
    {"wet", activeSfx[0]},
    {"impact", activeSfx[1]},
    {"climax_sfx", activeSfx[2]}
   }}
  };
 }

 void Decode(const Json& data, const std::filesystem::path& userAudioRoot = {}) {
  ResetToBuiltins();
  if (!data.is_object()) return;

  if (data.contains("assets") && data["assets"].is_array()) {
   std::set<std::string> seen;
   for (const auto& a : assets) seen.insert(a.id);
   for (const auto& item : data["assets"]) {
    if (!item.is_object()) continue;
    const auto id = item.value("id", std::string{});
    const auto catKey = item.value("category", std::string{});
    const auto name = SanitizeName(item.value("name", std::string{}));
    const auto rel = item.value("path", std::string{});
    Category cat = Category::Moan;
    if (id.empty() || seen.contains(id) || !CategoryFromKey(catKey, cat) || rel.empty()) continue;
    if (!userAudioRoot.empty()) {
     std::error_code ec;
     if (!std::filesystem::is_regular_file(userAudioRoot / PathFromUtf8(rel), ec) || ec) continue;
    }
    seen.insert(id);
    assets.push_back({id, cat, name.empty() ? id : name, rel, false});
   }
  }

  auto validSlotAsset = [&](const std::string& id, Category cat) -> std::string {
   const auto* a = FindAsset(id);
   return (a && a->category == cat) ? id : std::string{};
  };

  if (data.contains("packs") && data["packs"].is_array()) {
   std::set<std::string> seen;
   for (const auto& p : packs) seen.insert(p.id);
   for (const auto& item : data["packs"]) {
    if (!item.is_object()) continue;
    const auto id = item.value("id", std::string{});
    const auto name = SanitizeName(item.value("name", std::string{}));
    if (id.empty() || seen.contains(id)) continue;
    VoicePack pack;
    pack.id = id;
    pack.name = name.empty() ? NextAutoPackName() : name;
    pack.builtin = false;
    if (item.contains("slots") && item["slots"].is_object()) {
     const auto& s = item["slots"];
     pack.slots[0] = validSlotAsset(s.value("moan", std::string{}), Category::Moan);
     pack.slots[1] = validSlotAsset(s.value("climax", std::string{}), Category::Climax);
     pack.slots[2] = validSlotAsset(s.value("oral", std::string{}), Category::Oral);
     pack.slots[3] = validSlotAsset(s.value("oral_climax", std::string{}), Category::OralClimax);
    }
    seen.insert(id);
    packs.push_back(std::move(pack));
   }
  }

  if (data.contains("staging") && data["staging"].is_object()) {
   const auto& s = data["staging"];
   stagingVoiceSlots[0] = validSlotAsset(s.value("moan", std::string{}), Category::Moan);
   stagingVoiceSlots[1] = validSlotAsset(s.value("climax", std::string{}), Category::Climax);
   stagingVoiceSlots[2] = validSlotAsset(s.value("oral", std::string{}), Category::Oral);
   stagingVoiceSlots[3] = validSlotAsset(s.value("oral_climax", std::string{}), Category::OralClimax);
  }

  if (data.contains("character_bindings") && data["character_bindings"].is_object()) {
   for (auto it = data["character_bindings"].begin(); it != data["character_bindings"].end(); ++it) {
    if (!it.value().is_string()) continue;
    const auto packId = it.value().get<std::string>();
    if (packId.empty() || FindPack(packId)) {
     characterPackBindings[it.key()] = packId;
    } else {
     characterPackBindings[it.key()] = "";
    }
   }
  }

  if (data.contains("active_sfx") && data["active_sfx"].is_object()) {
   const auto& s = data["active_sfx"];
   if (s.contains("wet") && s["wet"].is_string())
    activeSfx[0] = validSlotAsset(s["wet"].get<std::string>(), Category::Wet);
   if (s.contains("impact") && s["impact"].is_string())
    activeSfx[1] = validSlotAsset(s["impact"].get<std::string>(), Category::Impact);
   if (s.contains("climax_sfx") && s["climax_sfx"].is_string())
    activeSfx[2] = validSlotAsset(s["climax_sfx"].get<std::string>(), Category::ClimaxSfx);
  }
 }

 bool Save(const std::filesystem::path& file) const {
  if (file.empty()) return false;
  try {
   std::filesystem::create_directories(file.parent_path());
   auto temp = file;
   temp += L".tmp";
   std::ofstream out(temp, std::ios::binary | std::ios::trunc);
   out << Encode().dump(2);
   out.flush();
   if (!out.good()) return false;
   out.close();
   std::error_code ec;
   std::filesystem::rename(temp, file, ec);
   if (ec) {
    std::filesystem::copy_file(temp, file, std::filesystem::copy_options::overwrite_existing, ec);
    std::error_code rmEc;
    std::filesystem::remove(temp, rmEc);
    if (ec) return false;
   }
   return true;
  } catch (...) {
   return false;
  }
 }

 bool Load(const std::filesystem::path& file, const std::filesystem::path& userAudioRoot = {}) {
  ResetToBuiltins();
  if (file.empty()) return false;
  try {
   std::error_code ec;
   if (!std::filesystem::is_regular_file(file, ec) || ec) return false;
   std::ifstream in(file, std::ios::binary);
   if (!in.good()) return false;
   const auto data = Json::parse(in);
   Decode(data, userAudioRoot);
   return true;
  } catch (...) {
   ResetToBuiltins();
   return false;
  }
 }

private:
 uint64_t idSeq_ = 0;
};

} // namespace CustomAudio
