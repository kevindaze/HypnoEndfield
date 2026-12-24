// Universal street-NPC scanner, binder, and GPU-skinned HypnoWorker female body runtime.
// Strictly uses local extracted hw_body_female.hwb (kept outside Git) and shares the existing
// D3D11 marker hook from ejaculation_liquid_d3d11.cpp for depth-tested NPR skin rendering.
#include "female_npc_catalog.h"

struct NpcBodyBoundBone {
 void* tr = nullptr;
 float alignToHw[16]{}; // column-major: npcBindPose * H
 bool valid = false;
};

struct NpcBodyState {
 bool enabled = false;
 bool lockRequest = false;
 bool clearRequest = false;
 bool assetTried = false;
 bool assetLoaded = false;
 EaiNpcBody::HwbAsset asset;
 std::unique_ptr<Pins> pins;
 void* npcGo = nullptr;
 void* npcRoot = nullptr;
 std::string npcName;
 std::vector<void*> hiddenRenderers;
 std::array<NpcBodyBoundBone, EaiNpcBody::kMaxBones> bones{};
 int fallbackParent[EaiNpcBody::kMaxBones]{};
 float bodyScale = 1.0f;
 float offsetY = 0.0f;
 bool headMerged = false;
 bool active = false;
 bool drawLogged = false;
 std::string status = "尚未鎖定路人 NPC";
 bool castPending = false;
 int castWeakPoint = 0;
} npcBody;

struct NearbyFemaleNpcEntry {
 std::string key, name, rawName;
 float distanceM = 0.f;
 bool inReticle = false;
};

struct HypnoAimTargetState {
 bool hasTarget = false;
 bool isNpc = false;
 float distanceM = 0.f;
 std::string targetKey;
 std::string displayName;
 std::string status = "範圍內無女性目標 · 請將鏡頭對準女角或女NPC";
 std::unique_ptr<Pins> pins;
 void* targetGo = nullptr;
 std::vector<NearbyFemaleNpcEntry> nearbyFemaleNpcs;
 std::string lastRosterSig;
 ULONGLONG lastScanAt = 0;
 ULONGLONG lastDiagLogAt = 0;
} hypnoAim;

namespace NpcMat {
inline void Identity(float out[16]) {
 std::memset(out, 0, sizeof(float) * 16);
 out[0] = out[5] = out[10] = out[15] = 1.f;
}
inline void Mul(const float a[16], const float b[16], float out[16]) {
 float r[16]{};
 for (int col = 0; col < 4; ++col) {
  for (int row = 0; row < 4; ++row) {
   float s = 0.f;
   for (int k = 0; k < 4; ++k) s += a[k * 4 + row] * b[col * 4 + k];
   r[col * 4 + row] = s;
  }
 }
 std::memcpy(out, r, sizeof(r));
}
inline void MakeTrans(float x, float y, float z, float out[16]) {
 Identity(out);
 out[12] = x; out[13] = y; out[14] = z;
}
inline void MakeScale(float s, float out[16]) {
 Identity(out);
 out[0] = out[5] = out[10] = s;
}
inline void MakeFromQuat(const PoseMath::Quaternion& q, float out[16]) {
 Identity(out);
 const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
 const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
 const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
 out[0] = 1.f - 2.f * (yy + zz); out[1] = 2.f * (xy + wz);       out[2] = 2.f * (xz - wy);
 out[4] = 2.f * (xy - wz);       out[5] = 1.f - 2.f * (xx + zz); out[6] = 2.f * (yz + wx);
 out[8] = 2.f * (xz + wy);       out[9] = 2.f * (yz - wx);       out[10] = 1.f - 2.f * (xx + yy);
}
inline bool Invert4x4(const float m[16], float out[16]) {
 float a[4][8]{};
 for (int r = 0; r < 4; ++r) {
  for (int c = 0; c < 4; ++c) a[r][c] = m[c * 4 + r];
  a[r][r + 4] = 1.f;
 }
 for (int i = 0; i < 4; ++i) {
  int piv = i;
  for (int r = i + 1; r < 4; ++r) if (std::fabs(a[r][i]) > std::fabs(a[piv][i])) piv = r;
  if (std::fabs(a[piv][i]) < 1e-7f) return false;
  if (piv != i) for (int c = 0; c < 8; ++c) std::swap(a[i][c], a[piv][c]);
  const float d = a[i][i];
  for (int c = 0; c < 8; ++c) a[i][c] /= d;
  for (int r = 0; r < 4; ++r) {
   if (r == i) continue;
   const float f = a[r][i];
   for (int c = 0; c < 8; ++c) a[r][c] -= f * a[i][c];
  }
 }
 for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) out[c * 4 + r] = a[r][c + 4];
 return true;
}
inline PoseMath::Quaternion FromTo(const PoseMath::Vector3& a, const PoseMath::Vector3& b) {
 const float la = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
 const float lb = std::sqrt(b.x * b.x + b.y * b.y + b.z * b.z);
 if (la < 1e-5f || lb < 1e-5f) return {};
 const PoseMath::Vector3 u{a.x / la, a.y / la, a.z / la};
 const PoseMath::Vector3 v{b.x / lb, b.y / lb, b.z / lb};
 const float d = u.x * v.x + u.y * v.y + u.z * v.z;
 if (d > 0.9999f) return {};
 if (d < -0.9999f) {
  PoseMath::Vector3 ortho = (std::fabs(u.x) < 0.9f) ? PoseMath::Vector3{1, 0, 0} : PoseMath::Vector3{0, 1, 0};
  PoseMath::Vector3 ax{u.y * ortho.z - u.z * ortho.y, u.z * ortho.x - u.x * ortho.z, u.x * ortho.y - u.y * ortho.x};
  const float al = std::sqrt(ax.x * ax.x + ax.y * ax.y + ax.z * ax.z);
  return al > 1e-5f ? PoseMath::Quaternion{ax.x / al, ax.y / al, ax.z / al, 0.f} : PoseMath::Quaternion{};
 }
 PoseMath::Vector3 c{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
 PoseMath::Quaternion q{c.x, c.y, c.z, 1.f + d};
 return PoseMath::Normalize(q) ? q : PoseMath::Quaternion{};
}
inline std::string Lower(std::string_view sv) {
 std::string s; s.reserve(sv.size());
 for (unsigned char c : sv) s += char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
 return s;
}
inline bool IsHeadPartName(const std::string& lower) {
 static const char* kHeadWords[]{"head", "face", "hair", "eye", "brow", "lash", "mouth", "teeth", "tongue", "ear", "bang", "ponytail", "hat", "glass"};
 for (const char* w : kHeadWords) if (lower.find(w) != std::string::npos) return true;
 return false;
}
} // namespace NpcMat

