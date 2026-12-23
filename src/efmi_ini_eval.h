#pragma once
#include "efmi_bridge.h"
#include "external_mesh.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace EfmiIniEval {

// Minimal recursive-descent evaluator for 3DMigoto / EFMI expressions:
// supports ||, &&, !, ==, !=, <, <=, >, >=, +, -, *, /, parentheses, $vars, numbers.
struct ExprEval {
 const std::string& src;
 const std::map<std::string, double>& vars;
 size_t pos = 0;

 void SkipWs() {
  while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r' || src[pos] == '\n')) ++pos;
 }
 bool Match(const char* tok) {
  SkipWs();
  const size_t n = std::strlen(tok);
  if (pos + n <= src.size() && src.compare(pos, n, tok) == 0) {
   // Avoid matching '=' when '==' follows, or '<'/'!'/'>' when '=' follows.
   if (n == 1 && (tok[0] == '=' || tok[0] == '!' || tok[0] == '<' || tok[0] == '>') &&
       pos + 1 < src.size() && src[pos + 1] == '=') {
    return false;
   }
   pos += n;
   return true;
  }
  return false;
 }
 double ParseOr() {
  double v = ParseAnd();
  while (Match("||")) {
   double r = ParseAnd();
   v = (std::abs(v) > 1e-6 || std::abs(r) > 1e-6) ? 1.0 : 0.0;
  }
  return v;
 }
 double ParseAnd() {
  double v = ParseEq();
  while (Match("&&")) {
   double r = ParseEq();
   v = (std::abs(v) > 1e-6 && std::abs(r) > 1e-6) ? 1.0 : 0.0;
  }
  return v;
 }
 double ParseEq() {
  double v = ParseRel();
  while (true) {
   if (Match("==")) { double r = ParseRel(); v = (std::abs(v - r) <= 1e-5) ? 1.0 : 0.0; }
   else if (Match("!=")) { double r = ParseRel(); v = (std::abs(v - r) > 1e-5) ? 1.0 : 0.0; }
   else break;
  }
  return v;
 }
 double ParseRel() {
  double v = ParseAdd();
  while (true) {
   if (Match("<=")) { double r = ParseAdd(); v = (v <= r + 1e-5) ? 1.0 : 0.0; }
   else if (Match(">=")) { double r = ParseAdd(); v = (v >= r - 1e-5) ? 1.0 : 0.0; }
   else if (Match("<")) { double r = ParseAdd(); v = (v < r - 1e-5) ? 1.0 : 0.0; }
   else if (Match(">")) { double r = ParseAdd(); v = (v > r + 1e-5) ? 1.0 : 0.0; }
   else break;
  }
  return v;
 }
 double ParseAdd() {
  double v = ParseMul();
  while (true) {
   if (Match("+")) v += ParseMul();
   else if (Match("-")) v -= ParseMul();
   else break;
  }
  return v;
 }
 double ParseMul() {
  double v = ParseUnary();
  while (true) {
   if (Match("*")) v *= ParseUnary();
   else if (Match("/")) { double r = ParseUnary(); v = (std::abs(r) > 1e-9) ? (v / r) : 0.0; }
   else break;
  }
  return v;
 }
 double ParseUnary() {
  SkipWs();
  if (Match("!")) return (std::abs(ParseUnary()) <= 1e-6) ? 1.0 : 0.0;
  if (Match("-")) return -ParseUnary();
  if (Match("+")) return ParseUnary();
  return ParsePrimary();
 }
 double ParsePrimary() {
  SkipWs();
  if (pos >= src.size()) return 0.0;
  if (src[pos] == '(') {
   ++pos;
   double v = ParseOr();
   SkipWs();
   if (pos < src.size() && src[pos] == ')') ++pos;
   return v;
  }
  if (src[pos] == '$') {
   size_t start = pos++;
   while (pos < src.size() && (std::isalnum(static_cast<unsigned char>(src[pos])) || src[pos] == '_' || src[pos] == '\\')) ++pos;
   std::string name = EfmiBridge::Lower(src.substr(start, pos - start));
   auto it = vars.find(name);
   return it != vars.end() ? it->second : 0.0;
  }
  const char* p = src.c_str() + pos;
  char* end = nullptr;
  double num = std::strtod(p, &end);
  if (end && end != p) {
   pos = static_cast<size_t>(end - src.c_str());
   return std::isfinite(num) ? num : 0.0;
  }
  // Consume unknown identifier token gracefully (e.g. INSTANCE_COUNT)
  while (pos < src.size() && (std::isalnum(static_cast<unsigned char>(src[pos])) || src[pos] == '_')) ++pos;
  return 0.0;
 }
};

