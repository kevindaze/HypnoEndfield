#pragma once
#include "efmi_bridge.h"
#include "efmi_ini_eval.h"
#include "external_mesh.h"
#include "pose_math.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ClothPull {

using Vec3 = PoseMath::Vector3;

struct Mat4 {
 std::array<float, 16> m{
  1, 0, 0, 0,
  0, 1, 0, 0,
  0, 0, 1, 0,
  0, 0, 0, 1
 };
 static Mat4 FromRaw(const float* p) {
  Mat4 out{};
  if (p) std::copy(p, p + 16, out.m.begin());
  return out;
 }
};

inline Vec3 Add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 Sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 Scale(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float LengthSq(Vec3 a) { return Dot(a, a); }
inline float Length(Vec3 a) { return std::sqrt(LengthSq(a)); }
using PoseMath::Finite;

inline Vec3 TransformPoint(const Mat4& mat, Vec3 p) {
 const auto& m = mat.m;
 return {
  m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
  m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
  m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]
 };
}

inline Vec3 TransformVector(const Mat4& mat, Vec3 v) {
 const auto& m = mat.m;
 return {
  m[0] * v.x + m[4] * v.y + m[8] * v.z,
  m[1] * v.x + m[5] * v.y + m[9] * v.z,
  m[2] * v.x + m[6] * v.y + m[10] * v.z
 };
}

inline bool InvertAffine(const Mat4& in, Mat4& out) {
 const auto& m = in.m;
 const float a00 = m[0], a01 = m[4], a02 = m[8];
 const float a10 = m[1], a11 = m[5], a12 = m[9];
 const float a20 = m[2], a21 = m[6], a22 = m[10];

 const float c00 = a11 * a22 - a12 * a21;
 const float c01 = -(a10 * a22 - a12 * a20);
 const float c02 = a10 * a21 - a11 * a20;
 const float c10 = -(a01 * a22 - a02 * a21);
 const float c11 = a00 * a22 - a02 * a20;
 const float c12 = -(a00 * a21 - a01 * a20);
 const float c20 = a01 * a12 - a02 * a11;
 const float c21 = -(a00 * a12 - a02 * a10);
 const float c22 = a00 * a11 - a01 * a10;

 const float det = a00 * c00 + a01 * c01 + a02 * c02;
 if (!std::isfinite(det) || std::abs(det) < 1e-8f) return false;
 const float invDet = 1.0f / det;

 out = {};
 out.m[0] = c00 * invDet; out.m[4] = c10 * invDet; out.m[8]  = c20 * invDet;
 out.m[1] = c01 * invDet; out.m[5] = c11 * invDet; out.m[9]  = c21 * invDet;
 out.m[2] = c02 * invDet; out.m[6] = c12 * invDet; out.m[10] = c22 * invDet;
 const Vec3 t{m[12], m[13], m[14]};
 const Vec3 invT = Scale(TransformVector(out, t), -1.0f);
 out.m[12] = invT.x; out.m[13] = invT.y; out.m[14] = invT.z;
 out.m[3] = out.m[7] = out.m[11] = 0.0f;
 out.m[15] = 1.0f;
 return Finite(invT);
}

// Exact inverse of BoneGizmo::ProjectPoint at a given view-space depth (> 0).
inline bool UnprojectAtDepth(const float* viewM,
                             const float* projM,
                             float normX,
                             float normY,
                             float depth,
                             Vec3& outWorld) {
 if (!viewM || !projM) return false;
 if (!std::isfinite(depth) || depth <= 0.02f || depth > 80.f) return false;
 if (std::abs(projM[0]) < 1e-5f || std::abs(projM[5]) < 1e-5f) return false;
 const float ndcX = normX * 2.0f - 1.0f;
 const float ndcY = 1.0f - normY * 2.0f;
 const float vz = -depth;
 const float cw = projM[11] * vz + projM[15];
 if (!std::isfinite(cw) || cw <= 1e-5f) return false;
 const float vx = (ndcX * cw - projM[8] * vz - projM[12]) / projM[0];
 const float vy = (ndcY * cw - projM[9] * vz - projM[13]) / projM[5];
 Mat4 viewMat = Mat4::FromRaw(viewM), invView{};
 if (!InvertAffine(viewMat, invView)) return false;
 outWorld = TransformPoint(invView, {vx, vy, vz});
 return Finite(outWorld);
}

inline bool IsNonClothingControl(const std::string& binding) {
 std::string key = EfmiBridge::Lower(binding);
 if (!key.empty() && key[0] == '$') key.erase(0, 1);
 static const std::set<std::string> exactExclude{
  "bodysize", "body_size", "body_set", "breasts", "breast", "boobs",
  "pregnant", "hair", "ears", "tail", "pubes", "ink", "tattoo", "censor", "variant",
  "swimsuitcolor", "color", "skin", "face", "eye", "eyes", "mouth", "thighs",
  "small_body", "small_hair", "small_ears", "big_body", "big_hair", "big_ears",
  "bodywriting", "cowprint", "crotch", "nipples", "nipple"
 };
 if (exactExclude.contains(key)) return true;
 if (key.find("color") != std::string::npos || key.find("bodysize") != std::string::npos ||
     key.find("body_size") != std::string::npos || key.find("breast") != std::string::npos ||
     key.find("boob") != std::string::npos || key.find("censor") != std::string::npos ||
     key.find("pregnant") != std::string::npos || key.find("pubes") != std::string::npos ||
     key.find("variant") != std::string::npos || key.find("futa") != std::string::npos ||
     key.find("penis") != std::string::npos || key.find("dick") != std::string::npos) {
  return true;
 }
 return false;
}