bool IsNpcBodyRenderActive() { return npcBody.active && npcBody.enabled && npcBody.assetLoaded; }

bool EnsureNpcBodyAssetLoaded() {
 if (npcBody.assetLoaded) return true;
 if (npcBody.assetTried) return false;
 npcBody.assetTried = true;
 std::vector<std::filesystem::path> candidates;
 if (!moduleFolder.empty()) {
  candidates.push_back((moduleFolder / "../../npc_body/hw_body_female.hwb").lexically_normal());
 }
 if (const auto settings = PanelSettingsPath(); !settings.empty()) {
  candidates.push_back(settings.parent_path() / "npc_body" / "hw_body_female.hwb");
 }
 std::string err;
 for (const auto& p : candidates) {
  if (EaiNpcBody::LoadHwbFile(p, npcBody.asset, err)) {
   npcBody.assetLoaded = true;
   EaiLiquidD3D::SetNpcBodyAsset(&npcBody.asset);
   Log("[NpcBody] Loaded asset: " + p.string() +
       " verts=" + std::to_string(npcBody.asset.header.vertexCount) +
       " tris=" + std::to_string(npcBody.asset.header.indexCount / 3) +
       " bones=" + std::to_string(npcBody.asset.header.boneCount));
   return true;
  }
 }
 npcBody.status = "找不到素體檔案 hw_body_female.hwb";
 Log("[NpcBody] Asset load failed: " + err);
 return false;
}

void RestoreNpcBodyRenderers() {
 for (void* smr : npcBody.hiddenRenderers) {
  if (Living(smr)) WriteValue(RendererSetEnabled, smr, true);
 }
 npcBody.hiddenRenderers.clear();
}

void ClearNpcBodyBinding(bool keepEnabled = true) {
 RestoreNpcBodyRenderers();
 EaiLiquidD3D::ClearNpcBodyFrame();
 npcBody.pins.reset();
 npcBody.npcGo = npcBody.npcRoot = nullptr;
 npcBody.npcName.clear();
 npcBody.active = false;
 npcBody.headMerged = false;
 npcBody.drawLogged = false;
 for (auto& b : npcBody.bones) { b = {}; }
 if (!keepEnabled) npcBody.enabled = false;
}

