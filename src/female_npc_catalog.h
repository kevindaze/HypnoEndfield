#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace FemaleNpcCatalog {

inline std::string ToLower(std::string_view sv) {
 std::string out;
 out.reserve(sv.size());
 for (unsigned char c : sv) out += char(std::tolower(c));
 return out;
}

// Strict reject list for props, FX, meshes, and non-NPC child objects (e.g. Mesh_all).
inline bool IsRejectedObjectName(std::string_view lower) {
 static constexpr const char* kReject[]{
  "mesh_all", "p_anm_", "machine", "p_fx", "fx_", "_fx", "vfx", "eff_",
  "ptc_", "particle", "decal", "shadow", "weapon", "bullet", "proj_",
  "hit_", "canvas", "camera", "grass", "tree", "bush", "rock", "cloud",
  "water", "sky", "fog", "light", "probe", "volume", "ui_", "headlabel",
  "postmodel", "dummy", "collider",
  // Child part/accessory meshes (verified live: P_npc_girl_ear_*, P_npc_girl_face_*, data_npc_accessory_*)
  "accessory", "_face_", "_ear_", "_hair_", "_tail_", "_hs_", "_cloth_", "_body_",
  "_static", "_variant"
 };
 for (const char* r : kReject) {
  if (lower.find(r) != std::string_view::npos) return true;
 }
 return false;
}

// Male NPC tokens observed/expected in Endfield NPC naming conventions.
inline bool HasMaleNpcToken(std::string_view lower) {
 static constexpr const char* kMale[]{
  "_gent_", "_man_", "_male_", "_boy_", "_uncle_", "_oldman_",
  "_muscle_", "_fat_", "_bro_", "_guy_", "_dad_", "_sir_",
  "npc_gent", "npc_man", "npc_male", "npc_boy", "npc_uncle", "npc_oldman",
  "endminm"
 };
 for (const char* m : kMale) {
  if (lower.find(m) != std::string_view::npos) return true;
 }
 return false;
}

// Female NPC archetype tokens (verified live on Valley IV: npc_lady_efstaff_a_01/04, npc_tpl_lady_efengineer_a_05).
inline bool HasFemaleNpcToken(std::string_view lower) {
 static constexpr const char* kFemale[]{
  "_lady_", "_girl_", "_woman_", "_female_", "_loli_", "_miss_",
  "_sis_", "_maid_", "_nurse_", "_idol_",
  "npc_lady", "npc_girl", "npc_woman", "npc_female", "npc_loli",
  "npc_tpl_lady", "npc_tpl_girl", "npc_tpl_woman", "npc_tpl_loli"
 };
 for (const char* f : kFemale) {
  if (lower.find(f) != std::string_view::npos) return true;
 }
 return false;
}

// Strict check: ONLY returns true for genuine female street/story NPC root GameObjects.
// Never matches Mesh_all, FX objects, props, machines, or male NPCs.
inline bool IsFemaleNpcName(std::string_view rawName) {
 const std::string lower = ToLower(rawName);
 if (lower.empty()) return false;
 // Real Endfield street/Valley IV NPC roots strictly begin with "npc_" (e.g. npc_lady_efstaff_a_04, npc_tpl_girl_efscholar_a_07).
 if (!lower.starts_with("npc_")) return false;
 if (IsRejectedObjectName(lower)) return false;
 if (HasMaleNpcToken(lower)) return false;
 return HasFemaleNpcToken(lower);
}

// Formats a clean Chinese display label for a female NPC while preserving its suffix id for clarity.
inline std::string DisplayNameZh(std::string_view rawName) {
 std::string s(rawName);
 if (const auto clonePos = s.find("(Clone)"); clonePos != std::string::npos) s.resize(clonePos);
 while (!s.empty() && (s.back() == ' ' || s.back() == '_')) s.pop_back();
 const std::string lower = ToLower(s);

 const char* role = "女性NPC";
 if (lower.find("efstaff") != std::string::npos) role = "女職員";
 else if (lower.find("efengineer") != std::string::npos) role = "女工程師";
 else if (lower.find("efscholar") != std::string::npos) role = "女學者";
 else if (lower.find("efguard") != std::string::npos || lower.find("security") != std::string::npos) role = "女警衛";
 else if (lower.find("research") != std::string::npos || lower.find("scientist") != std::string::npos || lower.find("doctor") != std::string::npos) role = "女研究員";
 else if (lower.find("worker") != std::string::npos) role = "女工人";
 else if (lower.find("vendor") != std::string::npos || lower.find("merchant") != std::string::npos || lower.find("shop") != std::string::npos) role = "女店員";
 else if (lower.find("student") != std::string::npos) role = "女學生";
 else if (lower.find("maid") != std::string::npos) role = "女僕";
 else if (lower.find("nurse") != std::string::npos) role = "女護士";
 else if (lower.find("civil") != std::string::npos || lower.find("citizen") != std::string::npos || lower.find("resident") != std::string::npos) role = "女市民";
 else if (lower.find("_loli_") != std::string::npos || lower.find("_girl_") != std::string::npos) role = "少女NPC";

 // Extract short trailing id (e.g. a_01 / a_05) when present
 std::string suffix;
 if (s.size() >= 4) {
  const auto p = s.rfind('_');
  if (p != std::string::npos && p > 0) {
   const auto p2 = s.rfind('_', p - 1);
   const size_t start = (p2 != std::string::npos && (s.size() - p2) <= 7) ? p2 + 1 : p + 1;
   suffix = s.substr(start);
  }
 }
 if (!suffix.empty() && suffix.size() <= 8) {
  return std::string(role) + " " + suffix;
 }
 return role;
}

} // namespace FemaleNpcCatalog