inline bool IsPureNudeMeshName(const std::string& meshName) {
 const std::string lower = EfmiBridge::Lower(meshName);
 if (lower.find("nude") == std::string::npos) return false;
 static const char* kClothedTokens[]{
  "bikini", "thong", "panties", "panty", "vanilla", "cleavage", "leotard",
  "corset", "dress", "shirt", "bra", "skirt", "suit", "cloth", "vest",
  "hood", "jacket", "pants", "top", "bottom", "underwear", "lingerie",
  "apron", "robe", "coat", "gown", "cloak", "gloves", "sleeve"
 };
 for (const char* tok : kClothedTokens) {
  if (lower.find(tok) != std::string::npos) return false;
 }
 return true;
}

inline std::string PrettyGarmentName(const EfmiBridge::Control& ctrl, const std::vector<std::string>& meshNames) {
 std::string name = EfmiBridge::Trim(ctrl.name);
 if (!name.empty() && name[0] == '$') name.erase(0, 1);
 const auto lower = EfmiBridge::Lower(name);
 if (lower.starts_with("swapvar_toggle_") || lower.starts_with("swapvar")) {
  for (const auto& mn : meshNames) {
   const auto clean = EfmiBridge::MeshLabel(mn);
   if (!clean.empty()) return clean;
  }
 }
 if (!name.empty()) {
  std::replace(name.begin(), name.end(), '_', ' ');
  return name;
 }
 return meshNames.empty() ? ctrl.binding : EfmiBridge::MeshLabel(meshNames.front());
}

struct GarmentGroup {
 int modIndex = -1;
 std::string modSpace;
 std::string modName;
 std::string controlBinding;
 std::string displayName;
 std::set<int> showValues;
 float hideValue = 0.0f;
 float originalValue = 0.0f;
 float currentValue = 0.0f;
 // Optional [Key*] gate condition (e.g. $corset == 2 for $body_corset, $vest == 3 for $chest_vest3).
 std::string gateVar;
 int gateValue = 0;
 bool gateNotEq = false;
 std::vector<int> meshIndices;
};

struct FlagRule {
 std::string controlVar;
 std::set<int> showValues;
 bool negated = false;
};

struct KeyGate {
 std::string gateVar;
 int gateValue = 0;
 bool gateNotEq = false;
};