bool BindNpcBodyGo(void* go) {
 if (!Living(go)) { npcBody.status = "NPC 物件已失效"; return false; }
 if (!EnsureNpcBodyAssetLoaded()) return false;
 ClearNpcBodyBinding(true);
 auto pins = std::make_unique<Pins>();
 void* pGo = pins->Keep(go);
 void* root = Call(GoTransform, pGo);
 if (!Living(root)) { npcBody.status = "無法取得 NPC Transform"; return false; }
 void* pRoot = pins->Keep(root);

 npcBody.npcName = ObjectName(pGo);
 // Map parent fallback indices for our 21-bone Bip001 rig
 const int kParents[21]{-1,0,1,2,3, 2,5,6,7, 2,9,10,11, 0,13,14,15, 0,17,18,19};
 for (int i = 0; i < 21; ++i) npcBody.fallbackParent[i] = kParents[i];

 std::map<std::string, int> wantBone;
 for (size_t i = 0; i < npcBody.asset.bones.size(); ++i) {
  wantBone[npcBody.asset.bones[i].name] = int(i);
 }

 std::vector<void*> headKeep;
 std::vector<void*> bodyHide;
 std::array<PoseMath::Vector3, EaiNpcBody::kMaxBones> npcRestPos{};
 std::array<ReferenceMatrix, EaiNpcBody::kMaxBones> npcBindPose{};
 std::array<bool, EaiNpcBody::kMaxBones> hasBind{};

 bool includeInactive = false;
 void* compArgs[]{skinnedRenderer.type_object, &includeInactive};
 void* arr = skinnedRenderer.type_object ? Call(Components, pGo, compArgs) : nullptr;
 int smrCount = 0; int dim = 0; void* lenArgs[]{&dim};
 if (arr) Value(Length, arr, smrCount, lenArgs);
 Log("[NpcBody] Inspecting NPC='" + npcBody.npcName + "' SMRs=" + std::to_string(smrCount));

 for (int si = 0; si < smrCount; ++si) {
  void* iArgs[]{&si};
  void* smr = Call(Item, arr, iArgs);
  if (!Living(smr)) continue;
  void* pSmr = pins->Keep(smr);
  const std::string rname = ObjectName(pSmr);
  if (IsShadowProxyRendererName(rname)) continue;
  void* mesh = Call(SharedMesh, pSmr);
  const std::string mname = Living(mesh) ? ObjectName(mesh) : std::string{};
  void* boneArr = Call(MeshBones, pSmr);
  void* bpArr = Living(mesh) ? Call(BindPoses, mesh) : nullptr;
  int bCnt = 0, bpCnt = 0;
  if (boneArr) Value(Length, boneArr, bCnt, lenArgs);
  if (bpArr) Value(Length, bpArr, bpCnt, lenArgs);

  bool enabledNow = false;
  Value(RendererGetEnabled, pSmr, enabledNow);
  Log("[NpcBody]   SMR[" + std::to_string(si) + "] name=" + rname + " mesh=" + mname +
      " enabled=" + std::to_string(enabledNow) + " bones=" + std::to_string(bCnt) + " bp=" + std::to_string(bpCnt));

  const std::string combined = NpcMat::Lower(rname + " " + mname);
  if (NpcMat::IsHeadPartName(combined)) headKeep.push_back(pSmr);
  else if (enabledNow) bodyHide.push_back(pSmr);

  if (boneArr && bpArr && bCnt > 0 && bpCnt == bCnt) {
   for (int bi = 0; bi < bCnt; ++bi) {
    void* bArgs[]{&bi};
    void* bTr = Call(Item, boneArr, bArgs);
    if (!Living(bTr)) continue;
    auto it = wantBone.find(ObjectName(bTr));
    if (it == wantBone.end()) continue;
    const int idx = it->second;
    if (hasBind[idx]) continue;
    ReferenceMatrix bp{};
    if (!Value(Item, bpArr, bp, bArgs)) continue;
    float invBp[16]{};
    if (!NpcMat::Invert4x4(bp.m, invBp)) continue;
    npcBody.bones[idx].tr = pins->Keep(bTr);
    npcBindPose[idx] = bp;
    npcRestPos[idx] = {invBp[12], invBp[13], invBp[14]};
    hasBind[idx] = true;
   }
  }
 }

 // Fallback bone lookup via hierarchy search if SMR bindposes missed any core bone
 int mappedCount = 0;
 int treeFoundCount = 0;
 for (size_t i = 0; i < npcBody.asset.bones.size(); ++i) {
  if (hasBind[i]) { ++mappedCount; continue; }
  int budget = 4096;
  void* found = BreastFind(pRoot, npcBody.asset.bones[i].name, *pins, budget);
  if (Living(found)) {
   npcBody.bones[i].tr = found;
   ++treeFoundCount;
  }
 }
 if (mappedCount < 6) {
  // Dump top hierarchy node names so we immediately know how Endfield names CPU-animated NPC bones.
  std::string sample;
  int dumped = 0;
  auto dumpTree = [&](auto&& self, void* tr, int depth) -> void {
   if (!Living(tr) || depth > 4 || dumped >= 22) return;
   const std::string nm = ObjectName(tr);
   if (dumped > 0) sample += ",";
   sample += nm;
   ++dumped;
   int cc = 0;
   if (!Value(ChildCount, tr, cc) || cc <= 0) return;
   cc = std::min(cc, 12);
   for (int ci = 0; ci < cc && dumped < 22; ++ci) {
    void* cArgs[]{&ci};
    void* ch = Call(Child, tr, cArgs);
    if (Living(ch)) self(self, ch, depth + 1);
   }
  };
  dumpTree(dumpTree, pRoot, 0);
  Log("[NpcBody] RigProbe name=" + npcBody.npcName + " smrBind=" + std::to_string(mappedCount) +
      " treeBip=" + std::to_string(treeFoundCount) + " nodes=" + sample);
 }

 // For CPU-animated Valley IV NPCs (bones=0, bp=41, treeBip>=3), anchor hw_body_female.hwb
 // directly to npcRoot + live Bip001_* transforms using clean bind-rest height scaling.
 const bool useRootAnchorFallback = (mappedCount < 6 && treeFoundCount >= 2);
 if (useRootAnchorFallback) {
  float rootScale = 1.28f;
  PoseMath::Vector3 rootPos{}, headPos{};
  if (Value(Position, pRoot, rootPos) && npcBody.bones[3].tr && Living(npcBody.bones[3].tr) &&
      Value(Position, npcBody.bones[3].tr, headPos)) {
   const float dy = headPos.y - rootPos.y;
   if (dy > 0.9f && dy < 2.2f && npcBody.asset.header.neckY > 0.5f) {
    // Head pivot is ~0.08m above neck base
    rootScale = std::clamp((dy - 0.06f) / npcBody.asset.header.neckY, 0.85f, 1.45f);
   }
  }
  npcBody.bodyScale = rootScale;
  float sMat[16]{};
  NpcMat::MakeScale(rootScale, sMat);
  for (size_t i = 0; i < npcBody.asset.bones.size(); ++i) {
   npcBody.bones[i].tr = pRoot;
   std::memcpy(npcBody.bones[i].alignToHw, sMat, sizeof(sMat));
   npcBody.bones[i].valid = true;
  }
  mappedCount = int(npcBody.asset.bones.size());
  Log("[NpcBody] RootAnchorFallback active for CPU-animated NPC '" + npcBody.npcName +
      "' scale=" + std::to_string(rootScale));
 }

 // Compute automatic uniform body scale from NPC neck-to-foot height vs HW neckY
 float scale = 1.32f;
 if (hasBind[3] && (hasBind[15] || hasBind[19])) {
  const float footY = (hasBind[15] && hasBind[19]) ? (0.5f * (npcRestPos[15].y + npcRestPos[19].y) - 0.06f) : (hasBind[15] ? npcRestPos[15].y - 0.06f : npcRestPos[19].y - 0.06f);
  const float npcNeckToFoot = npcRestPos[3].y - footY;
  if (npcNeckToFoot > 0.7f && npcBody.asset.header.neckY > 0.5f) {
   scale = std::clamp(npcNeckToFoot / npcBody.asset.header.neckY, 0.70f, 1.35f);
  }
 }
 npcBody.bodyScale = scale;

 // Build exact per-bone rest alignment matrix: alignToHw[b] = npcBindPose[b] * T(npcRest[b]) * R_arm * S(scale) * T(-hwRest[b])
 const std::pair<int, int> armPairs[]{ {6, 7}, {7, 8}, {10, 11}, {11, 12} };
 for (size_t i = 0; i < npcBody.asset.bones.size(); ++i) {
  if (!hasBind[i] || !npcBody.bones[i].tr) continue;
  const auto& hb = npcBody.asset.bones[i].restPos;
  const auto& nr = npcRestPos[i];
  float tNegHw[16]{}, sMat[16]{}, rMat[16]{}, tNpc[16]{}, tmp1[16]{}, tmp2[16]{}, hMat[16]{};
  NpcMat::MakeTrans(-hb[0], -hb[1], -hb[2], tNegHw);
  NpcMat::MakeScale(scale, sMat);
  NpcMat::Identity(rMat);
  for (const auto& [par, ch] : armPairs) {
   if (int(i) == par && hasBind[ch]) {
    const auto& hc = npcBody.asset.bones[ch].restPos;
    const PoseMath::Vector3 dHw{hc[0] - hb[0], hc[1] - hb[1], hc[2] - hb[2]};
    const PoseMath::Vector3 dNpc{npcRestPos[ch].x - nr.x, npcRestPos[ch].y - nr.y, npcRestPos[ch].z - nr.z};
    NpcMat::MakeFromQuat(NpcMat::FromTo(dHw, dNpc), rMat);
    break;
   }
  }
  NpcMat::MakeTrans(nr.x, nr.y + npcBody.offsetY, nr.z, tNpc);
  NpcMat::Mul(sMat, tNegHw, tmp1);
  NpcMat::Mul(rMat, tmp1, tmp2);
  NpcMat::Mul(tNpc, tmp2, hMat);
  NpcMat::Mul(npcBindPose[i].m, hMat, npcBody.bones[i].alignToHw);
  npcBody.bones[i].valid = true;
 }

 // Fill missing bone entries from nearest valid parent so zero vertices snap to origin
 for (size_t i = 0; i < npcBody.asset.bones.size(); ++i) {
  if (npcBody.bones[i].valid) continue;
  int p = npcBody.fallbackParent[i];
  while (p >= 0 && !npcBody.bones[p].valid) p = npcBody.fallbackParent[p];
  if (p >= 0) npcBody.bones[i] = npcBody.bones[p];
 }

 npcBody.pins = std::move(pins);
 npcBody.npcGo = pGo;
 npcBody.npcRoot = pRoot;
 npcBody.headMerged = (headKeep.empty() || bodyHide.empty());

 if (mappedCount < 6) {
  npcBody.active = false;
  npcBody.status = "此 NPC 缺少標準 Bip001 骨骼（" + std::to_string(mappedCount) + "/21）";
  Log("[NpcBody] Bind skipped: too few Bip001 bones=" + std::to_string(mappedCount));
  return false;
 }

 if (!npcBody.headMerged) {
  for (void* smr : bodyHide) {
   if (WriteValue(RendererSetEnabled, smr, false)) npcBody.hiddenRenderers.push_back(smr);
  }
  npcBody.status = "已套用素體：" + npcBody.npcName + "（藏 " + std::to_string(npcBody.hiddenRenderers.size()) + " 件 / 留頭 " + std::to_string(headKeep.size()) + " 件）";
 } else {
  npcBody.status = "頭身合一或無分離身體（" + npcBody.npcName + "，保留原模型）";
 }
 npcBody.active = true;
 npcBody.drawLogged = false;
 Log("[NpcBody] Bound name=" + npcBody.npcName + " bip=" + std::to_string(mappedCount) +
     " scale=" + std::to_string(scale) + " keptHead=" + std::to_string(headKeep.size()) +
     " hiddenBody=" + std::to_string(npcBody.hiddenRenderers.size()) + " merged=" + std::to_string(npcBody.headMerged));
 return true;
}