inline double EvalExpression(const std::string& expr, const std::map<std::string, double>& vars) {
 ExprEval ev{expr, vars, 0};
 return ev.ParseOr();
}

enum class StmtKind { If, Elif, Else, Endif, Assign, Run, BindVb0, BindIb, Draw };

struct Stmt {
 StmtKind kind = StmtKind::Assign;
 std::string lhs;     // varLower for Assign, sectionLower for Run, resourceName for BindVb0/BindIb, meshName for Draw
 std::string expr;    // condition for If/Elif, rhs for Assign
 uint64_t count = 0;
 uint64_t start = 0;
 int64_t base = 0;
 bool isPost = false;
};

struct ActiveDraw {
 std::string vb0;
 std::string ib;
 uint64_t start = 0;
 uint64_t count = 0;
 int64_t base = 0;
 std::string meshName;

 bool operator<(const ActiveDraw& o) const {
  if (vb0 != o.vb0) return vb0 < o.vb0;
  if (ib != o.ib) return ib < o.ib;
  if (start != o.start) return start < o.start;
  if (count != o.count) return count < o.count;
  return base < o.base;
 }
 bool operator==(const ActiveDraw& o) const {
  return vb0 == o.vb0 && ib == o.ib && start == o.start && count == o.count && base == o.base;
 }
};

struct Program {
 std::map<std::string, double> initialGlobals;       // lower($var) -> initial value
 std::map<std::string, std::string> originalCase;    // lower($var) -> original $Var
 std::map<std::string, std::vector<int>> keyCycles;  // lower($var) -> distinct integer values
 std::map<std::string, std::vector<Stmt>> sections;  // lower(sectionName without brackets) -> statements
 std::vector<std::string> drawSections;              // ordered lower section names that contain Draw statements
 bool hasPresent = false;
 bool hasProcessToggles = false;
 bool hasUpdateToggles = false;
};