inline std::vector<GarmentGroup> ExtractModGarments(int modIndex,
                                                    const EfmiBridge::Mod& mod,
                                                    const std::string& iniContent) {
 std::map<std::string, const EfmiBridge::Control*> persistByLower;
 for (const auto& c : mod.controls) {
  if (!c.integer) continue;
  if (IsNonClothingControl(c.binding)) continue;
  persistByLower[EfmiBridge::Lower(c.binding)] = &c;
 }
 if (persistByLower.empty()) return {};

 // Parse toggle assignment rules from CommandList* sections and [Key*] gate conditions:
 // Pattern A: $draw_flag = ($var == 0)  or  ($var != 1)
 // Pattern B: if $var == 1 ... elif / else if $var == 2 ... else ... $draw_flag = 1 ... endif
 std::map<std::string, FlagRule> flagRules;
 std::map<std::string, KeyGate> keyGates;
 {
  std::istringstream in(iniContent);
  std::string line, section;
  struct CondEntry {
   std::string varLower;
   int val = 0;
   bool isNotEq = false;
   bool isElse = false;
   bool valid = false;
   std::set<int> seenVals;
  };
  std::vector<CondEntry> condStack;
  static const std::regex reAssignExpr(R"(^(\$[A-Za-z_][A-Za-z_0-9]*)\s*=\s*\(?\s*(\$[A-Za-z_][A-Za-z_0-9]*)\s*(==|!=)\s*([-+]?\d+)\s*\)?$)", std::regex::icase);
  static const std::regex reAssignConst(R"(^(\$[A-Za-z_][A-Za-z_0-9]*)\s*=\s*([-+]?\d+)\s*$)", std::regex::icase);
  static const std::regex reIfCond(R"(^(?:if|elif|else\s+if)\s+(\$[A-Za-z_][A-Za-z_0-9]*)\s*(==|!=)\s*([-+]?\d+))", std::regex::icase);
  static const std::regex reVarCond(R"((\$[A-Za-z_][A-Za-z_0-9]*)\s*(==|!=)\s*([-+]?\d+))", std::regex::icase);
  static const std::regex reKeyAssign(R"(^(\$[A-Za-z_][A-Za-z_0-9]*)\s*=)");
  bool inRuleSection = false;
  bool inKeySection = false;
  std::optional<KeyGate> currentKeyGate;
  while (std::getline(in, line)) {
   line = EfmiBridge::Trim(line);
   if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
   if (auto semi = line.find(';'); semi != line.npos) line = EfmiBridge::Trim(line.substr(0, semi));
   if (line.empty()) continue;
   if (line.starts_with("[")) {
    section = EfmiBridge::Lower(line);
    condStack.clear();
    inKeySection = section.starts_with("[key");
    currentKeyGate.reset();
    inRuleSection = section.starts_with("[commandlist") &&
                    section.find("commandlist_draw") == section.npos &&
                    section.find("registermod") == section.npos &&
                    section.find("texture") == section.npos &&
                    section.find("maps") == section.npos;
    continue;
   }
   std::smatch m;
   const auto lowLine = EfmiBridge::Lower(line);
   if (inKeySection) {
    if (lowLine.starts_with("condition")) {
     for (auto it = std::sregex_iterator(line.begin(), line.end(), reVarCond);
          it != std::sregex_iterator(); ++it) {
      const auto gv = EfmiBridge::Lower((*it)[1].str());
      if (gv == "$object_detected" || gv == "$mod_enabled") continue;
      if (!persistByLower.contains(gv)) continue;
      try {
       currentKeyGate = KeyGate{gv, std::stoi((*it)[3].str()), (*it)[2].str() == "!="};
       break;
      } catch (...) {}
     }
    } else if (currentKeyGate && std::regex_search(line, m, reKeyAssign)) {
     const auto targetVar = EfmiBridge::Lower(m[1].str());
     if (persistByLower.contains(targetVar) && targetVar != currentKeyGate->gateVar) {
      keyGates[targetVar] = *currentKeyGate;
     }
    }
    continue;
   }
   if (!inRuleSection) continue;
   if (lowLine.starts_with("if ")) {
    CondEntry ce{};
    if (std::regex_search(line, m, reIfCond)) {
     ce.varLower = EfmiBridge::Lower(m[1].str());
     ce.isNotEq = (m[2].str() == "!=");
     try {
      ce.val = std::stoi(m[3].str());
      ce.valid = true;
      if (!ce.isNotEq) ce.seenVals.insert(ce.val);
     } catch (...) {}
    }
    condStack.push_back(std::move(ce));
    continue;
   }
   if (lowLine.starts_with("elif ") || lowLine.starts_with("else if ")) {
    CondEntry ce{};
    if (!condStack.empty()) {
     ce.seenVals = condStack.back().seenVals;
     condStack.pop_back();
    }
    if (std::regex_search(line, m, reIfCond)) {
     const auto nextVar = EfmiBridge::Lower(m[1].str());
     if (!ce.seenVals.empty() && !nextVar.empty()) {
      ce.varLower = nextVar;
     } else {
      ce.varLower = nextVar;
     }
     ce.isNotEq = (m[2].str() == "!=");
     try {
      ce.val = std::stoi(m[3].str());
      ce.valid = true;
      if (!ce.isNotEq) ce.seenVals.insert(ce.val);
     } catch (...) {}
    }
    condStack.push_back(std::move(ce));
    continue;
   }
   if (lowLine == "else") {
    if (!condStack.empty()) {
     auto& top = condStack.back();
     if (!top.varLower.empty() && !top.seenVals.empty()) {
      top.isElse = true;
      top.valid = true;
     } else {
      top.valid = false;
     }
    }
    continue;
   }
   if (lowLine == "endif") {
    if (!condStack.empty()) condStack.pop_back();
    continue;
   }
   if (std::regex_match(line, m, reAssignExpr)) {
    const auto flagLower = EfmiBridge::Lower(m[1].str());
    const auto varLower = EfmiBridge::Lower(m[2].str());
    if (persistByLower.contains(varLower)) {
     try {
      const int v = std::stoi(m[4].str());
      auto& rule = flagRules[flagLower];
      rule.controlVar = varLower;
      rule.negated = (m[3].str() == "!=");
      rule.showValues.insert(v);
     } catch (...) {}
    }
    continue;
   }
   if (std::regex_match(line, m, reAssignConst) && !condStack.empty()) {
    const auto flagLower = EfmiBridge::Lower(m[1].str());
    int assigned = 0;
    try { assigned = std::stoi(m[2].str()); } catch (...) { continue; }
    if (assigned == 1) {
     // Find innermost valid persist condition on stack.
     for (auto it = condStack.rbegin(); it != condStack.rend(); ++it) {
      if (it->valid && persistByLower.contains(it->varLower)) {
       const auto* ctrl = persistByLower.at(it->varLower);
       auto& rule = flagRules[flagLower];
       if (rule.controlVar.empty() || rule.controlVar == it->varLower) {
        rule.controlVar = it->varLower;
        if (it->isElse) {
         rule.negated = false;
         const int lo = static_cast<int>(std::floor(ctrl->low));
         const int hi = static_cast<int>(std::ceil(ctrl->high));
         for (int v = lo; v <= hi && rule.showValues.size() < 64; ++v) {
          if (!it->seenVals.contains(v)) rule.showValues.insert(v);
         }
        } else {
         rule.negated = it->isNotEq;
         rule.showValues.insert(it->val);
        }
       }
       break;
      }
     }
    }
   }
  }
 }

 // Group supported meshes by (controlVarLower, resolvedShowValues).
 const std::regex reVarEq(R"((\$[A-Za-z_][A-Za-z_0-9]*)\s*(==|!=)\s*([-+]?\d+))", std::regex::icase);
 const std::regex reVarBare(R"((\$[A-Za-z_][A-Za-z_0-9]*))");

 struct GroupKey {
  std::string varLower;
  std::set<int> showValues;
  bool operator<(const GroupKey& o) const {
   if (varLower != o.varLower) return varLower < o.varLower;
   return showValues < o.showValues;
  }
 };
 std::map<GroupKey, std::vector<int>> grouped;

 auto resolveShowValues = [&](const EfmiBridge::Control& ctrl, const std::set<int>& vals, bool negated) -> std::set<int> {
  if (!negated) return vals;
  std::set<int> out;
  const int lo = static_cast<int>(std::floor(ctrl.low));
  const int hi = static_cast<int>(std::ceil(ctrl.high));
  for (int v = lo; v <= hi && out.size() < 64; ++v) {
   if (!vals.contains(v)) out.insert(v);
  }
  return out;
 };

 // Split top-level negated parenthesized clauses like "!($dress == 3 || $dress == 8)"
 // into positive text and negated text so excluded values are subtracted rather than misread as positive.
 auto splitNegatedClauses = [](const std::string& cond, std::string& posOut, std::string& negOut) {
  posOut.clear();
  negOut.clear();
  posOut.reserve(cond.size());
  for (size_t i = 0; i < cond.size(); ++i) {
   if (cond[i] == '!' && i + 1 < cond.size() && cond[i + 1] == '(') {
    int depth = 0;
    size_t j = i + 1;
    for (; j < cond.size(); ++j) {
     if (cond[j] == '(') ++depth;
     else if (cond[j] == ')') {
      --depth;
      if (depth == 0) break;
     }
    }
    if (j > i + 2) {
     if (!negOut.empty()) negOut.push_back(' ');
     negOut.append(cond.substr(i + 2, j - (i + 2)));
    }
    i = j;
    continue;
   }
   posOut.push_back(cond[i]);
  }
 };

 struct MeshMatch {
  int meshIdx = -1;
  std::string varLower;
  std::set<int> showValues;
  std::string resource;
 };
 std::vector<MeshMatch> matches;
 // Track full value coverage per (VB0 resource, controlVar) so body/skin-swap components
 // that draw a mesh for EVERY state in [lo..hi] (including the naked state) are excluded.
 std::map<std::pair<std::string, std::string>, std::set<int>> resVarCoverage;

 for (int mi = 0; mi < static_cast<int>(mod.meshes.size()); ++mi) {
  const auto& mesh = mod.meshes[static_cast<size_t>(mi)];
  if (!mesh.supported || mesh.condition.empty()) continue;

  std::string matchedVar;
  std::set<int> matchedShow;

  // Check Pattern C: direct persist var comparison in mesh.condition (collecting ALL == / != values for that var).
  std::string posCond, negCond;
  splitNegatedClauses(mesh.condition, posCond, negCond);
  std::map<std::string, std::pair<std::set<int>, std::set<int>>> varPosNeg;
  for (auto it = std::sregex_iterator(posCond.begin(), posCond.end(), reVarEq);
       it != std::sregex_iterator(); ++it) {
   const auto varLower = EfmiBridge::Lower((*it)[1].str());
   if (!persistByLower.contains(varLower)) continue;
   try {
    const int v = std::stoi((*it)[3].str());
    if ((*it)[2].str() == "==") varPosNeg[varLower].first.insert(v);
    else varPosNeg[varLower].second.insert(v);
   } catch (...) {}
  }
  for (auto it = std::sregex_iterator(negCond.begin(), negCond.end(), reVarEq);
       it != std::sregex_iterator(); ++it) {
   const auto varLower = EfmiBridge::Lower((*it)[1].str());
   if (!persistByLower.contains(varLower)) continue;
   try {
    const int v = std::stoi((*it)[3].str());
    if ((*it)[2].str() == "==") varPosNeg[varLower].second.insert(v);
   } catch (...) {}
  }
  if (!varPosNeg.empty()) {
   // Pick the most specific clothing variable (fewest positive show values, then smallest control span),
   // and record coverage for every referenced clothing var on this VB0 resource.
   size_t bestShowCount = std::numeric_limits<size_t>::max();
   float bestSpan = std::numeric_limits<float>::infinity();
   for (const auto& [varLower, pn] : varPosNeg) {
    const auto* ctrl = persistByLower.at(varLower);
    std::set<int> candShow;
    if (!pn.first.empty()) {
     candShow = pn.first;
     for (int excl : pn.second) candShow.erase(excl);
    } else if (!pn.second.empty()) {
     candShow = resolveShowValues(*ctrl, pn.second, true);
    }
    if (candShow.empty()) continue;
    auto& cov = resVarCoverage[{mesh.resource, varLower}];
    cov.insert(candShow.begin(), candShow.end());
    const float span = ctrl->high - ctrl->low;
    if (candShow.size() < bestShowCount || (candShow.size() == bestShowCount && span < bestSpan)) {
     bestShowCount = candShow.size();
     bestSpan = span;
     matchedVar = varLower;
     matchedShow = std::move(candShow);
    }
   }
  }

  // Check Pattern A/B: $draw_component_* flag in mesh.condition mapped via flagRules.
  if (matchedVar.empty()) {
   for (auto it = std::sregex_iterator(mesh.condition.begin(), mesh.condition.end(), reVarBare);
        it != std::sregex_iterator(); ++it) {
    const auto tokLower = EfmiBridge::Lower((*it)[1].str());
    auto fit = flagRules.find(tokLower);
    if (fit != flagRules.end()) {
     auto cit = persistByLower.find(fit->second.controlVar);
     if (cit != persistByLower.end()) {
      matchedVar = fit->second.controlVar;
      matchedShow = resolveShowValues(*cit->second, fit->second.showValues, fit->second.negated);
      if (!matchedShow.empty()) {
       auto& cov = resVarCoverage[{mesh.resource, matchedVar}];
       cov.insert(matchedShow.begin(), matchedShow.end());
      }
      break;
     }
    }
   }
  }

  if (matchedVar.empty() || matchedShow.empty()) continue;
  matches.push_back({mi, std::move(matchedVar), std::move(matchedShow), mesh.resource});
 }

 // Identify (resource, var) pairs that draw a mesh for EVERY state in [lo..hi] (skin/body-swap components).
 // Also detect if a var has a dedicated non-full-coverage clothing VB0 (like SiMod Component3 or Rossi Component2).
 std::set<std::pair<std::string, std::string>> fullCoverageBodySwaps;
 std::set<std::string> varsWithDedicatedClothRes;
 for (const auto& [rv, covered] : resVarCoverage) {
  auto cit = persistByLower.find(rv.second);
  if (cit == persistByLower.end()) continue;
  const int lo = static_cast<int>(std::floor(cit->second->low));
  const int hi = static_cast<int>(std::ceil(cit->second->high));
  if (hi <= lo || (hi - lo) > 64) continue;
  bool coversAll = true;
  for (int v = lo; v <= hi; ++v) {
   if (!covered.contains(v)) { coversAll = false; break; }
  }
  if (coversAll) fullCoverageBodySwaps.insert(rv);
  else varsWithDedicatedClothRes.insert(rv.second);
 }

 // For outfit-body swaps (e.g. Zhuang $body/$body_corset = 0..8 where 8 = NUDEBODY) that have NO
 // separate clothing VB0, allow clothed states to strip straight to the pure-nude state while never
 // making the pure-nude state itself draggable.
 std::map<std::pair<std::string, std::string>, int> nudeTargetForFullSwap;
 for (const auto& rv : fullCoverageBodySwaps) {
  if (varsWithDedicatedClothRes.contains(rv.second)) continue;
  auto cit = persistByLower.find(rv.second);
  if (cit == persistByLower.end()) continue;
  const int lo = static_cast<int>(std::floor(cit->second->low));
  const int hi = static_cast<int>(std::ceil(cit->second->high));
  std::map<int, std::pair<int, int>> valPureTotal; // value -> (pureNudeCount, totalMeshCount)
  for (const auto& mm : matches) {
   if (mm.resource != rv.first || mm.varLower != rv.second) continue;
   const bool pureNude = IsPureNudeMeshName(mod.meshes[static_cast<size_t>(mm.meshIdx)].name);
   for (int v : mm.showValues) {
    valPureTotal[v].second++;
    if (pureNude) valPureTotal[v].first++;
   }
  }
  int bestNude = std::numeric_limits<int>::min();
  bool hasClothed = false;
  for (int v = lo; v <= hi; ++v) {
   auto vit = valPureTotal.find(v);
   if (vit == valPureTotal.end() || vit->second.second == 0) continue;
   if (vit->second.first == vit->second.second) {
    bestNude = std::max(bestNude, v);
   } else {
    hasClothed = true;
   }
  }
  if (hasClothed && bestNude != std::numeric_limits<int>::min()) {
   nudeTargetForFullSwap[rv] = bestNude;
  }
 }

 std::map<std::string, int> varForcedNudeHide;
 for (const auto& mm : matches) {
  const std::pair<std::string, std::string> rv{mm.resource, mm.varLower};
  if (fullCoverageBodySwaps.contains(rv)) {
   auto nit = nudeTargetForFullSwap.find(rv);
   if (nit == nudeTargetForFullSwap.end()) continue;
   // Exclude pure-nude body meshes (and any group that only represents the nude target state).
   if (IsPureNudeMeshName(mod.meshes[static_cast<size_t>(mm.meshIdx)].name)) continue;
   std::set<int> clothedShow = mm.showValues;
   clothedShow.erase(nit->second);
   if (clothedShow.empty()) continue;
   varForcedNudeHide[mm.varLower] = nit->second;
   grouped[{mm.varLower, std::move(clothedShow)}].push_back(mm.meshIdx);
   continue;
  }
  grouped[{mm.varLower, mm.showValues}].push_back(mm.meshIdx);
 }

 // Count how many garment groups become visible for each (var, value) so multi-state vars
 // (e.g. $dress = 0..13) pick the most stripped/unclothed state as hideValue.
 std::map<std::string, std::map<int, int>> varValueVisibleCount;
 for (const auto& [gk, _] : grouped) {
  for (int v : gk.showValues) ++varValueVisibleCount[gk.varLower][v];
 }

 std::vector<GarmentGroup> result;
 for (const auto& [gk, meshIndices] : grouped) {
  const auto* ctrl = persistByLower.at(gk.varLower);
  const int lo = static_cast<int>(std::floor(ctrl->low));
  const int hi = static_cast<int>(std::ceil(ctrl->high));
  bool foundHide = false;
  int hideVal = 0;
  if (auto fit = varForcedNudeHide.find(gk.varLower); fit != varForcedNudeHide.end() && !gk.showValues.contains(fit->second)) {
   hideVal = fit->second;
   foundHide = true;
  } else {
   int bestScore = std::numeric_limits<int>::max();
   for (int v = lo; v <= hi; ++v) {
    if (gk.showValues.contains(v)) continue;
    int visCount = 0;
    if (auto vit = varValueVisibleCount.find(gk.varLower); vit != varValueVisibleCount.end()) {
     if (auto cit = vit->second.find(v); cit != vit->second.end()) visCount = cit->second;
    }
    // Prefer values with fewest visible garments (ideally 0 = fully stripped); break ties by higher cycle index.
    const int score = visCount * 10000 - v;
    if (!foundHide || score < bestScore) {
     hideVal = v;
     bestScore = score;
     foundHide = true;
    }
   }
  }
  if (!foundHide) continue;

  std::vector<std::string> meshNames;
  meshNames.reserve(meshIndices.size());
  for (int mi : meshIndices) meshNames.push_back(mod.meshes[static_cast<size_t>(mi)].name);

  GarmentGroup g;
  g.modIndex = modIndex;
  g.modSpace = mod.space;
  g.modName = mod.name;
  g.controlBinding = ctrl->binding;
  g.displayName = PrettyGarmentName(*ctrl, meshNames);
  g.showValues = gk.showValues;
  g.hideValue = static_cast<float>(hideVal);
  g.originalValue = ctrl->value;
  g.currentValue = ctrl->value;
  if (auto git = keyGates.find(gk.varLower); git != keyGates.end()) {
   g.gateVar = git->second.gateVar;
   g.gateValue = git->second.gateValue;
   g.gateNotEq = git->second.gateNotEq;
  }
  g.meshIndices = meshIndices;
  result.push_back(std::move(g));
 }
 return result;
}