namespace NpcMat {
inline std::string CleanNpcDisplayName(const std::string& raw) {
 std::string s = raw;
 const auto clonePos = s.find("(Clone)");
 if (clonePos != std::string::npos) s.resize(clonePos);
 while (!s.empty() && (s.back() == ' ' || s.back() == '_')) s.pop_back();
 if (s.empty()) s = "路人 NPC";
 if (s.size() > 28) s.resize(28);
 return s;
}
inline bool IsFxOrPropName(const std::string& lower) {
 static const char* kBad[]{
  "p_fx", "fx_", "_fx", "vfx", "eff_", "ptc_", "particle", "decal",
  "shadow", "weapon", "bullet", "proj_", "hit_", "canvas", "camera",
  "grass", "tree", "bush", "rock", "cloud", "water", "sky", "fog",
  "light", "probe", "volume", "ui_", "headlabel"
 };
 for (const char* b : kBad) if (lower.find(b) != std::string::npos) return true;
 return false;
}
inline bool LooksLikeCharacterName(const std::string& lower) {
 if (IsFxOrPropName(lower)) return false;
 static const char* kKeys[]{
  "npc", "chr_", "civil", "worker", "girl", "woman", "lady", "man", "male", "female",
  "citizen", "resident", "guard", "staff", "vendor", "merchant", "student", "postmodel",
  "avatar", "human", "villager", "endmin", "pelica"
 };
 for (const char* k : kKeys) if (lower.find(k) != std::string::npos) return true;
 return false;
}
} // namespace NpcMat