inline Program Compile(const std::string& iniContent, const EfmiBridge::Mod& mod) {
 Program prog;
 for (const auto& c : mod.controls) {
  const auto low = EfmiBridge::Lower(c.binding);
  prog.originalCase[low] = c.binding;
  prog.initialGlobals[low] = static_cast<double>(c.value);
 }

 std::istringstream in(iniContent);
 std::string rawLine, sectionLower;
 bool inConstants = false, inKey = false;
 std::string lastCommentMesh;

 auto isIdentChar = [](unsigned char c) { return std::isalnum(c) || c == '_'; };

 while (std::getline(in, rawLine)) {
  std::string line = EfmiBridge::Trim(rawLine);
  if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
  if (line.empty()) continue;

  if (line.starts_with("[")) {
   auto close = line.find(']');
   if (close != std::string::npos) {
    sectionLower = EfmiBridge::Lower(EfmiBridge::Trim(line.substr(1, close - 1)));
    inConstants = (sectionLower == "constants");
    inKey = sectionLower.starts_with("key");
    if (sectionLower == "present") prog.hasPresent = true;
    if (sectionLower == "commandlistprocesstoggles") prog.hasProcessToggles = true;
    if (sectionLower == "commandlistupdatetoggles") prog.hasUpdateToggles = true;
    lastCommentMesh.clear();
   }
   continue;
  }

  if (line.starts_with(";")) {
   // Capture mesh label hint from `; Draw object "..."` or `; Draw Component N ...` or `[mesh:...]`
   auto q1 = line.find('"');
   auto q2 = (q1 != std::string::npos) ? line.find('"', q1 + 1) : std::string::npos;
   if (q1 != std::string::npos && q2 != std::string::npos && q2 > q1 + 1) {
    lastCommentMesh = line.substr(q1 + 1, q2 - q1 - 1);
   } else if (auto mpos = line.find("[mesh:"); mpos != std::string::npos) {
    auto mend = line.find(']', mpos + 6);
    if (mend != std::string::npos) lastCommentMesh = line.substr(mpos + 6, mend - (mpos + 6));
   } else if (auto dpos = EfmiBridge::Lower(line).find("draw component "); dpos != std::string::npos) {
    lastCommentMesh = EfmiBridge::Trim(line.substr(dpos + 5));
   }
   continue;
  }

  if (auto semi = line.find(';'); semi != std::string::npos) line = EfmiBridge::Trim(line.substr(0, semi));
  if (line.empty()) continue;

  const auto lowLine = EfmiBridge::Lower(line);

  if (inConstants) {
   // Parse `global [persist] $var = num`
   if (lowLine.starts_with("global ")) {
    auto dollar = line.find('$');
    auto eq = line.find('=');
    if (dollar != std::string::npos && eq != std::string::npos && eq > dollar) {
     std::string varName = EfmiBridge::Trim(line.substr(dollar, eq - dollar));
     std::string rhs = EfmiBridge::Trim(line.substr(eq + 1));
     char* end = nullptr;
     double val = std::strtod(rhs.c_str(), &end);
     if (end && end != rhs.c_str() && std::isfinite(val)) {
      const auto lowVar = EfmiBridge::Lower(varName);
      prog.initialGlobals[lowVar] = val;
      if (!prog.originalCase.contains(lowVar)) prog.originalCase[lowVar] = varName;
     }
    }
   }
   continue;
  }

  if (inKey) {
   // Parse `$var = 0, 1, 2, ...`
   if (line[0] == '$') {
    auto eq = line.find('=');
    if (eq != std::string::npos && (eq + 1 >= line.size() || line[eq + 1] != '=')) {
     const auto varLow = EfmiBridge::Lower(EfmiBridge::Trim(line.substr(0, eq)));
     std::istringstream vals(line.substr(eq + 1));
     std::string tok;
     std::set<int> uniq(prog.keyCycles[varLow].begin(), prog.keyCycles[varLow].end());
     while (std::getline(vals, tok, ',')) {
      tok = EfmiBridge::Trim(tok);
      if (tok.empty()) continue;
      char* end = nullptr;
      double v = std::strtod(tok.c_str(), &end);
      if (end && static_cast<size_t>(end - tok.c_str()) == tok.size() && std::isfinite(v) && std::floor(v) == v) {
       uniq.insert(static_cast<int>(v));
      }
     }
     if (!uniq.empty()) prog.keyCycles[varLow].assign(uniq.begin(), uniq.end());
    }
   }
   continue;
  }

  if (sectionLower.empty() || sectionLower.starts_with("resource") || sectionLower.starts_with("shader") ||
      sectionLower == "include" || sectionLower == "hunting") {
   continue;
  }

  auto& stmts = prog.sections[sectionLower];

  if (lowLine.starts_with("if ")) {
   stmts.push_back({StmtKind::If, {}, EfmiBridge::Trim(line.substr(3))});
   continue;
  }
  if (lowLine.starts_with("elif ")) {
   stmts.push_back({StmtKind::Elif, {}, EfmiBridge::Trim(line.substr(5))});
   continue;
  }
  if (lowLine.starts_with("else if ")) {
   stmts.push_back({StmtKind::Elif, {}, EfmiBridge::Trim(line.substr(8))});
   continue;
  }
  if (lowLine == "else") {
   stmts.push_back({StmtKind::Else});
   continue;
  }
  if (lowLine == "endif") {
   stmts.push_back({StmtKind::Endif});
   continue;
  }
  if (lowLine.starts_with("run ") || lowLine.starts_with("run=")) {
   auto eq = line.find('=');
   if (eq != std::string::npos) {
    std::string target = EfmiBridge::Lower(EfmiBridge::Trim(line.substr(eq + 1)));
    // Only follow intra-INI CommandList calls (ignore external CommandList\EFMIv1\... / RabbitFX\...)
    if (!target.empty() && target.find('\\') == std::string::npos) {
     stmts.push_back({StmtKind::Run, std::move(target)});
    }
   }
   continue;
  }
  if (lowLine.starts_with("vb0 ") || lowLine.starts_with("vb0=")) {
   auto eq = line.find('=');
   if (eq != std::string::npos) {
    std::string res = EfmiBridge::Trim(line.substr(eq + 1));
    if (EfmiBridge::Lower(res).starts_with("ref ")) res = EfmiBridge::Trim(res.substr(4));
    stmts.push_back({StmtKind::BindVb0, std::move(res)});
   }
   continue;
  }
  if (lowLine.starts_with("ib ") || lowLine.starts_with("ib=")) {
   auto eq = line.find('=');
   if (eq != std::string::npos) {
    std::string res = EfmiBridge::Trim(line.substr(eq + 1));
    if (EfmiBridge::Lower(res).starts_with("ref ")) res = EfmiBridge::Trim(res.substr(4));
    stmts.push_back({StmtKind::BindIb, std::move(res)});
   }
   continue;
  }
  if (lowLine.starts_with("drawindexedinstanced") || lowLine.starts_with("drawindexed")) {
   auto eq = line.find('=');
   if (eq != std::string::npos) {
    const bool instanced = lowLine.starts_with("drawindexedinstanced");
    std::vector<std::string> args;
    std::istringstream as(line.substr(eq + 1));
    std::string tok;
    while (std::getline(as, tok, ',')) args.push_back(EfmiBridge::Trim(tok));
    try {
     Stmt s{};
     s.kind = StmtKind::Draw;
     s.lhs = lastCommentMesh;
     s.count = std::stoull(args.at(0));
     s.start = std::stoull(args.at(instanced ? 2 : 1));
     s.base = std::stoll(args.at(instanced ? 3 : 2));
     if (s.count > 0 && (s.count % 3) == 0) {
      stmts.push_back(std::move(s));
      if (std::find(prog.drawSections.begin(), prog.drawSections.end(), sectionLower) == prog.drawSections.end()) {
       prog.drawSections.push_back(sectionLower);
      }
     }
    } catch (...) {}
   }
   continue;
  }

  // Variable assignment: `[post] $var = expr`
  bool isPost = false;
  std::string assignLine = line;
  if (lowLine.starts_with("post ")) {
   isPost = true;
   assignLine = EfmiBridge::Trim(line.substr(5));
  }
  if (!assignLine.empty() && assignLine[0] == '$') {
   size_t endId = 1;
   while (endId < assignLine.size() && isIdentChar(static_cast<unsigned char>(assignLine[endId]))) ++endId;
   size_t p = endId;
   while (p < assignLine.size() && (assignLine[p] == ' ' || assignLine[p] == '\t')) ++p;
   if (endId > 1 && p < assignLine.size() && assignLine[p] == '=' && (p + 1 >= assignLine.size() || assignLine[p + 1] != '=')) {
    Stmt s{};
    s.kind = StmtKind::Assign;
    s.lhs = EfmiBridge::Lower(assignLine.substr(0, endId));
    s.expr = EfmiBridge::Trim(assignLine.substr(p + 1));
    s.isPost = isPost;
    stmts.push_back(std::move(s));
   }
  }
 }

 // Fill fallback cycle ranges from EfmiBridge::Mod controls for any persist var without explicit [Key*] list.
 for (const auto& c : mod.controls) {
  if (!c.integer) continue;
  const auto low = EfmiBridge::Lower(c.binding);
  if (!prog.keyCycles.contains(low)) {
   const int lo = static_cast<int>(std::floor(c.low));
   const int hi = static_cast<int>(std::ceil(c.high));
   if (hi > lo && (hi - lo) <= 64) {
    std::vector<int> vals;
    for (int v = lo; v <= hi; ++v) vals.push_back(v);
    prog.keyCycles[low] = std::move(vals);
   }
  }
 }

 return prog;
}