inline bool GarmentIsVisible(const GarmentGroup& g, const EfmiBridge::Mod* mod = nullptr) {
 const int cur = static_cast<int>(std::lround(g.currentValue));
 if (!g.showValues.contains(cur)) return false;
 if (!g.gateVar.empty() && mod) {
  for (const auto& c : mod->controls) {
   if (EfmiBridge::Lower(c.binding) == g.gateVar) {
    const int gv = static_cast<int>(std::lround(c.value));
    const bool ok = g.gateNotEq ? (gv != g.gateValue) : (gv == g.gateValue);
    if (!ok) return false;
    break;
   }
  }
 }
 return true;
}

inline bool MatchModToCharacter(const std::string& roleId, const EfmiBridge::Mod& mod) {
 if (roleId.empty()) return false;
 const std::string modName = EfmiBridge::Lower(mod.name);
 const std::string fileName = EfmiBridge::Lower(EfmiBridge::Utf8(mod.file.filename()));
 const std::string hay = modName + " " + fileName;
 auto has = [&](const char* needle) { return hay.find(needle) != std::string::npos; };

 // Extract suffix from chr_XXXX_<token>
 std::string suffix;
 if (auto pos = roleId.rfind('_'); pos != std::string::npos && pos + 1 < roleId.size()) {
  suffix = EfmiBridge::Lower(roleId.substr(pos + 1));
 }
 if (suffix.size() >= 3 && hay.find(suffix) != std::string::npos) return true;

 if (roleId == "chr_0004_pelica") return has("perlica") || has("pelica");
 if (roleId == "chr_0005_chen") return has("chen") || has("qianyu");
 if (roleId == "chr_0007_ikut") return has("arclight") || has("ikut");
 if (roleId == "chr_0016_laevat") return has("laevat") || has("surtr");
 if (roleId == "chr_0017_yvonne") return has("yvonne");
 if (roleId == "chr_0025_ardelia") return has("ardelia");
 if (roleId == "chr_0027_tangtang") return has("tangtang");
 if (roleId == "chr_0028_wulfa") return has("rossi") || has("wulfa");
 if (roleId == "chr_0030_zhuangfy") return has("zhuang");
 if (roleId == "chr_0031_mifu") return has("mifu");
 if (roleId == "chr_0032_lizhiyan") return has("arcane") || has("arcana") || has("lizhiyan");
 if (roleId == "chr_0034_typhoea") return has("typhoe");
 if (roleId == "chr_0035_liino") return has("liino");
 // Use exact/prefix tokens ("simod"/"si.ini") so "rossimod"/"rossi.ini" never false-matches.
 if (roleId == "chr_0036_jsspsi") return modName == "si" || modName.starts_with("simod") || modName.starts_with("si_") || modName.starts_with("si ") || fileName == "si.ini" || has("jsspsi");
 if (roleId == "chr_0002_endminm") return has("ryu") || has("endminm");
 if (roleId == "chr_0003_endminf") return has("endminf");
 return false;
}