// Returns number of non-shadow active SkinnedMeshRenderers on go, and max bone palette count.
int CountCharacterSmrs(void* go, int& outMaxBones) {
 outMaxBones = 0;
 if (!Living(go) || !skinnedRenderer.type_object) return 0;
 bool includeInactive = false;
 void* compArgs[]{skinnedRenderer.type_object, &includeInactive};
 void* arr = Call(Components, go, compArgs);
 int cnt = 0, dim = 0;
 void* lenArgs[]{&dim};
 if (!arr || !Value(Length, arr, cnt, lenArgs) || cnt <= 0) return 0;
 int usable = 0;
 const int lim = std::min(cnt, 48);
 for (int i = 0; i < lim; ++i) {
  void* iArgs[]{&i};
  void* smr = Call(Item, arr, iArgs);
  if (!Living(smr)) continue;
  const std::string rn = ObjectName(smr);
  if (IsShadowProxyRendererName(rn)) continue;
  bool en = true;
  Value(RendererGetEnabled, smr, en);
  if (!en) continue;
  ++usable;
  void* boneArr = Call(MeshBones, smr);
  int bc = 0;
  if (boneArr && Value(Length, boneArr, bc, lenArgs) && bc > outMaxBones) outMaxBones = bc;
 }
 return usable;
}