struct ExecContext {
 const Program& prog;
 std::map<std::string, double> vars;
 std::string curVb0, curIb;
 std::vector<ActiveDraw> draws;
 bool ranToggleUpdate = false;

 void RunSection(const std::string& nameLower, int depth) {
  if (depth > 8) return;
  auto sit = prog.sections.find(nameLower);
  if (sit == prog.sections.end()) return;
  if (nameLower == "commandlistprocesstoggles" || nameLower == "commandlistupdatetoggles") {
   ranToggleUpdate = true;
  }

  struct Frame {
   bool parentActive = true;
   bool branchTaken = false;
   bool currentActive = false;
  };
  std::vector<Frame> stack;
  auto isActive = [&]() { return stack.empty() ? true : stack.back().currentActive; };

  for (const auto& s : sit->second) {
   switch (s.kind) {
   case StmtKind::If: {
    const bool p = isActive();
    const bool cond = p && (std::abs(EvalExpression(s.expr, vars)) > 1e-6);
    stack.push_back({p, cond, cond});
    break;
   }
   case StmtKind::Elif: {
    if (stack.empty()) break;
    auto& top = stack.back();
    if (!top.parentActive || top.branchTaken) {
     top.currentActive = false;
    } else {
     const bool cond = (std::abs(EvalExpression(s.expr, vars)) > 1e-6);
     top.currentActive = cond;
     if (cond) top.branchTaken = true;
    }
    break;
   }
   case StmtKind::Else: {
    if (stack.empty()) break;
    auto& top = stack.back();
    top.currentActive = top.parentActive && !top.branchTaken;
    top.branchTaken = true;
    break;
   }
   case StmtKind::Endif: {
    if (!stack.empty()) stack.pop_back();
    break;
   }
   case StmtKind::Assign: {
    if (!isActive()) break;
    // Keep $object_detected / $mod_enabled active during simulation (ignore Present's post reset).
    if (s.isPost && (s.lhs == "$object_detected" || s.lhs == "$mod_enabled")) break;
    if (s.lhs == "$object_detected" || s.lhs == "$mod_enabled" || s.lhs == "$lod_level" || s.lhs == "$lod_detected") break;
    vars[s.lhs] = EvalExpression(s.expr, vars);
    break;
   }
   case StmtKind::Run: {
    if (!isActive()) break;
    RunSection(s.lhs, depth + 1);
    break;
   }
   case StmtKind::BindVb0: {
    if (!isActive()) break;
    curVb0 = s.lhs;
    break;
   }
   case StmtKind::BindIb: {
    if (!isActive()) break;
    curIb = s.lhs;
    break;
   }
   case StmtKind::Draw: {
    if (!isActive()) break;
    if (!curVb0.empty() && !curIb.empty()) {
     draws.push_back({curVb0, curIb, s.start, s.count, s.base, s.lhs});
    }
    break;
   }
   }
  }
 }
};