// Non-linear tension resistance: cloth resists harder as it stretches toward detach threshold.
inline Vec3 ApplyTensionResistance(Vec3 rawDelta, float thresholdMeters, float& outTension) {
 const float safeThresh = std::clamp(thresholdMeters, 0.03f, 0.80f);
 const float dist = Length(rawDelta);
 if (!std::isfinite(dist) || dist < 1e-6f) {
  outTension = 0.0f;
  return {0.f, 0.f, 0.f};
 }
 outTension = std::clamp(dist / safeThresh, 0.0f, 1.5f);
 const float maxStretch = safeThresh * 0.62f;
 const float stiffness = safeThresh * 0.72f;
 const float effDist = maxStretch * std::tanh(dist / stiffness);
 return Scale(rawDelta, effDist / dist);
}

// Under-damped spring-damper for elastic rebound when released below detach threshold.
// Returns true once settled to rest.
inline bool StepElasticRebound(Vec3& offset, Vec3& velocity, float dt) {
 const float step = std::clamp(dt, 0.001f, 0.033f);
 constexpr float omega = 26.0f;  // Natural frequency (rad/s) -> crisp snap-back
 constexpr float zeta = 0.36f;   // Under-damped -> subtle 1-2 cloth oscillations
 constexpr float k = omega * omega;
 constexpr float c = 2.0f * zeta * omega;

 const Vec3 accel = Sub(Scale(offset, -k), Scale(velocity, c));
 velocity = Add(velocity, Scale(accel, step));
 offset = Add(offset, Scale(velocity, step));

 if (Length(offset) < 0.0012f && Length(velocity) < 0.008f) {
  offset = {0.f, 0.f, 0.f};
  velocity = {0.f, 0.f, 0.f};
  return true;
 }
 return false;
}