// Strictly scans FEMALE squad/spawned operators AND FEMALE street/Valley IV NPCs
// (verified whitelist: npc_lady_*, npc_tpl_lady_*, npc_girl_*, etc.).
// Never locks Mesh_all, FX objects, props, machines, or male NPCs.
bool ScanHypnoAimTarget(bool force = false, bool verboseLog = false) {
 const ULONGLONG now = GetTickCount64();
 if (!force && hypnoAim.lastScanAt && now >= hypnoAim.lastScanAt && now - hypnoAim.lastScanAt < 140) {
  return hypnoAim.hasTarget;
 }
 hypnoAim.lastScanAt = now;

 auto clearAim = [&](const std::string& msg) {
  hypnoAim.hasTarget = false;
  hypnoAim.isNpc = false;
  hypnoAim.distanceM = 0.f;
  hypnoAim.targetKey.clear();
  hypnoAim.displayName.clear();
  hypnoAim.pins.reset();
  hypnoAim.targetGo = nullptr;
  hypnoAim.status = msg;
 };

 if (!hook) {
  hypnoAim.nearbyFemaleNpcs.clear();
  clearAim("遊戲入口尚未連接");
  return false;
 }
 void* cam = Call(CameraMain);
 void* main = Call(Main);
 void* mainModel = main ? Call(Model, main) : nullptr;
 void* mainGo = mainModel ? Call(ModelGo, mainModel) : nullptr;
 if (!Living(cam)) {
  clearAim("找不到遊戲主相機");
  return false;
 }

 constexpr float kMinDist = 0.35f;
 constexpr float kMaxDist = 10.0f;
 constexpr float kListMaxDist = 30.0f;
 constexpr float kReticleRadius = 0.28f;
 constexpr float kAimCenterX = 0.50f;
 constexpr float kAimCenterY = 0.48f;

 Pins scan;
 std::vector<void*> seen;
 std::vector<void*> operatorGos;
 auto alreadySeen = [&](void* go) -> bool {
  return std::find(seen.begin(), seen.end(), go) != seen.end();
 };
 if (Living(mainGo)) {
  seen.push_back(mainGo);
  operatorGos.push_back(mainGo);
 }
 auto isDescendantOfAny = [&](void* go, const std::vector<void*>& roots) -> bool {
  if (!Living(go) || roots.empty()) return false;
  void* tr = Call(GoTransform, go);
  for (int d = 0; d < 8 && Living(tr); ++d) {
   void* par = Call(Parent, tr);
   if (!Living(par)) break;
   void* parGo = Call(CompGetGo, par);
   if (Living(parGo) && std::find(roots.begin(), roots.end(), parGo) != roots.end()) return true;
   tr = par;
  }
  return false;
 };

 void* bestGo = nullptr;
 bool bestIsNpc = false;
 std::string bestKey, bestName;
 float bestDist = 0.f;
 float bestScore = 1e9f;

 float nearestOutDist = 1e9f;
 bool haveOutDist = false;
 int totalChecked = 0, inConeCount = 0;
 std::vector<NearbyFemaleNpcEntry> foundFemaleNpcs;

 auto considerFemaleTarget = [&](void* go, bool isNpc, const std::string& keyOpt, const std::string& nameOpt) {
  if (!Living(go) || alreadySeen(go)) return;
  bool activeHier = true;
  if (Value(GoActiveInHierarchy, go, activeHier) && !activeHier) return;
  seen.push_back(go);
  ++totalChecked;

  const std::string rawName = ObjectName(go);
  if (isNpc) {
   // Strict female NPC whitelist + reject Mesh_all / FX / male NPCs / operator child meshes!
   if (!FemaleNpcCatalog::IsFemaleNpcName(rawName)) return;
   if (isDescendantOfAny(go, operatorGos)) return;
  } else {
   // Strictly exclude male operators from hypnosis lock too!
   if (!keyOpt.empty() && OperatorRoster::Male(keyOpt)) return;
  }

  void* tr = Call(GoTransform, go);
  if (!Living(tr)) return;
  PoseMath::Vector3 pos{};
  if (!Value(Position, tr, pos) || !PoseMath::Finite(pos)) return;
  PoseMath::Vector3 aimPt{pos.x, pos.y + 1.15f, pos.z};
  PoseMath::Vector3 vp{};
  void* vpArgs[]{&aimPt};
  if (!Value(WorldToViewportPoint, cam, vp, vpArgs) || !PoseMath::Finite(vp)) return;
  if (vp.z < kMinDist) return;

  const float cDist = std::hypot(vp.x - kAimCenterX, vp.y - kAimCenterY);
  const bool inRect = (vp.x >= 0.02f && vp.x <= 0.98f && vp.y >= 0.02f && vp.y <= 0.98f);
  const bool inCone = inRect && (cDist <= kReticleRadius) && (vp.z <= kMaxDist);

  if (isNpc && vp.z <= kListMaxDist) {
   foundFemaleNpcs.push_back({
    "npc:" + rawName,
    FemaleNpcCatalog::DisplayNameZh(rawName),
    rawName,
    vp.z,
    inCone
   });
  }

  if (!inCone) {
   if (vp.z < nearestOutDist) {
    nearestOutDist = vp.z;
    haveOutDist = true;
   }
   return;
  }

  ++inConeCount;
  const float score = cDist * 2.2f + vp.z * 0.04f;
  if (score < bestScore) {
   bestScore = score;
   bestGo = scan.Keep(go);
   bestIsNpc = isNpc;
   bestDist = vp.z;
   if (!isNpc && !keyOpt.empty()) {
    bestKey = keyOpt;
    bestName = nameOpt.empty() ? CharacterNames::Name(keyOpt) : nameOpt;
   } else {
    bestKey = "npc:" + rawName;
    bestName = FemaleNpcCatalog::DisplayNameZh(rawName);
   }
  }
 };

 // 1. Party squad FEMALE operators
 EachPartner(scan, [&](void*, void* go, int) {
  if (!Living(go)) return;
  operatorGos.push_back(go);
  const std::string id = Presets::Identity(ObjectName(go));
  considerFemaleTarget(go, false, id, CharacterNames::Name(id));
 });

 // 2. Spawned female operator (from Summon menu)
 if (spawnedCharacter.object && Living(spawnedCharacter.object)) {
  operatorGos.push_back(spawnedCharacter.object);
  const std::string sid = !spawnedCharacter.identity.empty()
   ? spawnedCharacter.identity
   : Presets::Identity(ObjectName(spawnedCharacter.object));
  considerFemaleTarget(spawnedCharacter.object, false, sid, CharacterNames::Name(sid));
 }

 // 3. All active Unity Animator roots matching our strict FEMALE NPC whitelist (no Mesh_all, no male NPCs!)
 int dim = 0;
 void* lenArgs[]{&dim};
 int animCount = 0;
 if (animator.type_object) {
  void* findArgs[]{animator.type_object};
  void* arr = Call(FindCanvases, nullptr, findArgs);
  if (arr && Value(Length, arr, animCount, lenArgs) && animCount > 0) {
   const int lim = std::min(animCount, 512);
   for (int i = 0; i < lim; ++i) {
    void* iArgs[]{&i};
    void* anim = Call(Item, arr, iArgs);
    if (!Living(anim)) continue;
    void* go = Call(CompGetGo, anim);
    if (!Living(go)) continue;
    considerFemaleTarget(go, true, {}, {});
   }
  }
 }

 std::sort(foundFemaleNpcs.begin(), foundFemaleNpcs.end(),
           [](const NearbyFemaleNpcEntry& a, const NearbyFemaleNpcEntry& b) { return a.distanceM < b.distanceM; });
 hypnoAim.nearbyFemaleNpcs = foundFemaleNpcs;

 // Log the live Valley IV female NPC whitelist whenever it changes (so we can verify zero male NPCs / zero Mesh_all!).
 std::string sig;
 for (const auto& e : foundFemaleNpcs) sig += e.rawName + ";";
 if (sig != hypnoAim.lastRosterSig) {
  hypnoAim.lastRosterSig = sig;
  std::string summary;
  const size_t lim = std::min<size_t>(foundFemaleNpcs.size(), 16);
  for (size_t i = 0; i < lim; ++i) {
   if (i > 0) summary += ", ";
   summary += foundFemaleNpcs[i].rawName + "(" + std::to_string(foundFemaleNpcs[i].distanceM).substr(0, 4) + "m)";
  }
  Log("[FemaleNpcList] count=" + std::to_string(foundFemaleNpcs.size()) + " [" + summary + "]");
 }

 const bool wantDump = verboseLog || (!hypnoAim.lastDiagLogAt || now - hypnoAim.lastDiagLogAt >= 3000);
 if (wantDump) {
  hypnoAim.lastDiagLogAt = now;
  Log("[AimScan] anim=" + std::to_string(animCount) +
      " checked=" + std::to_string(totalChecked) +
      " femaleNpcs=" + std::to_string(foundFemaleNpcs.size()) +
      " inCone=" + std::to_string(inConeCount) +
      " hit=" + (bestGo ? (bestKey + "@" + std::to_string(bestDist).substr(0, 4) + "m") : std::string("none")));
 }

 if (!Living(bestGo)) {
  if (haveOutDist && nearestOutDist > kMaxDist) {
   char buf[96]{};
   std::snprintf(buf, sizeof(buf), "目標超出範圍（最近 %.1fm > 10.0m）", nearestOutDist);
   clearAim(buf);
  } else {
   clearAim("範圍內無女性目標 · 請將鏡頭對準女角或女NPC");
  }
  return false;
 }

 auto keepPins = std::make_unique<Pins>();
 void* pinnedGo = keepPins->Keep(bestGo);
 hypnoAim.pins = std::move(keepPins);
 hypnoAim.targetGo = pinnedGo;
 hypnoAim.hasTarget = true;
 hypnoAim.isNpc = bestIsNpc;
 hypnoAim.targetKey = bestKey;
 hypnoAim.displayName = bestName;
 hypnoAim.distanceM = bestDist;
 char buf[128]{};
 std::snprintf(buf, sizeof(buf), "%s%s (%.1fm)", bestIsNpc ? "[NPC] " : "", bestName.c_str(), bestDist);
 hypnoAim.status = buf;
 return true;
}