inline std::vector<ActiveDraw> EvaluateDraws(const Program& prog,
                                             const std::map<std::string, float>& persistOverrides) {
 ExecContext ctx{prog};
 ctx.vars = prog.initialGlobals;
 for (const auto& [k, v] : persistOverrides) {
  ctx.vars[EfmiBridge::Lower(k)] = static_cast<double>(v);
 }
 // Simulate rendered foreground LOD0 character state.
 ctx.vars["$mod_enabled"] = 1.0;
 ctx.vars["$object_detected"] = 1.0;
 ctx.vars["$lod_level"] = 0.0;
 ctx.vars["$lod_detected"] = 0.0;

 if (prog.hasPresent) ctx.RunSection("present", 0);
 if (!ctx.ranToggleUpdate) {
  if (prog.hasProcessToggles) ctx.RunSection("commandlistprocesstoggles", 0);
  else if (prog.hasUpdateToggles) ctx.RunSection("commandlistupdatetoggles", 0);
 }

 for (const auto& sec : prog.drawSections) {
  ctx.curVb0.clear();
  ctx.curIb.clear();
  ctx.RunSection(sec, 0);
 }
 return ctx.draws;
}

inline bool IsUniversalNonClothingVar(const std::string& binding) {
 std::string key = EfmiBridge::Lower(binding);
 if (!key.empty() && key[0] == '$') key.erase(0, 1);
 static const std::set<std::string> anatomy{
  "bodysize", "body_size", "body_set", "breasts", "breast", "boobs",
  "pregnant", "hair", "ears", "tail", "pubes", "ink", "tattoo", "censor",
  "variant", "color", "skin", "face", "eye", "eyes", "mouth", "thighs",
  "small_body", "small_hair", "small_ears", "big_body", "big_hair", "big_ears",
  "bodywriting", "cowprint", "crotch", "nipples", "nipple", "animal"
 };
 if (anatomy.contains(key)) return true;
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

inline bool IsPureNudeMeshLabel(const std::string& meshName) {
 const std::string lower = EfmiBridge::Lower(meshName);
 if (lower.find("nude") == std::string::npos) return false;
 static const char* kClothedTokens[]{
  "bikini", "thong", "string", "panties", "panty", "vanilla", "cleavage", "leotard",
  "corset", "dress", "shirt", "bra", "skirt", "suit", "cloth", "vest",
  "hood", "jacket", "pants", "top", "bottom", "underwear", "lingerie",
  "apron", "robe", "coat", "gown", "cloak", "gloves", "sleeve"
 };
 for (const char* tok : kClothedTokens) {
  if (lower.find(tok) != std::string::npos) return false;
 }
 return true;
}

// Universal check: does swapping removed draws -> added draws introduce a NEW
// outerwear/garment/lingerie mesh token (e.g. putting on a SHIRT/SWEATER/STRING bodysuit that
// was not present in the removed draws)? Prevents alternate-outfit toggles from masquerading as strips.
inline bool IntroducesNewClothingToken(const std::vector<ActiveDraw>& allRemoved,
                                       const std::vector<ActiveDraw>& addList,
                                       const std::string& varLow = {}) {
 static const char* kGarmentTokens[]{
  "shirt", "sweater", "jacket", "coat", "hoodie", "dress", "skirt",
  "bodysuit", "corset", "bikini", "bra", "vest", "pants", "leotard",
  "robe", "gown", "cloak", "apron", "blouse", "cardigan", "tunic", "pullover",
  "string", "thong", "lingerie"
 };
 for (const auto& ad : addList) {
  const std::string addLow = EfmiBridge::Lower(ad.meshName);
  for (const char* tok : kGarmentTokens) {
   if (addLow.find(tok) == std::string::npos) continue;
   // If the added mesh is a nude-body skin base named after the variable being stripped
   // (e.g. BODYBOTTOMNUDEVEST while stripping $vest), do not treat it as putting on a new garment.
   if (addLow.find("nude") != std::string::npos && !varLow.empty() && varLow.find(tok) != std::string::npos) {
    continue;
   }
   bool wasInRemoved = false;
   for (const auto& rd : allRemoved) {
    if (EfmiBridge::Lower(rd.meshName).find(tok) != std::string::npos) {
     wasInRemoved = true;
     break;
    }
   }
   if (!wasInRemoved) return true;
  }
 }
 return false;
}

struct LiveGarment {
 int modIndex = -1;
 std::string modSpace;
 std::string modName;
 std::string controlBinding;
 std::string displayName;
 float currentValue = 0.0f;
 float hideValue = 0.0f;
 std::vector<ActiveDraw> draws;
};

// Universal garment discovery at the actor's CURRENT live persist variable state.
// Works on arbitrary unknown EFMI mods by directly simulating the INI script rather than
// guessing regex patterns or hardcoding mod-specific rules.
inline std::vector<LiveGarment> ExtractLiveGarments(int modIndex,
                                                    const EfmiBridge::Mod& mod,
                                                    const Program& prog,
                                                    const std::map<std::string, float>& livePersist) {
 auto isSupportedDraw = [&](const ActiveDraw& d) -> bool {
  auto rit = mod.resources.find(d.vb0);
  auto iit = mod.resources.find(d.ib);
  if (rit == mod.resources.end() || iit == mod.resources.end()) return false;
  const int stride = rit->second.stride;
  if (stride < 12 || stride > 128 || (stride % 4) != 0 || rit->second.file.empty()) return false;
  if (iit->second.file.empty()) return false;
  const auto fmt = EfmiBridge::Lower(iit->second.format);
  if (fmt.find("r32_uint") == fmt.npos && fmt.find("r16_uint") == fmt.npos) return false;
  return d.count > 0 && (d.count % 3) == 0;
 };

 const auto rawBase = EvaluateDraws(prog, livePersist);
 std::set<ActiveDraw> baseSet;
 uint64_t baseTotalIndices = 0;
 for (const auto& d : rawBase) {
  if (isSupportedDraw(d)) {
   if (baseSet.insert(d).second) baseTotalIndices += d.count;
  }
 }
 if (baseSet.empty()) return {};

 std::vector<LiveGarment> result;

 for (const auto& ctrl : mod.controls) {
  if (!ctrl.integer) continue;
  if (IsUniversalNonClothingVar(ctrl.binding)) continue;
  const auto varLow = EfmiBridge::Lower(ctrl.binding);
  auto cycIt = prog.keyCycles.find(varLow);
  if (cycIt == prog.keyCycles.end() || cycIt->second.size() < 2) continue;

  float curValF = ctrl.value;
  if (auto lit = livePersist.find(varLow); lit != livePersist.end()) curValF = lit->second;
  else if (auto lit2 = livePersist.find(ctrl.binding); lit2 != livePersist.end()) curValF = lit2->second;
  const int curVal = static_cast<int>(std::lround(curValF));

  struct Candidate {
   int altVal = 0;
   bool pureRemoval = false;
   std::vector<ActiveDraw> clothDraws;
   int extraAddedOtherVb0 = 0;
   int removedDrawCount = 0;
   uint64_t removedIndices = 0;
  };
  std::vector<Candidate> pureCandidates;
  std::vector<Candidate> nudeSwapCandidates;

  for (int alt : cycIt->second) {
   if (alt == curVal) continue;
   auto testPersist = livePersist;
   testPersist[varLow] = static_cast<float>(alt);
   const auto rawAlt = EvaluateDraws(prog, testPersist);
   std::set<ActiveDraw> altSet;
   uint64_t altTotalIndices = 0;
   for (const auto& d : rawAlt) {
    if (isSupportedDraw(d)) {
     if (altSet.insert(d).second) altTotalIndices += d.count;
    }
   }

   // Partition removed and added draws by VB0 resource.
   std::map<std::string, std::vector<ActiveDraw>> remByVb0, addByVb0;
   for (const auto& d : baseSet) if (!altSet.contains(d)) remByVb0[d.vb0].push_back(d);
   for (const auto& d : altSet) if (!baseSet.contains(d)) addByVb0[d.vb0].push_back(d);
   if (remByVb0.empty()) continue;

   // Case A: Pure removal on one or more VB0s (removed > 0 && added == 0 on that VB0),
   // PLUS non-nude removed garment draws on mixed VB0s that undergo strict net draw reduction
   // (e.g. ArcaneFinal Component9 removing 6 vest draws while revealing 1 inner-layer draw)
   // or swap clothed meshes directly to pure-nude skin.
   // 1-for-1 body-skin swaps (like SiMod Component5 or RossiMod Component6) have
   // remList.size() == addCount with non-pure-nude/body meshes and stay excluded!
   std::vector<ActiveDraw> pureRemoved;
   bool hasPureVb0 = false;
   int nonSwapAdds = 0;
   bool addsNewClothingSwap = false;
   uint64_t pureIndices = 0;
   for (const auto& [vb0, remList] : remByVb0) {
    const auto ait = addByVb0.find(vb0);
    const size_t addCount = (ait != addByVb0.end()) ? ait->second.size() : 0;
    if (addCount == 0) {
     hasPureVb0 = true;
     for (const auto& d : remList) {
      pureRemoved.push_back(d);
      pureIndices += d.count;
     }
    } else {
     uint64_t remIdxSum = 0, addIdxSum = 0;
     for (const auto& d : remList) remIdxSum += d.count;
     bool allAddPureNude = true;
     for (const auto& d : ait->second) {
      addIdxSum += d.count;
      if (!IsPureNudeMeshLabel(d.meshName)) allAddPureNude = false;
     }
     // Allow revealing a much smaller inner layer (e.g. ArcaneFinal $vest: 0->3 removing 5 vest
     // draws / 17.8k indices while exposing 1 inner bodysuit draw / 4.7k indices controlled by
     // $chest_vest3) while still rejecting 1-for-1 alternate-outfit swaps like TyphoeusMod sweater.
     const bool strongNetShrink = (remList.size() > addCount) && (addIdxSum * 2 < remIdxSum);
     if (!strongNetShrink && IntroducesNewClothingToken(remList, ait->second, varLow)) {
      addsNewClothingSwap = true;
     }
     if (addCount > remList.size()) {
      nonSwapAdds += static_cast<int>(addCount - remList.size());
     }
     if (remList.size() > addCount || allAddPureNude) {
      for (const auto& d : remList) {
       if (!IsPureNudeMeshLabel(d.meshName)) {
        pureRemoved.push_back(d);
        pureIndices += d.count;
       }
      }
     }
    }
   }
   for (const auto& [vb0, addList] : addByVb0) {
    if (!remByVb0.contains(vb0)) {
     nonSwapAdds += static_cast<int>(addList.size());
     if (IntroducesNewClothingToken({}, addList, varLow)) addsNewClothingSwap = true;
    }
   }

   // Lyapunov monotonicity guard: if removing cloth on VB0_A reveals a replacement mesh on VB0_B
   // (e.g. removing shoes reveals bare feet), only accept when total rendered triangles strictly
   // decrease (or net draw count strictly decreases with non-increasing triangles) AND no alternate
   // outfit/garment (e.g. shirt/sweater) was put on in place of the removed layer.
   if (!addsNewClothingSwap && (hasPureVb0 || !pureRemoved.empty()) && !pureRemoved.empty() &&
       (nonSwapAdds == 0 || altTotalIndices < baseTotalIndices)) {
    pureCandidates.push_back({alt, true, std::move(pureRemoved), nonSwapAdds,
                              static_cast<int>(pureIndices > 0 ? 1 : 0), pureIndices});
    pureCandidates.back().removedDrawCount = static_cast<int>(pureCandidates.back().clothDraws.size());
    continue;
   }

   // Case B: No pure-removal VB0 on this var (and MUST NOT add clothes onto other VB0s!).
   // Check (B1) Clothed-Body -> Pure-Nude swap (e.g. Zhuang $body/$body_corset -> NUDEBODY), OR
   // (B2) Outer-Layer -> Inner-Layer handoff on the same VB0 where every newly revealed mesh
   // is itself removable/nude-strippable by ANOTHER persist variable (and current mesh is not).
   if (nonSwapAdds > 0) continue;
   std::vector<ActiveDraw> clothedSwapped;
   bool allTargetPureNude = true;
   bool anyClothedRemoved = false;
   uint64_t swapIndices = 0;
   std::vector<ActiveDraw> allAdded;
   for (const auto& [vb0, remList] : remByVb0) {
    const auto ait = addByVb0.find(vb0);
    if (ait == addByVb0.end() || ait->second.empty()) { allTargetPureNude = false; break; }
    for (const auto& ad : ait->second) {
     allAdded.push_back(ad);
     if (!IsPureNudeMeshLabel(ad.meshName)) allTargetPureNude = false;
    }
    for (const auto& rd : remList) {
     if (!IsPureNudeMeshLabel(rd.meshName)) {
      anyClothedRemoved = true;
      clothedSwapped.push_back(rd);
      swapIndices += rd.count;
     }
    }
   }
   if (allTargetPureNude && anyClothedRemoved && !clothedSwapped.empty()) {
    nudeSwapCandidates.push_back({alt, false, std::move(clothedSwapped), nonSwapAdds,
                                  static_cast<int>(clothedSwapped.size()), swapIndices});
   } else if (anyClothedRemoved && !clothedSwapped.empty() && !allAdded.empty()) {
    // B2: Check if another persist variable can strip every newly added mesh to empty or pure-nude,
    // AND does NOT strip the currently-drawn clothedSwapped meshes (strictly peeling outer -> inner).
    bool innerStrippable = false;
    for (const auto& other : mod.controls) {
     if (!other.integer || IsUniversalNonClothingVar(other.binding)) continue;
     const auto otherLow = EfmiBridge::Lower(other.binding);
     if (otherLow == varLow) continue;
     auto ocIt = prog.keyCycles.find(otherLow);
     if (ocIt == prog.keyCycles.end() || ocIt->second.size() < 2) continue;
     // Verify `other` does NOT affect current baseSet (it was dormant under this outer layer).
     bool affectsBase = false;
     for (int ov : ocIt->second) {
      auto tBase = livePersist;
      tBase[otherLow] = static_cast<float>(ov);
      const auto dBase = EvaluateDraws(prog, tBase);
      std::set<ActiveDraw> sBase;
      for (const auto& d : dBase) if (isSupportedDraw(d)) sBase.insert(d);
      if (sBase != baseSet) { affectsBase = true; break; }
     }
     if (affectsBase) continue;
     // Now verify `other` CAN strip allAdded in testPersist (to empty or pure-nude).
     for (int ov : ocIt->second) {
      auto tAlt = testPersist;
      tAlt[otherLow] = static_cast<float>(ov);
      const auto dAlt2 = EvaluateDraws(prog, tAlt);
      std::set<ActiveDraw> sAlt2;
      for (const auto& d : dAlt2) if (isSupportedDraw(d)) sAlt2.insert(d);
      bool allRemoved = true;
      for (const auto& ad : allAdded) {
       if (sAlt2.contains(ad)) { allRemoved = false; break; }
      }
      if (!allRemoved) continue;
      bool addedOnlyNude = true;
      for (const auto& d : sAlt2) {
       if (!altSet.contains(d) && !IsPureNudeMeshLabel(d.meshName)) { addedOnlyNude = false; break; }
      }
      if (addedOnlyNude) { innerStrippable = true; break; }
     }
     if (innerStrippable) break;
    }
    if (innerStrippable) {
     nudeSwapCandidates.push_back({alt, false, std::move(clothedSwapped), nonSwapAdds,
                                   static_cast<int>(clothedSwapped.size()), swapIndices});
    }
   }
  }

  const Candidate* chosen = nullptr;
  if (!pureCandidates.empty()) {
   // Prefer: (1) fewest extra non-swap meshes added on other VB0s, (2) most cloth draws removed,
   // (3) highest removed triangle count, (4) highest cycle value.
   chosen = &(*std::min_element(pureCandidates.begin(), pureCandidates.end(),
    [](const Candidate& a, const Candidate& b) {
     if (a.extraAddedOtherVb0 != b.extraAddedOtherVb0) return a.extraAddedOtherVb0 < b.extraAddedOtherVb0;
     if (a.removedDrawCount != b.removedDrawCount) return a.removedDrawCount > b.removedDrawCount;
     if (a.removedIndices != b.removedIndices) return a.removedIndices > b.removedIndices;
     return a.altVal > b.altVal;
    }));
  } else if (!nudeSwapCandidates.empty()) {
   chosen = &(*std::min_element(nudeSwapCandidates.begin(), nudeSwapCandidates.end(),
    [](const Candidate& a, const Candidate& b) {
     if (a.extraAddedOtherVb0 != b.extraAddedOtherVb0) return a.extraAddedOtherVb0 < b.extraAddedOtherVb0;
     return a.altVal > b.altVal;
    }));
  }
  if (!chosen || chosen->clothDraws.empty()) continue;

  // Build readable display name from variable or mesh name.
  std::string displayName = EfmiBridge::Trim(ctrl.binding);
  if (!displayName.empty() && displayName[0] == '$') displayName.erase(0, 1);
  const auto lowDisp = EfmiBridge::Lower(displayName);
  if (lowDisp.starts_with("swapvar")) {
   for (const auto& d : chosen->clothDraws) {
    const auto clean = EfmiBridge::MeshLabel(d.meshName);
    if (!clean.empty()) { displayName = clean; break; }
   }
  } else {
   std::replace(displayName.begin(), displayName.end(), '_', ' ');
  }

  LiveGarment lg{};
  lg.modIndex = modIndex;
  lg.modSpace = mod.space;
  lg.modName = mod.name;
  lg.controlBinding = ctrl.binding;
  lg.displayName = std::move(displayName);
  lg.currentValue = curValF;
  lg.hideValue = static_cast<float>(chosen->altVal);
  lg.draws = chosen->clothDraws;
  result.push_back(std::move(lg));
 }

 return result;
}

} // namespace EfmiIniEval