// Soft-selection cloth deformation directly into a VB0 position buffer copy.
// When detachProgress > 0 (0..1), the whole garment accelerates outward and contracts slightly.
inline void DeformClothVertices(const ExternalMesh::Bytes& baseline,
                                ExternalMesh::Bytes& outBytes,
                                int stride,
                                const std::vector<uint32_t>& vertexIndices,
                                Vec3 grabBindPos,
                                Vec3 pullBindDelta,
                                float softRadiusMeters,
                                float tension,
                                float detachProgress) {
 if (outBytes.size() != baseline.size() || stride < 12 || stride > 128 || (stride % 4) != 0) return;
 const size_t maxVerts = baseline.size() / static_cast<size_t>(stride);
 const float radius = std::clamp(softRadiusMeters, 0.06f, 1.20f);
 const float invRadius = 1.0f / radius;
 const float baseFollow = std::clamp(0.14f + 0.34f * std::clamp(tension, 0.f, 1.f), 0.f, 0.55f);
 const float detach = std::clamp(detachProgress, 0.0f, 1.0f);
 const float detachEase = detach * detach;
 const float shrink = 1.0f - 0.52f * detachEase;

 for (const uint32_t vi : vertexIndices) {
  if (static_cast<size_t>(vi) >= maxVerts) continue;
  const size_t off = static_cast<size_t>(vi) * static_cast<size_t>(stride);
  Vec3 p{
   ExternalMesh::Get<float>(baseline, off),
   ExternalMesh::Get<float>(baseline, off + 4),
   ExternalMesh::Get<float>(baseline, off + 8)
  };
  if (!Finite(p)) continue;

  const Vec3 rel = Sub(p, grabBindPos);
  const float u = std::clamp(Length(rel) * invRadius, 0.0f, 1.0f);
  const float falloff = (1.0f - u * u) * (1.0f - u * u);
  float w = std::max(baseFollow, falloff);

  Vec3 nextPos;
  if (detach > 0.0f) {
   // Blend smoothly from localized soft pull into full-garment slip-off + mild contraction toward pull tip.
   const float slipWeight = w + (1.0f - w) * detachEase;
   const Vec3 slipDelta = Scale(pullBindDelta, slipWeight * (1.0f + 2.4f * detachEase));
   const Vec3 centerTarget = Add(grabBindPos, slipDelta);
   nextPos = Add(centerTarget, Scale(rel, shrink));
  } else {
   nextPos = Add(p, Scale(pullBindDelta, w));
  }

  ExternalMesh::Put<float>(outBytes, off, nextPos.x);
  ExternalMesh::Put<float>(outBytes, off + 4, nextPos.y);
  ExternalMesh::Put<float>(outBytes, off + 8, nextPos.z);
 }
}