bool LockNearestScreenNpc() {
 if (!ScanHypnoAimTarget(true, true)) {
  npcBody.status = hypnoAim.status;
  return false;
 }
 if (!hypnoAim.isNpc) {
  npcBody.status = "準星對準的是隊員「" + hypnoAim.displayName + "」（無需路人素體替換）";
  return false;
 }
 npcBody.enabled = true;
 return BindNpcBodyGo(hypnoAim.targetGo);
}

void ExecutePendingHypnoCast() {
 if (!npcBody.castPending) return;
 npcBody.castPending = false;
 const auto wp = static_cast<HypnoEndfield::WeakPoint>(std::clamp(npcBody.castWeakPoint, 0, 4));
 if (!ScanHypnoAimTarget(true, true) || !hypnoAim.hasTarget || !Living(hypnoAim.targetGo)) {
  hypnoStatus = hypnoAim.status.empty() ? "目標不在範圍內，請將鏡頭對準目標" : hypnoAim.status;
  panelStatus = hypnoStatus;
  Log("[HypnoCast] Rejected: no target in reticle/range (" + hypnoStatus + ")");
  return;
 }
 const std::string key = hypnoAim.targetKey;
 const std::string name = hypnoAim.displayName;
 const bool isNpc = hypnoAim.isNpc;
 void* go = hypnoAim.targetGo;

 SwitchHypnoTarget(key, name, isNpc);
 {
  auto lp = std::make_unique<Pins>();
  hypnoLockedGo = lp->Keep(go);
  hypnoLockedPins = std::move(lp);
 }
 if (!isNpc) {
  workflow.draft.target = key;
  selectedIdentity = key;
  if (!pose.pins) pendingRoleSelection = key;
 } else {
  // Automatically apply the universal HypnoWorker female body to the hypnotized Valley IV / street NPC.
  npcBody.enabled = true;
  if (npcBody.npcGo != go || !npcBody.active) {
   BindNpcBodyGo(go);
  }
 }
 const auto before = hypnoSession.CurrentStage();
 hypnoSession.ApplyAction(HypnoEndfield::Action::FocusApp, wp, 1.0f);
 hypnoSessionsByKey[key] = hypnoSession;
 const auto after = hypnoSession.CurrentStage();
 SyncHypnoExpression(true);
 if (after != before) hypnoActivePhase = std::string(HypnoEndfield::RecommendedPhase(after));
 hypnoStatus = std::string(isNpc ? "已催眠 NPC：" : "已催眠：") + name +
               " · " + std::string(HypnoEndfield::StageNameZh(after)) +
               "（深度 " + std::to_string(int(std::round(hypnoSession.depth))) + "%）";
 panelStatus = hypnoStatus;
 Log("[HypnoCast] Hit " + std::string(isNpc ? "NPC" : "OP") + " key=" + key +
     " dist=" + std::to_string(hypnoAim.distanceM).substr(0, 4) + "m" +
     " depth=" + std::to_string(int(std::round(hypnoSession.depth))) + "%");
}