// Collapse specific garment vertices to NaN as a guaranteed hide fallback.
inline void HideClothVerticesNaN(ExternalMesh::Bytes& outBytes,
                                 int stride,
                                 const std::vector<uint32_t>& vertexIndices) {
 if (stride < 12 || stride > 128 || (stride % 4) != 0) return;
 const size_t maxVerts = outBytes.size() / static_cast<size_t>(stride);
 const float qnan = std::numeric_limits<float>::quiet_NaN();
 for (const uint32_t vi : vertexIndices) {
  if (static_cast<size_t>(vi) >= maxVerts) continue;
  const size_t off = static_cast<size_t>(vi) * static_cast<size_t>(stride);
  ExternalMesh::Put<float>(outBytes, off, qnan);
  ExternalMesh::Put<float>(outBytes, off + 4, qnan);
  ExternalMesh::Put<float>(outBytes, off + 8, qnan);
 }
}

// Overlay frame shared between runtime (Unity thread) and overlay window (UI thread).
struct OverlayPickSample {
 int garmentIndex = -1;
 int sampleIndex = -1;
 float x = 0.0f; // normalized client [0..1]
 float y = 0.0f; // normalized client [0..1] (0 = top)
 float depth = 0.0f;
};

struct OverlayVert {
 float x = 0.0f;     // normalized client [0..1] (may straddle viewport edges)
 float y = 0.0f;     // normalized client [0..1] (0 = top)
 float depth = 0.0f; // camera-space linear depth in meters (> 0)
};

struct OverlayTri {
 int garmentIndex = -1;           // >= 0: strippable garment; -1: non-strippable occluder mesh
 uint32_t v0 = 0, v1 = 0, v2 = 0; // indices into OverlayFrame::verts
 int s0 = -1, s1 = -1, s2 = -1;   // garment sample indices corresponding to v0/v1/v2
};

struct OverlayFrame {
 bool valid = false;
 bool active = false;
 bool dragging = false;
 bool detaching = false;
 float anchorX = 0.0f, anchorY = 0.0f;
 float cursorX = 0.0f, cursorY = 0.0f;
 float tension = 0.0f;
 bool readyToDetach = false;
 std::string activeLabel;
 std::vector<std::string> garmentLabels;
 std::vector<OverlayPickSample> samples;
 std::vector<OverlayVert> verts;
 std::vector<OverlayTri> tris;
};

struct PickHit {
 bool valid = false;
 int garmentIndex = -1;
 int sampleIndex = -1;
 float screenX = 0.0f;
 float screenY = 0.0f;
};

inline bool PointInTriBary2D(float px, float py,
                             float x0, float y0,
                             float x1, float y1,
                             float x2, float y2,
                             float& w0, float& w1, float& w2) {
 const float denom = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
 if (std::abs(denom) < 1e-10f) return false;
 const float inv = 1.0f / denom;
 w0 = ((y1 - y2) * (px - x2) + (x2 - x1) * (py - y2)) * inv;
 w1 = ((y2 - y0) * (px - x2) + (x0 - x2) * (py - y2)) * inv;
 w2 = 1.0f - w0 - w1;
 constexpr float kEps = -1e-4f;
 return w0 >= kEps && w1 >= kEps && w2 >= kEps;
}

inline float PerspInterpDepth(float w0, float w1, float w2, float z0, float z1, float z2) {
 const float cw0 = std::max(0.0f, w0);
 const float cw1 = std::max(0.0f, w1);
 const float cw2 = std::max(0.0f, w2);
 const float sum = cw0 + cw1 + cw2;
 if (sum <= 1e-6f) return std::min({z0, z1, z2});
 const float n0 = cw0 / sum, n1 = cw1 / sum, n2 = cw2 / sum;
 const float invZ = n0 / std::max(1e-4f, z0) + n1 / std::max(1e-4f, z1) + n2 / std::max(1e-4f, z2);
 return (invZ > 1e-6f) ? (1.0f / invZ) : (n0 * z0 + n1 * z1 + n2 * z2);
}

inline bool ClosestPointOnTriEdgesNorm(float px, float py,
                                       float x0, float y0,
                                       float x1, float y1,
                                       float x2, float y2,
                                       float padX, float padY,
                                       float& outD2,
                                       float& outW0, float& outW1, float& outW2) {
 const float invX = 1.0f / std::max(1e-5f, padX);
 const float invY = 1.0f / std::max(1e-5f, padY);
 const float ax = (x0 - px) * invX, ay = (y0 - py) * invY;
 const float bx = (x1 - px) * invX, by = (y1 - py) * invY;
 const float cx = (x2 - px) * invX, cy = (y2 - py) * invY;
 float bestD2 = 1.0001f;
 bool hit = false;
 auto checkEdge = [&](float ex0, float ey0, float ex1, float ey1, int iA, int iB) {
  const float dx = ex1 - ex0, dy = ey1 - ey0;
  const float len2 = dx * dx + dy * dy;
  const float t = (len2 > 1e-8f) ? std::clamp(-(ex0 * dx + ey0 * dy) / len2, 0.0f, 1.0f) : 0.0f;
  const float qx = ex0 + dx * t, qy = ey0 + dy * t;
  const float d2 = qx * qx + qy * qy;
  if (d2 < bestD2) {
   bestD2 = d2;
   float w[3]{0.f, 0.f, 0.f};
   w[iA] = 1.0f - t;
   w[iB] = t;
   outW0 = w[0]; outW1 = w[1]; outW2 = w[2];
   hit = true;
  }
 };
 checkEdge(ax, ay, bx, by, 0, 1);
 checkEdge(bx, by, cx, cy, 1, 2);
 checkEdge(cx, cy, ax, ay, 2, 0);
 if (hit) outD2 = bestD2;
 return hit;
}

inline PickHit PickGarmentAtScreenPoint(const OverlayFrame& frame,
                                        float normX,
                                        float normY,
                                        float radiusNormX,
                                        float radiusNormY,
                                        float occluderBiasMeters = 0.035f) {
 PickHit best{};
 if (!frame.valid || !frame.active) return best;

 // Primary path: surface-triangle mesh picking with exact depth ordering and non-strippable occlusion.
 if (!frame.tris.empty() && !frame.verts.empty()) {
  const float padX = std::max(1e-4f, radiusNormX);
  const float padY = std::max(1e-4f, radiusNormY);
  const size_t vCount = frame.verts.size();

  float minOccluderDepth = std::numeric_limits<float>::infinity();
  bool hasExact = false;
  float bestExactDepth = std::numeric_limits<float>::infinity();
  int bestExactGarment = -1;
  int bestExactSample = -1;

  bool hasEdge = false;
  float bestEdgeDepth = std::numeric_limits<float>::infinity();
  float bestEdgeD2 = 2.0f;
  int bestEdgeGarment = -1;
  int bestEdgeSample = -1;

  for (const auto& tri : frame.tris) {
   if (tri.v0 >= vCount || tri.v1 >= vCount || tri.v2 >= vCount) continue;
   const auto& a = frame.verts[tri.v0];
   const auto& b = frame.verts[tri.v1];
   const auto& c = frame.verts[tri.v2];
   if (a.depth <= 0.0f || b.depth <= 0.0f || c.depth <= 0.0f) continue;

   const float minX = std::min({a.x, b.x, c.x});
   const float maxX = std::max({a.x, b.x, c.x});
   const float minY = std::min({a.y, b.y, c.y});
   const float maxY = std::max({a.y, b.y, c.y});

   if (tri.garmentIndex < 0) {
    // Occluder triangle: strict interior hit only (never inflate occluders past their silhouette).
    if (normX < minX || normX > maxX || normY < minY || normY > maxY) continue;
    float w0 = 0.f, w1 = 0.f, w2 = 0.f;
    if (!PointInTriBary2D(normX, normY, a.x, a.y, b.x, b.y, c.x, c.y, w0, w1, w2)) continue;
    const float z = PerspInterpDepth(w0, w1, w2, a.depth, b.depth, c.depth);
    if (z < minOccluderDepth) minOccluderDepth = z;
    continue;
   }

   // Strippable garment triangle: quick padded AABB reject.
   if (normX < minX - padX || normX > maxX + padX || normY < minY - padY || normY > maxY + padY) continue;

   float w0 = 0.f, w1 = 0.f, w2 = 0.f;
   if (PointInTriBary2D(normX, normY, a.x, a.y, b.x, b.y, c.x, c.y, w0, w1, w2)) {
    const float z = PerspInterpDepth(w0, w1, w2, a.depth, b.depth, c.depth);
    if (z < bestExactDepth) {
     hasExact = true;
     bestExactDepth = z;
     bestExactGarment = tri.garmentIndex;
     bestExactSample = (w0 >= w1 && w0 >= w2) ? tri.s0 : (w1 >= w2 ? tri.s1 : tri.s2);
    }
   } else if (!hasExact) {
    float d2 = 2.0f, ew0 = 0.f, ew1 = 0.f, ew2 = 0.f;
    if (ClosestPointOnTriEdgesNorm(normX, normY, a.x, a.y, b.x, b.y, c.x, c.y, padX, padY, d2, ew0, ew1, ew2)) {
     const float z = PerspInterpDepth(ew0, ew1, ew2, a.depth, b.depth, c.depth);
     if (!hasEdge || z < bestEdgeDepth - 0.05f || (std::abs(z - bestEdgeDepth) <= 0.05f && d2 < bestEdgeD2)) {
      hasEdge = true;
      bestEdgeDepth = z;
      bestEdgeD2 = d2;
      bestEdgeGarment = tri.garmentIndex;
      bestEdgeSample = (ew0 >= ew1 && ew0 >= ew2) ? tri.s0 : (ew1 >= ew2 ? tri.s1 : tri.s2);
     }
    }
   }
  }

  if (hasExact) {
   // Block if a non-strippable occluder (e.g. nude torso in front of a tail) is clearly closer.
   if (minOccluderDepth + occluderBiasMeters < bestExactDepth) return best;
   best.valid = true;
   best.garmentIndex = bestExactGarment;
   best.sampleIndex = bestExactSample;
   best.screenX = normX;
   best.screenY = normY;
   return best;
  }
  if (hasEdge) {
   if (minOccluderDepth + occluderBiasMeters < bestEdgeDepth) return best;
   best.valid = true;
   best.garmentIndex = bestEdgeGarment;
   best.sampleIndex = bestEdgeSample;
   best.screenX = normX;
   best.screenY = normY;
   return best;
  }
  return best;
 }

 // Legacy fallback when only sparse pick samples are provided (no triangle mesh).
 if (frame.samples.empty()) return best;
 const float rx = std::max(1e-4f, radiusNormX);
 const float ry = std::max(1e-4f, radiusNormY);
 float bestScore = 1.0f;
 float bestDepth = std::numeric_limits<float>::infinity();
 for (const auto& s : frame.samples) {
  const float dx = (s.x - normX) / rx;
  const float dy = (s.y - normY) / ry;
  const float d2 = dx * dx + dy * dy;
  if (d2 > 1.0f) continue;
  // Prefer closer depth when well inside hit radius, breaking ties by screen distance.
  if (s.depth < bestDepth - 0.08f || (std::abs(s.depth - bestDepth) <= 0.08f && d2 < bestScore)) {
   bestScore = d2;
   bestDepth = s.depth;
   best.valid = true;
   best.garmentIndex = s.garmentIndex;
   best.sampleIndex = s.sampleIndex;
   best.screenX = s.x;
   best.screenY = s.y;
  }
 }
 return best;
}

} // namespace ClothPull