void PumpNpcBody(float) {
 // Keep live reticle scanning active for Hypno-Cam (handles both squad operators & Valley IV NPCs)
 if (hook && InteractionPanel::Editing() && !(pose.pins && pose.mode == Mode::Custom)) {
  ScanHypnoAimTarget(false, false);
 }
 ExecutePendingHypnoCast();
 if (npcBody.clearRequest) {
  npcBody.clearRequest = false;
  hypnoLockedPins.reset();
  hypnoLockedGo = nullptr;
  ClearNpcBodyBinding(false);
  npcBody.status = "已還原路人 NPC 原外觀";
  return;
 }
 if (npcBody.lockRequest) {
  npcBody.lockRequest = false;
  LockNearestScreenNpc();
 }
 if (!npcBody.enabled || !npcBody.active) return;
 if (!Living(npcBody.npcGo) || !Living(npcBody.npcRoot)) {
  ClearNpcBodyBinding(true);
  npcBody.status = "鎖定的 NPC 已離開場景";
  return;
 }
 if (!EnsureNpcBodyAssetLoaded() || npcBody.headMerged) {
  EaiLiquidD3D::ClearNpcBodyFrame();
  return;
 }
 if (!EnsureLiquidD3DMarker(liquidState.d3dTriedLitRetry)) return;

 void* cam = Call(CameraMain);
 EaiLiquidD3D::CameraSnapshot mainCam{};
 if (!Living(cam) || !CaptureUnityCameraSnapshot(cam, mainCam)) return;

 PoseMath::Vector3 npcPos{};
 if (Value(Position, npcBody.npcRoot, npcPos)) {
  npcPos.y += 0.9f;
  WriteValue(SetPosition, liquidState.d3dMarkerTr, npcPos);
  const float s = liquidState.d3dTriedLitRetry ? 0.08f : 3.2f;
  PoseMath::Vector3 sc{s, s, s};
  WriteValue(SetLocalScale, liquidState.d3dMarkerTr, sc);
  SetD3DMarkerActive(true);
 }

 EaiNpcBody::NpcBodyFrame frame{};
 frame.active = true;
 frame.boneCount = uint32_t(npcBody.asset.bones.size());
 for (uint32_t i = 0; i < frame.boneCount; ++i) {
  const auto& b = npcBody.bones[i];
  if (!b.valid || !Living(b.tr)) {
   NpcMat::Identity(&frame.skinMatrices[i * 16]);
   continue;
  }
  ReferenceMatrix world{};
  if (!Value(LocalToWorld, b.tr, world)) {
   NpcMat::Identity(&frame.skinMatrices[i * 16]);
   continue;
  }
  NpcMat::Mul(world.m, b.alignToHw, &frame.skinMatrices[i * 16]);
 }
 const PoseMath::Vector3 lightDir{0.35f, 0.85f, 0.38f};
 EaiLiquidD3D::PublishNpcBodyFrame(frame, mainCam, lightDir);

 const auto st = EaiLiquidD3D::GetNpcBodyStats();
 if (st.drawsRendered > 0 && !npcBody.drawLogged) {
  npcBody.drawLogged = true;
  Log("[NpcBody] D3D11 skinned body active! draws=" + std::to_string(st.drawsRendered) +
      " verts=" + std::to_string(st.lastVerts) + " idx=" + std::to_string(st.lastIndices));
 }
}
