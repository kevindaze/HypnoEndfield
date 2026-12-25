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
 std::vector<void*> clothRenderers; // Stage 1: outer uniform/clothes (S_npc_lady_cloth_*)
 std::vector<void*> bodyRenderers;  // Stage 2: native Endfield base body (S_npc_lady_body_*)
 int stripStage = 0;                // 0 = fully clothed, 1 = cloth stripped (native skin!), 2 = full nude hw_body
 int pendingStripStage = -1;
 std::array<NpcBodyBoundBone, EaiNpcBody::kMaxBones> bones{};
 int fallbackParent[EaiNpcBody::kMaxBones]{};
 float bodyScale = 1.0f;
 float offsetY = 0.0f;
 bool headMerged = false;
 bool active = false;
 bool drawLogged = false;
 bool useFk = false;
 bool hSceneActive = false;
 float fkWalkPhase = 0.f;
 float fkIdlePhase = 0.f;
 float hTime = 0.f;
 float hCrossfadeT = 1.f;
 std::shared_ptr<ImportedAnimation::Clip> hPartnerClip;
 std::array<PoseMath::Quaternion, EaiNpcBody::kMaxBones> fkPrevRot{};
 std::array<PoseMath::Vector3, EaiNpcBody::kMaxBones> fkPrevPos{};
 std::array<PoseMath::Quaternion, EaiNpcBody::kMaxBones> fkCurRot{};
 std::array<PoseMath::Vector3, EaiNpcBody::kMaxBones> fkCurPos{};
 bool fkPrevValid = false;
 void* headTrackTr = nullptr;
 PoseMath::Vector3 headBaseLocalPos{};
 PoseMath::Quaternion headBaseLocalRot{};
 bool headBaseSaved = false;
 struct DetachedHeadPart {
  void* tr = nullptr;
  std::string name;
  int boneIdx = 4; // 4 = Bip001_Head (hair/hs), 0 = Bip001_Pelvis (tail), 2 = Bip001_Spine2 (wing)
  bool useRootFrame = false;
  PoseMath::Vector3 baseLocalPos{};
  PoseMath::Quaternion baseLocalRot{};
  PoseMath::Vector3 relPosFromHead{};
  PoseMath::Quaternion relRotFromHead{};
 };
 std::vector<DetachedHeadPart> headParts;
 std::string autoAlignLogSig;
 PoseMath::Vector3 prevRootPos{};
 bool prevRootPosValid = false;
 float measuredSpeed = 0.f;
 bool lastWalkingLogged = false;
 int skinPreset = 0; // 0=自動, 1=白皙, 2=自然, 3=冷白, 4=暖麥, 5=深褐
 bool autoSkinValid = false;
 float autoSkinLin[3]{0.7379f, 0.5647f, 0.4564f};
 std::string autoSkinSource;
 std::string status = "尚未鎖定路人 NPC";
 bool castPending = false;
 int castWeakPoint = 0;
} npcBody;

inline std::string NpcSkinPresetLabel() {
 static const char* kLabels[]{
  "膚色:自動", "膚色:白皙", "膚色:自然", "膚色:冷白", "膚色:暖麥", "膚色:深褐"
 };
 const int idx = std::clamp(npcBody.skinPreset, 0, 5);
 if (idx == 0) {
  return npcBody.autoSkinValid ? "膚色:自動✓" : "膚色:自動";
 }
 return kLabels[idx];
}

inline void ResolveNpcSkinLinearRgb(float outRgb[3]) {
 static const float kPresets[6][3]{
  {0.8150f, 0.6550f, 0.5650f}, // 0 fallback: bright Endfield ivory-peach matching NPC faces under HDR ACES!
  {0.8650f, 0.7350f, 0.6650f}, // 1 白皙 (Porcelain ivory-pink)
  {0.7800f, 0.6100f, 0.5150f}, // 2 自然 (Perlica1.1 sunlit natural)
  {0.8000f, 0.7350f, 0.7050f}, // 3 冷白 (Cool pale)
  {0.6100f, 0.4350f, 0.3300f}, // 4 暖麥 (Healthy wheat tan)
  {0.3800f, 0.2450f, 0.1700f}, // 5 深褐 (Deep warm brown)
 };
 if (npcBody.skinPreset == 0 && npcBody.autoSkinValid) {
  outRgb[0] = npcBody.autoSkinLin[0];
  outRgb[1] = npcBody.autoSkinLin[1];
  outRgb[2] = npcBody.autoSkinLin[2];
  return;
 }
 const int idx = std::clamp(npcBody.skinPreset, 0, 5);
 outRgb[0] = kPresets[idx][0];
 outRgb[1] = kPresets[idx][1];
 outRgb[2] = kPresets[idx][2];
}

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
 static const char* kHeadWords[]{
  "head", "face", "hair", "_hs_", "hs_", "tail", "wing", "horn", "halo", "acc",
  "eye", "brow", "lash", "mouth", "teeth", "tongue", "ear", "bang", "ponytail", "hat", "glass"
 };
 for (const char* w : kHeadWords) if (lower.find(w) != std::string::npos) return true;
 return false;
}
} // namespace NpcMat

// Samples the NPC's native Endfield face/body diffuse texture on GPU before hiding body_*
// so fair/cool/warm/wheat/dark NPCs automatically match their own head skin tone!
// Endfield NPC faces are static MeshRenderers (P_npc_*_face_*_Static(Clone)/lod0) under Bip001_Head,
// NOT SkinnedMeshRenderers — so we scan BOTH MeshRenderers (pure face first!) and SMRs!
inline bool DetectNpcNativeSkinTone(void* npcGo, const std::vector<void*>& headKeep, const std::vector<void*>& bodyHide) {
 npcBody.autoSkinValid = false;
 npcBody.autoSkinSource.clear();
 npcBody.prevRootPosValid = false;
 npcBody.measuredSpeed = 0.f;
 npcBody.lastWalkingLogged = false;
 if (!runtime || !runtime->string_new || !methods[MatGetTexId].resolved.method_info ||
     !methods[MaterialHasProperty].resolved.method_info ||
     !methods[ShaderPropertyToId].resolved.method_info || !methods[TexGetNativePtr].resolved.method_info) {
  return false;
 }
 static const char* kTexProps[]{
  "_MainTex", "_BaseMap", "_DiffuseMap", "_AlbedoMap", "_BaseTex",
  "_FaceTex", "_SkinTex", "_ColorMap", "_Albedo", "_DiffuseTex"
 };
 std::vector<std::pair<std::string, int>> propIds;
 propIds.reserve(10);
 for (const char* pn : kTexProps) {
  int pid = 0;
  void* sObj = runtime->string_new(runtime->context, pn);
  if (!sObj) continue;
  void* args[]{sObj};
  if (Value(ShaderPropertyToId, nullptr, pid, args) && pid != 0) propIds.push_back({pn, pid});
 }
 if (propIds.empty()) return false;

 // Check a renderer's full parent path/object name for "face" (e.g. P_npc_lady_face_common_a_02_Static(Clone)/lod0)
 auto fullTag = [&](void* comp) -> std::string {
  std::string s = ObjectName(comp);
  void* tr = Call(ComponentTransform, comp);
  for (int d = 0; d < 3 && Living(tr); ++d) {
   s += " " + ObjectName(tr);
   tr = Call(Parent, tr);
  }
  return NpcMat::Lower(s);
 };

 auto tryRenderer = [&](void* r, bool isPureFace, bool dumpPropsIfMiss) -> bool {
  if (!Living(r)) return false;
  void* mats = Call(RendererSharedMaterials, r);
  int mc = 0, dim = 0; void* lenArgs[]{&dim};
  if (!mats || !Value(Length, mats, mc, lenArgs) || mc <= 0) return false;
  bool anyHit = false;
  for (int mi = 0; mi < mc && mi < 4; ++mi) {
   void* mArgs[]{&mi};
   void* mat = Call(Item, mats, mArgs);
   if (!Living(mat)) continue;
   for (const auto& [pname, pid] : propIds) {
    bool has = false;
    int pidVal = pid;
    void* pArgs[]{&pidVal};
    if (!Value(MaterialHasProperty, mat, has, pArgs) || !has) continue;
    void* tex = Call(MatGetTexId, mat, pArgs);
    if (!Living(tex)) continue;
    void* nativePtr = nullptr;
    if (!Value(TexGetNativePtr, tex, nativePtr) || !nativePtr) continue;
    anyHit = true;
    float rgb[3]{};
    uint32_t srcFmt = 0;
    bool srcIsSrgb = false;
    if (EaiLiquidD3D::SampleNativeTextureSkinColor(nativePtr, rgb, isPureFace, &srcFmt, &srcIsSrgb)) {
     const float lum = 0.299f * rgb[0] + 0.587f * rgb[1] + 0.114f * rgb[2];
     if (!isPureFace && lum < 0.42f) {
      Log("[NpcSkin] Rejected dark body atlas sample '" + ObjectName(r) + "' lum=" + std::to_string(lum).substr(0, 5));
      continue;
     }
     npcBody.autoSkinLin[0] = rgb[0];
     npcBody.autoSkinLin[1] = rgb[1];
     npcBody.autoSkinLin[2] = rgb[2];
     npcBody.autoSkinValid = true;
     npcBody.autoSkinSource = ObjectName(r) + ":" + pname;
     Log("[NpcSkin] Auto-matched '" + npcBody.npcName + "' from '" + npcBody.autoSkinSource +
         "' pureFace=" + std::to_string(int(isPureFace)) +
         " srcFmt=" + std::to_string(srcFmt) + " isSrgb=" + std::to_string(int(srcIsSrgb)) +
         " lin=(" + std::to_string(rgb[0]).substr(0, 5) + "," +
         std::to_string(rgb[1]).substr(0, 5) + "," +
         std::to_string(rgb[2]).substr(0, 5) + ")");
     return true;
    }
   }
   if (dumpPropsIfMiss && !anyHit && methods[MatGetTexPropNames].resolved.method_info) {
    void* pnames = Call(MatGetTexPropNames, mat);
    int pc = 0;
    if (pnames && Value(Length, pnames, pc, lenArgs) && pc > 0) {
     std::string joined;
     for (int pi = 0; pi < pc && pi < 16; ++pi) {
      void* idxA[]{&pi};
      void* strObj = Call(Item, pnames, idxA);
      if (!strObj) continue;
      if (!joined.empty()) joined += ",";
      char buf[128]{};
      runtime->copy_managed_string(runtime->context, strObj, buf, sizeof(buf));
      joined += buf;
     }
     Log("[NpcSkin] FaceTexProps mat='" + ObjectName(mat) + "' count=" + std::to_string(pc) + " props=[" + joined + "]");
    }
   }
  }
  return false;
 };

 // 1. BEST PATH: scan static MeshRenderers under npcGo for pure face texture (P_npc_*_face_*_Static/lod0)!
 if (Living(npcGo) && meshRendererClass.type_object) {
  bool includeInactive = false;
  void* compArgs[]{meshRendererClass.type_object, &includeInactive};
  void* mrArr = Call(Components, npcGo, compArgs);
  int mrCount = 0, dim = 0; void* lenArgs[]{&dim};
  if (mrArr && Value(Length, mrArr, mrCount, lenArgs) && mrCount > 0) {
   int dumped = 0;
   for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < mrCount; ++i) {
     void* iArgs[]{&i};
     void* mr = Call(Item, mrArr, iArgs);
     if (!Living(mr)) continue;
     const std::string tag = fullTag(mr);
     if (tag.find("face") == std::string::npos) continue;
     if (tag.find("shadow") != std::string::npos || tag.find("eye") != std::string::npos ||
         tag.find("brow") != std::string::npos || tag.find("lash") != std::string::npos ||
         tag.find("mouth") != std::string::npos || tag.find("teeth") != std::string::npos ||
         tag.find("ear") != std::string::npos) continue;
     const bool isLod0 = (tag.find("lod0") != std::string::npos);
     if ((pass == 0) != isLod0) continue;
     if (tryRenderer(mr, true, dumped < 2)) return true;
     ++dumped;
    }
   }
  }
 }

 // 2. Fallback: SMR head/face renderers, then safe bright body_* atlas
 for (void* smr : headKeep) {
  const std::string ln = NpcMat::Lower(ObjectName(smr));
  if (ln.find("hair") != std::string::npos || ln.find("_hs_") != std::string::npos ||
      ln.find("eye") != std::string::npos || ln.find("brow") != std::string::npos ||
      ln.find("lash") != std::string::npos || ln.find("tail") != std::string::npos ||
      ln.find("wing") != std::string::npos) continue;
  if (ln.find("face") == std::string::npos && ln.find("head") == std::string::npos) continue;
  if (tryRenderer(smr, true, false)) return true;
 }
 for (void* smr : bodyHide) {
  const std::string ln = NpcMat::Lower(ObjectName(smr));
  if (ln.find("cloth") != std::string::npos || ln.find("coat") != std::string::npos ||
      ln.find("skirt") != std::string::npos || ln.find("dress") != std::string::npos) continue;
  if (tryRenderer(smr, false, false)) return true;
 }
 Log("[NpcSkin] Auto-sample unavailable for '" + npcBody.npcName + "', using natural baseline");
 return false;
}

bool IsNpcBodyRenderActive() { return npcBody.active && npcBody.enabled && npcBody.assetLoaded; }
void* GetNpcBodyGoPtr() { return npcBody.npcGo; }
bool TryGetNpcBodyFkWorldPivot(std::string_view focus, PoseMath::Vector3& outPos) {
 if (!hypnoNpcHActiveFlag || !npcBody.active || !npcBody.useFk || !Living(npcBody.npcRoot)) return false;
 ReferenceMatrix rootW{};
 if (!Value(LocalToWorld, npcBody.npcRoot, rootW)) return false;
 auto toWorld = [&](const PoseMath::Vector3& lp) -> PoseMath::Vector3 {
  const float* m = rootW.m;
  return {
   m[0] * lp.x + m[4] * lp.y + m[8] * lp.z + m[12],
   m[1] * lp.x + m[5] * lp.y + m[9] * lp.z + m[13],
   m[2] * lp.x + m[6] * lp.y + m[10] * lp.z + m[14],
  };
 };
 if (focus == "mouth") {
  outPos = toWorld(npcBody.fkCurPos[4]); // Bip001_Head
  return PoseMath::Finite(outPos);
 }
 if (focus == "chest") {
  outPos = toWorld(npcBody.fkCurPos[2]); // Bip001_Spine2
  return PoseMath::Finite(outPos);
 }
 const auto p0 = toWorld(npcBody.fkCurPos[0]); // Bip001_Pelvis
 const auto p1 = toWorld(npcBody.fkCurPos[2]); // Bip001_Spine2
 outPos = {(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f + 0.06f, (p0.z + p1.z) * 0.5f};
 return PoseMath::Finite(outPos);
}

bool EnsureNpcBodyAssetLoaded() {
 if (npcBody.assetLoaded) return true;
 if (npcBody.assetTried) return false;
 npcBody.assetTried = true;
 std::vector<std::filesystem::path> candidates;
  if (!moduleFolder.empty()) {
   candidates.push_back((moduleFolder / "../../npc_body/perlica_body_female.hwb").lexically_normal());
   candidates.push_back((moduleFolder / "../../npc_body/hw_body_female.hwb").lexically_normal());
  }
  if (const auto settings = PanelSettingsPath(); !settings.empty()) {
   candidates.push_back(settings.parent_path() / "npc_body" / "perlica_body_female.hwb");
   candidates.push_back(settings.parent_path() / "npc_body" / "hw_body_female.hwb");
  }
  std::string err;
  for (const auto& p : candidates) {
   if (EaiNpcBody::LoadHwbFile(p, npcBody.asset, err)) {
    npcBody.assetLoaded = true;
    EaiLiquidD3D::SetNpcBodyAsset(&npcBody.asset);
    Log("[NpcBody] Loaded asset: " + p.string() +
        " fmt=" + (npcBody.asset.isV2 ? "HWB2(Perlica/BC7)" : "HWB1(Kikyo/BC1)") +
        " verts=" + std::to_string(npcBody.asset.header.vertexCount) +
        " tris=" + std::to_string(npcBody.asset.header.indexCount / 3) +
        " bones=" + std::to_string(npcBody.asset.header.boneCount) +
        " armDrop=" + std::to_string(npcBody.asset.armRestDropDeg).substr(0, 5));
    return true;
   }
  }
  npcBody.status = "找不到素體檔案 perlica_body_female.hwb";
 Log("[NpcBody] Asset load failed: " + err);
 return false;
}

void RestoreNpcBodyRenderers() {
 for (void* smr : npcBody.clothRenderers) {
  if (Living(smr)) WriteValue(RendererSetEnabled, smr, true);
 }
 for (void* smr : npcBody.bodyRenderers) {
  if (Living(smr)) WriteValue(RendererSetEnabled, smr, true);
 }
 for (void* smr : npcBody.hiddenRenderers) {
  if (Living(smr)) WriteValue(RendererSetEnabled, smr, true);
 }
 npcBody.clothRenderers.clear();
 npcBody.bodyRenderers.clear();
 npcBody.hiddenRenderers.clear();
 npcBody.stripStage = 0;
}

void ApplyNpcStripStage(int stage) {
 stage = std::clamp(stage, 0, 2);
 if (!npcBody.active) { npcBody.stripStage = 0; return; }
 if (npcBody.headMerged && stage >= 1) stage = 0;
 // In Endfield NPCs, S_npc_lady_cloth_* is the full torso/dress and S_npc_lady_body_* has its torso culled!
 // Therefore BOTH Stage 1 (bra+panties) and Stage 2 (nude) hide cloth+culled body and render hw_body_female.hwb
 // so the torso is NEVER invisible.
 const bool showHwBody = (stage >= 1);
 for (void* smr : npcBody.clothRenderers) {
  if (Living(smr)) WriteValue(RendererSetEnabled, smr, !showHwBody);
 }
 for (void* smr : npcBody.bodyRenderers) {
  if (Living(smr)) WriteValue(RendererSetEnabled, smr, !showHwBody);
 }
 npcBody.stripStage = stage;
 npcBody.drawLogged = false;
 if (stage == 0) {
  EaiLiquidD3D::ClearNpcBodyFrame();
  npcBody.status = "穿戴完整：" + npcBody.npcName;
 } else if (stage == 1) {
  npcBody.status = "內衣素體 (1/2)：" + npcBody.npcName;
 } else {
  npcBody.status = "全裸素體 (2/2)：" + npcBody.npcName;
 }
 Log("[NpcStrip] name=" + npcBody.npcName + " stage=" + std::to_string(stage) +
     " cloth=" + std::to_string(npcBody.clothRenderers.size()) +
     " body=" + std::to_string(npcBody.bodyRenderers.size()) +
     " hwBody=" + std::to_string(int(showHwBody)));
}

void ClearNpcBodyBinding(bool keepEnabled = true) {
 if (npcBody.headBaseSaved && npcBody.headTrackTr && Living(npcBody.headTrackTr)) {
  WriteValue(SetLocalPosition, npcBody.headTrackTr, npcBody.headBaseLocalPos);
  WriteRotation(npcBody.headTrackTr, npcBody.headBaseLocalRot);
 }
 for (const auto& hp : npcBody.headParts) {
  if (hp.tr && Living(hp.tr)) {
   WriteValue(SetLocalPosition, hp.tr, hp.baseLocalPos);
   WriteRotation(hp.tr, hp.baseLocalRot);
  }
 }
 npcBody.headParts.clear();
 npcBody.headTrackTr = nullptr;
 npcBody.headBaseSaved = false;
 npcBody.autoSkinValid = false;
 npcBody.autoSkinSource.clear();
 npcBody.prevRootPosValid = false;
 npcBody.measuredSpeed = 0.f;
 npcBody.lastWalkingLogged = false;
 RestoreNpcBodyRenderers();
 EaiLiquidD3D::ClearNpcBodyFrame();
 npcBody.pins.reset();
 npcBody.npcGo = npcBody.npcRoot = nullptr;
 npcBody.npcName.clear();
 npcBody.active = false;
 npcBody.headMerged = false;
 npcBody.drawLogged = false;
 npcBody.useFk = false;
 npcBody.hSceneActive = false;
 npcBody.hPartnerClip.reset();
 npcBody.fkPrevValid = false;
 npcBody.hCrossfadeT = 1.f;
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

 // For CPU-animated Valley IV NPCs (bones=0, bp=41, treeBip>=2), drive our own 21-bone FK solver
 // directly into the GPU-skinned hw_body_female.hwb shader (supports relaxed idle, Follow Me gait,
 // AND all 21 HypnoWorker female H-scene clips without needing Endfield's empty SMR.bones!).
 npcBody.useFk = false;
 const bool useRootAnchorFallback = (mappedCount < 6 && treeFoundCount >= 2);
 if (useRootAnchorFallback) {
  float rootScale = 1.28f;
  PoseMath::Vector3 rootPos{}, headPos{};
  void* headTr = npcBody.bones[4].tr; // Bip001_Head is bone index 4 in HWB1
  if (Value(Position, pRoot, rootPos) && headTr && Living(headTr) && Value(Position, headTr, headPos)) {
   const float dy = headPos.y - rootPos.y;
   if (dy > 0.9f && dy < 2.2f && npcBody.asset.header.neckY > 0.5f) {
    rootScale = std::clamp((dy - 0.04f) / npcBody.asset.header.neckY, 0.85f, 1.45f);
   }
  }
  if (headTr && Living(headTr) && headTr != pRoot) {
   npcBody.headTrackTr = headTr;
   npcBody.headBaseSaved = Value(LocalPosition, headTr, npcBody.headBaseLocalPos) &&
                           Rotation(headTr, npcBody.headBaseLocalRot);
   // Collect detached head/hair/headset SMR Transforms that are NOT already parented under headTr!
   PoseMath::Vector3 baseHeadWPos{};
   PoseMath::Quaternion baseHeadWRot{};
   const bool haveHeadW = Value(Position, headTr, baseHeadWPos) &&
                          Value(WorldRotation, headTr, baseHeadWRot) &&
                          PoseMath::Normalize(baseHeadWRot);
   if (haveHeadW) {
    const auto invHeadW = PoseMath::Inverse(baseHeadWRot);
    PoseMath::Vector3 baseRootWPos{};
    PoseMath::Quaternion baseRootWRot{};
    const bool haveRootW = Value(Position, pRoot, baseRootWPos) &&
                           Value(WorldRotation, pRoot, baseRootWRot) &&
                           PoseMath::Normalize(baseRootWRot);
    const auto invRootW = PoseMath::Inverse(baseRootWRot);
    for (void* smr : headKeep) {
     if (!Living(smr)) continue;
     const std::string smrLower = NpcMat::Lower(ObjectName(smr));
     const bool isTail = (smrLower.find("tail") != std::string::npos);
     const bool isWing = (!isTail && smrLower.find("wing") != std::string::npos);
     const int anchorBoneIdx = isTail ? 0 : (isWing ? 2 : 4);
     void* anchorTr = (isTail || isWing) ? npcBody.bones[anchorBoneIdx].tr : headTr;
     if (!Living(anchorTr)) anchorTr = headTr;
     void* smrTr = Call(ComponentTransform, smr);
     if (!Living(smrTr) || smrTr == pRoot || smrTr == anchorTr) continue;
     // Skip if already a descendant of its anchor bone (it automatically follows it!)
     bool underAnchor = false;
     for (void* cur = Call(Parent, smrTr); cur && cur != pRoot; cur = Call(Parent, cur)) {
      if (cur == anchorTr) { underAnchor = true; break; }
     }
     if (underAnchor) continue;
     void* pSmrTr = pins->Keep(smrTr);
     bool dup = false;
     for (const auto& ex : npcBody.headParts) if (ex.tr == pSmrTr) { dup = true; break; }
     if (dup) continue;
     NpcBodyState::DetachedHeadPart hp{};
     hp.tr = pSmrTr;
     hp.name = ObjectName(smr);
     hp.boneIdx = anchorBoneIdx;
     hp.useRootFrame = (isTail || isWing) && haveRootW;
     PoseMath::Vector3 pw{};
     PoseMath::Quaternion rw{};
     if (!Value(LocalPosition, pSmrTr, hp.baseLocalPos) || !Rotation(pSmrTr, hp.baseLocalRot) ||
         !Value(Position, pSmrTr, pw) || !Value(WorldRotation, pSmrTr, rw) || !PoseMath::Normalize(rw)) continue;
     if (hp.useRootFrame) {
      // For tail (Pelvis=0) & wing (Spine2=2), compute offset relative to the EXACT FK rest bone position
      // in clean Unity Y-up root frame so Stage 1 has ZERO snap and Endfield bone-local axes never twist it!
      const auto& rb = npcBody.asset.bones[anchorBoneIdx].restPos;
      const auto restOffW = PoseMath::Rotate(baseRootWRot, {rb[0] * rootScale, rb[1] * rootScale, rb[2] * rootScale});
      const PoseMath::Vector3 anchorWPos{baseRootWPos.x + restOffW.x, baseRootWPos.y + restOffW.y, baseRootWPos.z + restOffW.z};
      hp.relPosFromHead = PoseMath::Rotate(invRootW, {pw.x - anchorWPos.x, pw.y - anchorWPos.y, pw.z - anchorWPos.z});
      hp.relRotFromHead = PoseMath::Multiply(invRootW, rw);
      PoseMath::Normalize(hp.relRotFromHead);
     } else {
      hp.relPosFromHead = PoseMath::Rotate(invHeadW, {pw.x - baseHeadWPos.x, pw.y - baseHeadWPos.y, pw.z - baseHeadWPos.z});
      hp.relRotFromHead = PoseMath::Multiply(invHeadW, rw);
      PoseMath::Normalize(hp.relRotFromHead);
     }
     Log("[NpcBody] Attached detached " + std::string(isTail ? "tailPart" : (isWing ? "wingPart" : "headPart")) +
         "='" + hp.name + "' bone=" + std::to_string(hp.boneIdx) +
         " parent='" + (Living(Call(Parent, pSmrTr)) ? ObjectName(Call(Parent, pSmrTr)) : std::string("?")) +
         "' rel=(" + std::to_string(hp.relPosFromHead.x).substr(0, 6) + "," +
         std::to_string(hp.relPosFromHead.y).substr(0, 6) + "," +
         std::to_string(hp.relPosFromHead.z).substr(0, 6) + ")");
     npcBody.headParts.push_back(std::move(hp));
    }
   }
  }
  npcBody.bodyScale = rootScale;
  npcBody.useFk = true;
  npcBody.fkPrevValid = false;
  mappedCount = int(npcBody.asset.bones.size());
  Log("[NpcBody] 21-bone FK enabled for CPU-animated NPC '" + npcBody.npcName +
      "' scale=" + std::to_string(rootScale) + " headTrack=" + std::to_string(int(npcBody.headBaseSaved)) +
      " detachedHeadParts=" + std::to_string(npcBody.headParts.size()));
 }

 // Compute automatic uniform body scale from NPC neck-to-foot height vs HW neckY
 // (NEVER overwrite rootScale computed for CPU-animated FK NPCs!)
 float scale = npcBody.useFk ? npcBody.bodyScale : 1.32f;
 if (!npcBody.useFk) {
  if (hasBind[3] && (hasBind[15] || hasBind[19])) {
   const float footY = (hasBind[15] && hasBind[19]) ? (0.5f * (npcRestPos[15].y + npcRestPos[19].y) - 0.06f) : (hasBind[15] ? npcRestPos[15].y - 0.06f : npcRestPos[19].y - 0.06f);
   const float npcNeckToFoot = npcRestPos[3].y - footY;
   if (npcNeckToFoot > 0.7f && npcBody.asset.header.neckY > 0.5f) {
    scale = std::clamp(npcNeckToFoot / npcBody.asset.header.neckY, 0.70f, 1.35f);
   }
  }
  npcBody.bodyScale = scale;
 }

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
  // Automatically sample native Endfield skin color BEFORE hiding body_* renderers!
  DetectNpcNativeSkinTone(pGo, headKeep, bodyHide);
  // Classify outer clothes vs native base body for piece-by-piece HypnoWorker stripping!
  for (void* smr : bodyHide) {
   const std::string ln = NpcMat::Lower(ObjectName(smr));
   if (ln.find("cloth") != std::string::npos || ln.find("coat") != std::string::npos ||
       ln.find("skirt") != std::string::npos || ln.find("jacket") != std::string::npos ||
       ln.find("dress") != std::string::npos || ln.find("shirt") != std::string::npos) {
    npcBody.clothRenderers.push_back(smr);
   } else {
    npcBody.bodyRenderers.push_back(smr);
   }
  }
  // If no SMR matched cloth keywords, put all into clothRenderers so stage 1 still strips cleanly
  if (npcBody.clothRenderers.empty() && !npcBody.bodyRenderers.empty()) {
   npcBody.clothRenderers = std::move(npcBody.bodyRenderers);
  }
  // Start FULLY CLOTHED (stage 0)! Never auto-strip on hypnotize or Follow Me.
  ApplyNpcStripStage(0);
 } else {
  npcBody.status = "頭身合一或無分離身體（" + npcBody.npcName + "，保留原模型）";
 }
 npcBody.active = true;
 npcBody.drawLogged = false;
 Log("[NpcBody] Bound name=" + npcBody.npcName + " bip=" + std::to_string(mappedCount) +
     " scale=" + std::to_string(scale) + " keptHead=" + std::to_string(headKeep.size()) +
     " cloth=" + std::to_string(npcBody.clothRenderers.size()) +
     " body=" + std::to_string(npcBody.bodyRenderers.size()) + " merged=" + std::to_string(npcBody.headMerged));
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

 // 3. All active Unity Animator roots matching either:
 //    (a) playable female operators standing as world/Dijiang spaceship NPCs (e.g. chr_0022_bounda / Fluorite), or
 //    (b) strict FEMALE NPC whitelist (no Mesh_all, no male NPCs!).
 auto extractOperatorId = [](const std::string& raw) -> std::string {
  if (auto p = Presets::Identity(raw); !p.empty() && OperatorRoster::Known(p)) return p;
  const std::string lo = NpcMat::Lower(raw);
  const auto pos = lo.find("chr_");
  if (pos == std::string::npos) return {};
  for (const auto& [opId, _] : CharacterNames::All()) {
   if (opId == "chr_9000_endmin") continue;
   if (lo.compare(pos, opId.size(), opId) == 0) {
    const size_t after = pos + opId.size();
    if (after >= lo.size() || !std::isalnum(static_cast<unsigned char>(lo[after]))) return opId;
   }
  }
  return {};
 };
 std::vector<std::string> probeNames;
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
    const std::string raw = ObjectName(go);
    const std::string opId = extractOperatorId(raw);
    if (!opId.empty() && OperatorRoster::Known(opId)) {
     if (!OperatorRoster::Male(opId)) {
      considerFemaleTarget(go, false, opId, CharacterNames::Name(opId));
     }
     continue;
    }
    if (probeNames.size() < 12) {
     const std::string lo = NpcMat::Lower(raw);
     if ((lo.find("chr_") != std::string::npos || lo.find("spaceship") != std::string::npos ||
          lo.find("npc_") != std::string::npos || lo.find("bounda") != std::string::npos) &&
         !FemaleNpcCatalog::IsFemaleNpcName(raw) && !alreadySeen(go)) {
      probeNames.push_back(raw);
     }
    }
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
  if (!bestGo && !probeNames.empty()) {
   std::string joined;
   for (size_t i = 0; i < probeNames.size(); ++i) {
    if (i > 0) joined += ", ";
    joined += probeNames[i];
   }
   Log("[AimProbe] skipped=[" + joined + "]");
  }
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

namespace NpcFk {
inline PoseMath::Quaternion EulerDeg(float pitchX, float yawY, float rollZ) {
 constexpr float k = 0.00872664626f; // deg * pi / 360
 const float hx = pitchX * k, hy = yawY * k, hz = rollZ * k;
 const PoseMath::Quaternion qy{0.f, std::sin(hy), 0.f, std::cos(hy)};
 const PoseMath::Quaternion qx{std::sin(hx), 0.f, 0.f, std::cos(hx)};
 const PoseMath::Quaternion qz{0.f, 0.f, std::sin(hz), std::cos(hz)};
 auto q = PoseMath::Multiply(PoseMath::Multiply(qy, qx), qz);
 PoseMath::Normalize(q);
 return q;
}
inline PoseMath::Vector3 Sub(const PoseMath::Vector3& a, const PoseMath::Vector3& b) {
 return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline PoseMath::Vector3 Add(const PoseMath::Vector3& a, const PoseMath::Vector3& b) {
 return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline void BuildSkinMatrix(const float rootWorld[16], const PoseMath::Vector3& fkPos,
                            const PoseMath::Quaternion& fkRot, float scale,
                            const float restPos[3], float outMat[16]) {
 float tNegRest[16]{}, sMat[16]{}, rMat[16]{}, tPos[16]{}, tmp1[16]{}, tmp2[16]{}, localMat[16]{};
 NpcMat::MakeTrans(-restPos[0], -restPos[1], -restPos[2], tNegRest);
 NpcMat::MakeScale(scale, sMat);
 NpcMat::MakeFromQuat(fkRot, rMat);
 NpcMat::MakeTrans(fkPos.x, fkPos.y, fkPos.z, tPos);
 NpcMat::Mul(sMat, tNegRest, tmp1);
 NpcMat::Mul(rMat, tmp1, tmp2);
 NpcMat::Mul(tPos, tmp2, localMat);
 NpcMat::Mul(rootWorld, localMat, outMat);
}
} // namespace NpcFk

bool EvaluateNpcFkFromClip(const ImportedAnimation::Clip& clip, float timeSec, float scale,
                           std::array<PoseMath::Vector3, EaiNpcBody::kMaxBones>& outPos,
                           std::array<PoseMath::Quaternion, EaiNpcBody::kMaxBones>& outRot) {
 if (!clip.bindSnapshot || !clip.bindSnapshot->Valid()) return false;
 const auto& bs = *clip.bindSnapshot;
 const uint32_t nb = uint32_t(npcBody.asset.bones.size());

 std::map<std::string, const ImportedAnimation::Track*> trackByBone;
 for (const auto& tr : clip.tracks) {
  if (!tr.keys.empty()) trackByBone[tr.bone] = &tr;
 }
 std::map<std::string, PoseMath::Quaternion> clipModelRot;
 auto sampleLocal = [&](const std::string& name) -> PoseMath::Quaternion {
  if (auto it = trackByBone.find(name); it != trackByBone.end()) {
   return it->second->Sample(timeSec);
  }
  return {};
 };
 std::function<PoseMath::Quaternion(const std::string&)> evalModelRot = [&](const std::string& name) -> PoseMath::Quaternion {
  if (auto it = clipModelRot.find(name); it != clipModelRot.end()) return it->second;
  const auto lq = sampleLocal(name);
  PoseMath::Quaternion wq = lq;
  if (auto pit = bs.parents.find(name); pit != bs.parents.end() && !pit->second.empty() && pit->second != "Root") {
   wq = PoseMath::Multiply(evalModelRot(pit->second), lq);
   PoseMath::Normalize(wq);
  }
  clipModelRot[name] = wq;
  return wq;
 };

 // Pelvis world-ish position inside NPC root frame
 PoseMath::Vector3 pelvPos{0.f, npcBody.asset.header.hipY * scale, 0.f};
 if (auto pit = trackByBone.find("Bip001_Pelvis"); pit != trackByBone.end() && pit->second->keys.front().position) {
  const PoseMath::Vector3 pLocal = pit->second->SamplePosition(timeSec);
  PoseMath::Quaternion bipRot{};
  PoseMath::Vector3 bipPos{};
  if (auto bit = trackByBone.find("Bip001"); bit != trackByBone.end()) {
   bipRot = bit->second->Sample(timeSec);
   if (bit->second->keys.front().position) bipPos = bit->second->SamplePosition(timeSec);
  }
  const auto rotated = PoseMath::Rotate(bipRot, pLocal);
  // During synced H-scenes with Ryu, keep pelvis translation in exact clip-space (scale=1.0)
  // while bone lengths scale to npcBody.bodyScale so both actors share the exact ground/pelvis plane!
  const float clipScale = npcBody.hSceneActive ? 1.0f :
   ((bs.legHeight > 0.3f) ? std::clamp(scale * npcBody.asset.header.hipY / bs.legHeight, 0.7f, 1.35f) : 1.f);
  pelvPos = {(bipPos.x + rotated.x) * clipScale, std::max(0.02f, (bipPos.y + rotated.y) * clipScale), (bipPos.z + rotated.z) * clipScale};
 }

 const int* parents = npcBody.fallbackParent;
 for (uint32_t i = 0; i < nb; ++i) {
  const std::string name(npcBody.asset.bones[i].name);
  const auto cq = evalModelRot(name);
  PoseMath::Quaternion srcQ{};
  if (auto sit = bs.modelRotations.find(name); sit != bs.modelRotations.end()) srcQ = sit->second;
  auto hwQ = PoseMath::Multiply(cq, PoseMath::Inverse(srcQ));
  PoseMath::Normalize(hwQ);
  outRot[i] = hwQ;
  const int p = parents[i];
  if (p < 0) {
   outPos[i] = pelvPos;
  } else {
   const auto& rc = npcBody.asset.bones[i].restPos;
   const auto& rp = npcBody.asset.bones[p].restPos;
   const PoseMath::Vector3 off{(rc[0] - rp[0]) * scale, (rc[1] - rp[1]) * scale, (rc[2] - rp[2]) * scale};
   outPos[i] = NpcFk::Add(outPos[p], PoseMath::Rotate(outRot[p], off));
  }
 }
 return true;
}

void EvaluateNpcFkProcedural(float dt, float scale,
                             std::array<PoseMath::Vector3, EaiNpcBody::kMaxBones>& outPos,
                             std::array<PoseMath::Quaternion, EaiNpcBody::kMaxBones>& outRot) {
 npcBody.fkIdlePhase += dt * 1.9f;
 // Combine PumpHypnoFollow speed AND actual measured world-root velocity so walking ALWAYS animates!
 const float followSpd = (hypnoFollow.enabled && hypnoLockedIsNpc) ? hypnoFollow.currentSpeed : 0.f;
 const float effSpeed = std::max(followSpd, npcBody.measuredSpeed);
 const bool walking = effSpeed > 0.08f;
 if (walking != npcBody.lastWalkingLogged) {
  npcBody.lastWalkingLogged = walking;
  Log("[NpcWalk] walking=" + std::to_string(int(walking)) +
      " eff=" + std::to_string(effSpeed).substr(0, 5) +
      " follow=" + std::to_string(followSpd).substr(0, 5) +
      " root=" + std::to_string(npcBody.measuredSpeed).substr(0, 5));
 }
 const float amp = walking ? std::clamp(effSpeed / 0.55f, 0.72f, 1.15f) : 0.f;
 if (walking) npcBody.fkWalkPhase += dt * (7.8f + 2.2f * amp);

 const float sw = std::sin(npcBody.fkWalkPhase);
 const float breath = std::sin(npcBody.fkIdlePhase);
 std::array<PoseMath::Quaternion, EaiNpcBody::kMaxBones> local{};
 for (auto& q : local) q = {};

 // Pelvis subtle bounce + twist while walking, soft hip shift while idle
 local[0] = NpcFk::EulerDeg(walking ? 4.f * amp : 0.f, walking ? -sw * 5.5f * amp : breath * 1.2f, walking ? sw * 3.2f * amp : 0.f);
 // Spine & Spine2 breathing + counter-twist
 local[1] = NpcFk::EulerDeg(breath * 1.4f, walking ? sw * 4.5f * amp : 0.f, 0.f);
 local[2] = NpcFk::EulerDeg(breath * 1.6f, walking ? sw * 3.5f * amp : 0.f, 0.f);
 local[4] = NpcFk::EulerDeg(-breath * 1.2f, 0.f, 0.f);

 // Drop arms down naturally to sides relative to rest pose (HWB1 Kikyo = T-pose 0 deg, HWB2 Perlica = A-pose ~50.5 deg!):
 const float armDrop = std::max(0.f, 74.f - npcBody.asset.armRestDropDeg);
 local[5] = NpcFk::EulerDeg(0.f, 0.f, 4.f + breath * 1.0f);
 local[6] = NpcFk::EulerDeg(walking ? sw * 24.f * amp : 2.f, 0.f, armDrop);
 local[7] = NpcFk::EulerDeg(walking ? -(10.f + std::max(0.f, -sw) * 18.f * amp) : -10.f, 0.f, 0.f);
 local[9] = NpcFk::EulerDeg(0.f, 0.f, -4.f - breath * 1.0f);
 local[10] = NpcFk::EulerDeg(walking ? -sw * 24.f * amp : 2.f, 0.f, -armDrop);
 local[11] = NpcFk::EulerDeg(walking ? -(10.f + std::max(0.f, sw) * 18.f * amp) : -10.f, 0.f, 0.f);

 // Legs: natural straight stance when idle, crisp thigh/calf/foot stride when walking!
 local[13] = NpcFk::EulerDeg(walking ? -sw * 34.f * amp : 0.f, 0.f, 1.5f);
 local[14] = NpcFk::EulerDeg(walking ? (std::max(0.f, sw) * 44.f * amp + 5.f * amp) : 1.f, 0.f, 0.f);
 local[15] = NpcFk::EulerDeg(walking ? -sw * 10.f * amp : 0.f, 0.f, 0.f);
 local[17] = NpcFk::EulerDeg(walking ? sw * 34.f * amp : 0.f, 0.f, -1.5f);
 local[18] = NpcFk::EulerDeg(walking ? (std::max(0.f, -sw) * 44.f * amp + 5.f * amp) : 1.f, 0.f, 0.f);
 local[19] = NpcFk::EulerDeg(walking ? sw * 10.f * amp : 0.f, 0.f, 0.f);

 const float bobY = walking ? (std::fabs(sw) * 0.032f * amp) : (breath * 0.004f);
 const int* parents = npcBody.fallbackParent;
 const uint32_t nb = uint32_t(npcBody.asset.bones.size());
 for (uint32_t i = 0; i < nb; ++i) {
  const int p = parents[i];
  const auto& rc = npcBody.asset.bones[i].restPos;
  if (p < 0) {
   outPos[i] = {rc[0] * scale, rc[1] * scale + bobY, rc[2] * scale};
   outRot[i] = local[i];
  } else {
   const auto& rp = npcBody.asset.bones[p].restPos;
   const PoseMath::Vector3 off{(rc[0] - rp[0]) * scale, (rc[1] - rp[1]) * scale, (rc[2] - rp[2]) * scale};
   outPos[i] = NpcFk::Add(outPos[p], PoseMath::Rotate(outRot[p], off));
   outRot[i] = PoseMath::Multiply(outRot[p], local[i]);
   PoseMath::Normalize(outRot[i]);
  }
 }
}

void StartNpcHSceneClip(const std::shared_ptr<ImportedAnimation::Clip>& fClip) {
 if (!fClip) return;
 if (npcBody.fkPrevValid || npcBody.useFk) {
  npcBody.fkPrevPos = npcBody.fkCurPos;
  npcBody.fkPrevRot = npcBody.fkCurRot;
  npcBody.fkPrevValid = true;
  npcBody.hCrossfadeT = 0.f;
 } else {
  npcBody.hCrossfadeT = 1.f;
 }
 npcBody.hPartnerClip = fClip;
 npcBody.hTime = 0.f;
 npcBody.hSceneActive = true;
}

void StopNpcHSceneClip() {
 if (!npcBody.hSceneActive) return;
 npcBody.fkPrevPos = npcBody.fkCurPos;
 npcBody.fkPrevRot = npcBody.fkCurRot;
 npcBody.fkPrevValid = true;
 npcBody.hCrossfadeT = 0.f;
 npcBody.hSceneActive = false;
 npcBody.hPartnerClip.reset();
 npcBody.hTime = 0.f;
}

// Synchronized male protagonist (Ryu / main actor) driver for NPC H-scenes.
// Shares npcBody.hTime so male & female stay 100% phase-locked, aligns Ryu using the
// calibrated 1|@root offset from pairs.json, and cleanly restores Ryu on StopH.
struct NpcMaleBone {
 void* bone = nullptr;
 size_t track = 0;
 bool hasPos = false;
 PoseMath::Quaternion baseRot{};
 PoseMath::Quaternion writtenRot{};
 PoseMath::Quaternion blendFromRot{};
 bool wroteRot = false;
 bool blendFromRotValid = false;
 PoseMath::Vector3 basePos{};
 PoseMath::Vector3 writtenPos{};
 PoseMath::Vector3 blendFromPos{};
 bool wrotePos = false;
 bool blendFromPosValid = false;
 bool holdRot = false;
 bool holdPos = false;
 PoseMath::Vector3 heldPos{};
};

struct NpcMaleHState {
 bool active = false;
 std::unique_ptr<Pins> pins;
 void* mainRoot = nullptr;
 void* mainGo = nullptr;
 uint64_t lease = 0;
 bool savedPlacement = false;
 PoseMath::Vector3 origPos{};
 PoseMath::Quaternion origRot{};
 bool anchorValid = false;
 PoseMath::Vector3 anchorNpcPos{};
 PoseMath::Quaternion anchorNpcRot{};
 PoseMath::Vector3 rootOffsetLocal{}; // 1|@root offset in meters (partner relative to male)
 std::shared_ptr<ImportedAnimation::Clip> clip;
 std::vector<NpcMaleBone> bones;
 float xfT = 1.f;
 std::string clipId;
} npcMaleH;

void StopNpcMaleH() {
 if (!npcMaleH.active) return;
 for (auto& b : npcMaleH.bones) {
  if (!Living(b.bone)) continue;
  if (b.wroteRot) WriteRotation(b.bone, b.baseRot);
  if (b.wrotePos) WriteValue(SetLocalPosition, b.bone, b.basePos);
 }
 if (npcMaleH.savedPlacement && Living(npcMaleH.mainRoot)) {
  WriteValue(SetPosition, npcMaleH.mainRoot, npcMaleH.origPos);
  WriteValue(SetWorldRotation, npcMaleH.mainRoot, npcMaleH.origRot);
 }
 if (leases && npcMaleH.lease && npcMaleH.mainRoot) {
  leases->release(npcMaleH.mainRoot, id, npcMaleH.lease);
 }
 Log("[HypnoNpcH] Male protagonist released & restored clip=" + npcMaleH.clipId);
 npcMaleH.bones.clear();
 npcMaleH.clip.reset();
 npcMaleH.pins.reset();
 npcMaleH.mainRoot = nullptr;
 npcMaleH.mainGo = nullptr;
 npcMaleH.lease = 0;
 npcMaleH.savedPlacement = false;
 npcMaleH.anchorValid = false;
 npcMaleH.active = false;
 npcMaleH.clipId.clear();
}

bool StartOrSwapNpcMaleH(const std::string& posKey, const std::string& phase) {
 if (!leases || !hook) return false;
 std::string lp = phase;
 for (char& c : lp) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
 std::string mClipId = "hw_" + posKey + "_" + lp + "_m";
 auto it = animationLibrary.find(mClipId);
 if (it == animationLibrary.end()) {
  mClipId = "hw_" + posKey + "_weak_m";
  it = animationLibrary.find(mClipId);
 }
 if (it == animationLibrary.end() || !it->second) {
  Log("[HypnoNpcH] Missing male clip: " + mClipId);
  return false;
 }
 const auto mClip = it->second;

 // Resolve calibrated 1|@root offset from pairs.json (in meters, partner relative to male).
 // CRITICAL: pairs.json 1|@root is added ON TOP OF clip->distance (+0.40m along male +Z)!
 // Verified against live host.log Root applied for seijoui: 0.40 + (-0.269) = +0.131m EXACT!
 const float pairDist = (mClip->distance > 0.f && mClip->distance < 2.0f) ? mClip->distance : 0.40f;
 PoseMath::Vector3 r1Offset{0.f, 0.f, pairDist};
 const std::string pairId = FindHypnoPairId(posKey, phase);
 if (!pairId.empty()) {
  if (const auto* pair = pairedAnimations.Find(pairId)) {
   const auto rv = pair->base.bones.Get("1|@root");
   r1Offset = {rv[0] * 0.01f, rv[1] * 0.01f, pairDist + rv[2] * 0.01f};
  }
 }

 void* mainEnt = Call(Main);
 void* mainModel = mainEnt ? Call(Model, mainEnt) : nullptr;
 void* mainGo = mainModel ? Call(ModelGo, mainModel) : nullptr;
 void* mainRoot = Living(mainGo) ? Call(GoTransform, mainGo) : nullptr;
 if (!Living(mainGo) || !Living(mainRoot)) {
  Log("[HypnoNpcH] Male main actor unavailable");
  return false;
 }

 // Fast path: crossfade in-place on existing bound male skeleton!
 if (npcMaleH.active && npcMaleH.mainRoot == mainRoot && !npcMaleH.bones.empty()) {
  for (auto& b : npcMaleH.bones) {
   PoseMath::Quaternion curR{};
   if (Living(b.bone) && Rotation(b.bone, curR)) { b.blendFromRot = curR; b.blendFromRotValid = true; }
   PoseMath::Vector3 curP{};
   if (b.hasPos && Living(b.bone) && Value(LocalPosition, b.bone, curP)) { b.blendFromPos = curP; b.blendFromPosValid = true; }
  }
  std::map<std::string, size_t> trIdx;
  for (size_t i = 0; i < mClip->tracks.size(); ++i) trIdx[mClip->tracks[i].bone] = i;
  for (auto& b : npcMaleH.bones) {
   const std::string bn = Living(b.bone) ? ObjectName(b.bone) : std::string{};
   auto tit = trIdx.find(bn);
   if (tit != trIdx.end()) {
    b.track = tit->second;
    b.holdRot = false;
    b.hasPos = !mClip->tracks[b.track].keys.empty() && mClip->tracks[b.track].keys.front().position.has_value();
    b.holdPos = !b.hasPos;
   } else {
    b.track = mClip->tracks.size();
    b.holdRot = true;
   }
  }
  npcMaleH.clip = mClip;
  npcMaleH.clipId = mClipId;
  npcMaleH.rootOffsetLocal = r1Offset;
  npcMaleH.xfT = 0.f;
  Log("[HypnoNpcH] Male crossfade swap -> " + mClipId + " off=(" +
      std::to_string(r1Offset.x) + "," + std::to_string(r1Offset.y) + "," + std::to_string(r1Offset.z) + ")");
  return true;
 }

 StopNpcMaleH();
 auto pins = std::make_unique<Pins>();
 void* pGo = pins->Keep(mainGo);
 void* pRoot = pins->Keep(mainRoot);
 uint64_t lease = leases->acquire(pRoot, id);
 if (!lease) {
  Log("[HypnoNpcH] Male pose lease busy");
  return false;
 }
 std::vector<Pose::FullBone> catalog;
 if (!WalkBones(pRoot, 0, *pins, catalog, true)) {
  leases->release(pRoot, id, lease);
  Log("[HypnoNpcH] Male WalkBones failed");
  return false;
 }
 std::map<std::string, void*> nodeByName;
 std::map<std::string, void*> nodeByPath;
 for (const auto& entry : catalog) {
  const std::string nm = ObjectName(entry.bone);
  if (nodeByName.find(nm) == nodeByName.end()) nodeByName[nm] = entry.bone;
  nodeByPath[entry.info.key] = entry.bone;
 }

 std::vector<NpcMaleBone> bound;
 std::vector<void*> chain;
 for (size_t i = 0; i < mClip->tracks.size(); ++i) {
  const auto& tr = mClip->tracks[i];
  void* target = nullptr;
  if (auto pit = nodeByPath.find(tr.bonePath); pit != nodeByPath.end() && ObjectName(pit->second) == tr.bone) {
   target = pit->second;
  } else if (auto nit = nodeByName.find(tr.bone); nit != nodeByName.end()) {
   target = nit->second;
  }
  if (!Living(target)) continue;
  NpcMaleBone b{};
  b.bone = target;
  b.track = i;
  b.hasPos = !tr.keys.empty() && tr.keys.front().position.has_value();
  if (!Rotation(target, b.baseRot)) continue;
  if (b.hasPos && !Value(LocalPosition, target, b.basePos)) continue;
  bound.push_back(b);
  for (void* cur = target; cur && cur != pRoot && chain.size() < 256; ) {
   if (std::find(chain.begin(), chain.end(), cur) == chain.end()) chain.push_back(cur);
   cur = pins->Keep(Call(Parent, cur));
  }
 }
 if (bound.size() < 6) {
  leases->release(pRoot, id, lease);
  Log("[HypnoNpcH] Male bound too few bones=" + std::to_string(bound.size()));
  return false;
 }
 for (void* node : chain) {
  if (!Living(node)) continue;
  auto existing = std::find_if(bound.begin(), bound.end(), [&](const NpcMaleBone& b) { return b.bone == node; });
  if (existing == bound.end()) {
   NpcMaleBone hold{};
   hold.bone = node;
   hold.track = mClip->tracks.size();
   hold.holdRot = true;
   hold.holdPos = true;
   if (!Rotation(node, hold.baseRot) || !Value(LocalPosition, node, hold.heldPos)) continue;
   hold.basePos = hold.heldPos;
   bound.push_back(hold);
  } else if (!existing->hasPos) {
   existing->holdPos = true;
   if (Value(LocalPosition, node, existing->heldPos)) existing->basePos = existing->heldPos;
  }
 }

 npcMaleH.origPos = {};
 npcMaleH.origRot = {};
 npcMaleH.savedPlacement = Value(Position, pRoot, npcMaleH.origPos) && Value(WorldRotation, pRoot, npcMaleH.origRot);
 npcMaleH.anchorNpcPos = {};
 npcMaleH.anchorNpcRot = {};
 npcMaleH.anchorValid = Living(npcBody.npcRoot) &&
                        Value(Position, npcBody.npcRoot, npcMaleH.anchorNpcPos) &&
                        Value(WorldRotation, npcBody.npcRoot, npcMaleH.anchorNpcRot) &&
                        PoseMath::Normalize(npcMaleH.anchorNpcRot);
 npcMaleH.pins = std::move(pins);
 npcMaleH.mainGo = pGo;
 npcMaleH.mainRoot = pRoot;
 npcMaleH.lease = lease;
 npcMaleH.rootOffsetLocal = r1Offset;
 npcMaleH.clip = mClip;
 npcMaleH.clipId = mClipId;
 npcMaleH.bones = std::move(bound);
 npcMaleH.xfT = 1.f;
 npcMaleH.active = true;
 const std::string mainCharName = Presets::Identity(ObjectName(pGo));
 Log("[HypnoNpcH] Male protagonist joined H-scene! main=" + mainCharName +
     " clip=" + mClipId + " bones=" + std::to_string(npcMaleH.bones.size()) +
     " anchor=(" + std::to_string(npcMaleH.anchorNpcPos.x) + "," + std::to_string(npcMaleH.anchorNpcPos.y) + "," + std::to_string(npcMaleH.anchorNpcPos.z) + ")" +
     " orig=(" + std::to_string(npcMaleH.origPos.x) + "," + std::to_string(npcMaleH.origPos.y) + "," + std::to_string(npcMaleH.origPos.z) + ")" +
     " off=(" + std::to_string(r1Offset.x) + "," + std::to_string(r1Offset.y) + "," + std::to_string(r1Offset.z) + ")");
 return true;
}

void UpdateNpcMaleH(float dt, float syncTime,
                    const std::array<PoseMath::Vector3, EaiNpcBody::kMaxBones>& npcTargetPos,
                    const std::array<PoseMath::Quaternion, EaiNpcBody::kMaxBones>& npcTargetRot,
                    const ReferenceMatrix& npcRootWorld) {
 if (!npcMaleH.active || !npcMaleH.clip) return;
 if (!Living(npcMaleH.mainRoot) || !Living(npcBody.npcRoot) || !leases || !leases->owns(npcMaleH.mainRoot, id, npcMaleH.lease)) {
  StopNpcMaleH();
  return;
 }
 // Use the IMMUTABLE anchor captured at H-scene start (never chase live moving transforms!).
 if (!npcMaleH.anchorValid) {
  npcMaleH.anchorValid = Value(Position, npcBody.npcRoot, npcMaleH.anchorNpcPos) &&
                         Value(WorldRotation, npcBody.npcRoot, npcMaleH.anchorNpcRot) &&
                         PoseMath::Normalize(npcMaleH.anchorNpcRot);
 }
 if (npcMaleH.anchorValid) {
  // Automatic body-proportion contact solver (works for ANY NPC height & ALL 21 H positions!):
  //   1. Classify active orifice bone & exact measured HWB1 vertex-centroid offset from that bone.
  //   2. Compare the LIVE scaled NPC orifice world position against the reference female (scale=1.0)
  //      bone/orifice position inside anchorNpcPos/anchorNpcRot at the exact same syncTime.
  //   3. Shift maleRoot by (liveNpcOrifice - refNpcOrifice) so penis meets vulva/chest/mouth automatically!
  int orificeBone = 0; // Bip001_Pelvis (vaginal / anal / sumata)
  // Exact measured orifice offset from bone pivot stored directly in HWB2/HWB1 asset!
  PoseMath::Vector3 orificeLocal{
   npcBody.asset.vulvaPos[0],
   npcBody.asset.vulvaPos[1] - npcBody.asset.pelvisY,
   npcBody.asset.vulvaPos[2] - npcBody.asset.bones[0].restPos[2]
  };
  const char* orificeMode = "vulva";
  if (hypnoPendingNpcPosKey == "fella" || hypnoPendingNpcPosKey == "irruma") {
   orificeBone = 4; // Bip001_Head (oral)
   orificeLocal = {0.f, 0.0475f, 0.0877f};
   orificeMode = "mouth";
  } else if (hypnoPendingNpcPosKey == "paizuri") {
   orificeBone = 2; // Bip001_Spine2 (cleavage)
   orificeLocal = {
    npcBody.asset.cleavagePos[0],
    npcBody.asset.cleavagePos[1] - npcBody.asset.spine2Y,
    npcBody.asset.cleavagePos[2] - npcBody.asset.bones[2].restPos[2]
   };
   orificeMode = "cleavage";
  }

  // Live scaled NPC orifice world position on hw_body_female.hwb
  const PoseMath::Vector3 scaledLocal{
   orificeLocal.x * npcBody.bodyScale,
   orificeLocal.y * npcBody.bodyScale,
   orificeLocal.z * npcBody.bodyScale
  };
  const auto oRot = PoseMath::Rotate(npcTargetRot[orificeBone], scaledLocal);
  const PoseMath::Vector3 liveNpcLocal{
   npcTargetPos[orificeBone].x + oRot.x,
   npcTargetPos[orificeBone].y + oRot.y,
   npcTargetPos[orificeBone].z + oRot.z
  };
  const float* m = npcRootWorld.m;
  const PoseMath::Vector3 liveOrificeW{
   m[0] * liveNpcLocal.x + m[4] * liveNpcLocal.y + m[8] * liveNpcLocal.z + m[12],
   m[1] * liveNpcLocal.x + m[5] * liveNpcLocal.y + m[9] * liveNpcLocal.z + m[13],
   m[2] * liveNpcLocal.x + m[6] * liveNpcLocal.y + m[10] * liveNpcLocal.z + m[14]
  };

  // Reference female orifice world position (scale=1.0 operator baseline that pairs.json 1|@root was calibrated for)
  PoseMath::Vector3 autoDelta{};
  if (npcBody.hPartnerClip && npcBody.hPartnerClip->bindSnapshot && npcBody.hPartnerClip->bindSnapshot->Valid()) {
   std::array<PoseMath::Vector3, EaiNpcBody::kMaxBones> refPos{};
   std::array<PoseMath::Quaternion, EaiNpcBody::kMaxBones> refRot{};
   if (EvaluateNpcFkFromClip(*npcBody.hPartnerClip, syncTime, 1.0f, refPos, refRot)) {
    const auto rOff = PoseMath::Rotate(refRot[orificeBone], orificeLocal);
    const PoseMath::Vector3 refLocal{
     refPos[orificeBone].x + rOff.x,
     refPos[orificeBone].y + rOff.y,
     refPos[orificeBone].z + rOff.z
    };
    const PoseMath::Vector3 refOrificeW{
     m[0] * refLocal.x + m[4] * refLocal.y + m[8] * refLocal.z + m[12],
     m[1] * refLocal.x + m[5] * refLocal.y + m[9] * refLocal.z + m[13],
     m[2] * refLocal.x + m[6] * refLocal.y + m[10] * refLocal.z + m[14]
    };
    autoDelta = {
     std::clamp(liveOrificeW.x - refOrificeW.x, -0.80f, 0.80f),
     std::clamp(liveOrificeW.y - refOrificeW.y, -0.80f, 0.80f),
     std::clamp(liveOrificeW.z - refOrificeW.z, -0.80f, 0.80f)
    };
    const std::string sig = hypnoPendingNpcPosKey + "|" + npcBody.npcName + "|" + std::to_string(int(npcBody.bodyScale * 100.f));
    if (sig != npcBody.autoAlignLogSig) {
     npcBody.autoAlignLogSig = sig;
     Log("[NpcAutoAlign] pos=" + hypnoPendingNpcPosKey + " mode=" + orificeMode +
         " scale=" + std::to_string(npcBody.bodyScale) +
         " live=(" + std::to_string(liveOrificeW.x) + "," + std::to_string(liveOrificeW.y) + "," + std::to_string(liveOrificeW.z) + ")" +
         " ref=(" + std::to_string(refOrificeW.x) + "," + std::to_string(refOrificeW.y) + "," + std::to_string(refOrificeW.z) + ")" +
         " autoDelta=(" + std::to_string(autoDelta.x) + "," + std::to_string(autoDelta.y) + "," + std::to_string(autoDelta.z) + ")");
    }
   }
  }

  const auto worldOff = PoseMath::Rotate(npcMaleH.anchorNpcRot, npcMaleH.rootOffsetLocal);
  const PoseMath::Vector3 malePos{
   npcMaleH.anchorNpcPos.x - worldOff.x + autoDelta.x,
   npcMaleH.anchorNpcPos.y - worldOff.y + autoDelta.y,
   npcMaleH.anchorNpcPos.z - worldOff.z + autoDelta.z
  };
  WriteValue(SetPosition, npcBody.npcRoot, npcMaleH.anchorNpcPos);
  WriteValue(SetWorldRotation, npcBody.npcRoot, npcMaleH.anchorNpcRot);
  WriteValue(SetPosition, npcMaleH.mainRoot, malePos);
  WriteValue(SetWorldRotation, npcMaleH.mainRoot, npcMaleH.anchorNpcRot);
 }
 if (npcMaleH.xfT < 1.f) npcMaleH.xfT = std::min(1.f, npcMaleH.xfT + dt / 0.22f);
 const float u = npcMaleH.xfT;
 const float sm = u * u * (3.f - 2.f * u);
 const float sampleT = (npcMaleH.clip->duration > 0.f) ? std::fmod(std::max(0.f, syncTime), npcMaleH.clip->duration) : 0.f;

 for (auto& b : npcMaleH.bones) {
  if (!Living(b.bone)) continue;
  if (b.holdPos) {
   if (WriteValue(SetLocalPosition, b.bone, b.heldPos)) { b.writtenPos = b.heldPos; b.wrotePos = true; }
  } else if (b.hasPos && b.track < npcMaleH.clip->tracks.size()) {
   PoseMath::Vector3 p = npcMaleH.clip->tracks[b.track].SamplePosition(sampleT);
   if (sm < 1.f && b.blendFromPosValid) p = PoseMath::Lerp(b.blendFromPos, p, sm);
   if (WriteValue(SetLocalPosition, b.bone, p)) { b.writtenPos = p; b.wrotePos = true; }
  }
  PoseMath::Quaternion r = b.holdRot ? b.baseRot : (b.track < npcMaleH.clip->tracks.size() ? npcMaleH.clip->tracks[b.track].Sample(sampleT) : b.baseRot);
  if (sm < 1.f && !b.holdRot && b.blendFromRotValid) r = PoseMath::Nlerp(b.blendFromRot, r, sm);
  if (WriteRotation(b.bone, r)) { b.writtenRot = r; b.wroteRot = true; }
 }
 if (npcMaleH.xfT >= 1.f) {
  for (auto& b : npcMaleH.bones) { b.blendFromRotValid = false; b.blendFromPosValid = false; }
 }
}

void PumpNpcBody(float dt) {
 const float safeDt = (std::isfinite(dt) && dt > 0.f) ? std::min(dt, 0.05f) : (1.f / 60.f);
 // Keep live reticle scanning active for Hypno-Cam (handles both squad operators & Valley IV NPCs)
 if (hook && InteractionPanel::Editing() && !(pose.pins && pose.mode == Mode::Custom) && !npcBody.hSceneActive) {
  ScanHypnoAimTarget(false, false);
 }
 if (hypnoPendingNpcHStop) {
  hypnoPendingNpcHStop = false;
  hypnoNpcHActiveFlag = false;
  StopNpcMaleH();
  StopNpcHSceneClip();
  if (npcBody.headBaseSaved && npcBody.headTrackTr && Living(npcBody.headTrackTr)) {
   WriteValue(SetLocalPosition, npcBody.headTrackTr, npcBody.headBaseLocalPos);
   WriteRotation(npcBody.headTrackTr, npcBody.headBaseLocalRot);
  }
 }
 if (hypnoPendingNpcHStart) {
  hypnoPendingNpcHStart = false;
  if (hypnoLockedGo && Living(hypnoLockedGo) && (npcBody.npcGo != hypnoLockedGo || !npcBody.active)) {
   npcBody.enabled = true;
   BindNpcBodyGo(hypnoLockedGo);
  }
  // Automatically switch to nude body (stage 2) ONLY when entering an H-scene (never on Follow Me!)
  if (npcBody.active && !npcBody.headMerged && npcBody.stripStage < 2) {
   ApplyNpcStripStage(2);
  }
  if (npcBody.active && npcBody.useFk) {
   std::string lp = hypnoPendingNpcPhase;
   for (char& c : lp) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
   std::string clipId = "hw_" + hypnoPendingNpcPosKey + "_" + lp + "_f";
   auto it = animationLibrary.find(clipId);
   if (it == animationLibrary.end()) {
    clipId = "hw_" + hypnoPendingNpcPosKey + "_weak_f";
    it = animationLibrary.find(clipId);
   }
   if (it != animationLibrary.end() && it->second) {
    StartNpcHSceneClip(it->second);
    StartOrSwapNpcMaleH(hypnoPendingNpcPosKey, hypnoPendingNpcPhase);
    Log("[HypnoNpcH] Playing synced 21-bone FK clip=" + clipId + " dur=" + std::to_string(it->second->duration));
   } else {
    Log("[HypnoNpcH] Missing female clip: " + clipId);
   }
  }
 }
 ExecutePendingHypnoCast();
 if (npcBody.clearRequest) {
  npcBody.clearRequest = false;
  StopNpcMaleH();
  ClearNpcBodyBinding(false);
  npcBody.status = "已還原路人 NPC 原外觀";
  return;
 }
 if (npcBody.lockRequest) {
  npcBody.lockRequest = false;
  LockNearestScreenNpc();
 }
 if (npcBody.pendingStripStage >= 0) {
  const int st = npcBody.pendingStripStage;
  npcBody.pendingStripStage = -1;
  if (!npcBody.active && hypnoLockedGo && Living(hypnoLockedGo)) {
   npcBody.enabled = true;
   BindNpcBodyGo(hypnoLockedGo);
  }
  ApplyNpcStripStage(st);
 }
 if (!npcBody.enabled || !npcBody.active) return;
 // Render hw_body_female.hwb at BOTH Stage 1 (bra+panties) and Stage 2 (nude), or during H-scene!
 // At Stage 0 (fully clothed), keep 100% original Endfield NPC outfit untouched.
 if (npcBody.stripStage < 1 && !npcBody.hSceneActive) {
  EaiLiquidD3D::ClearNpcBodyFrame();
  return;
 }
 if (!Living(npcBody.npcGo) || !Living(npcBody.npcRoot)) {
  StopNpcMaleH();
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
  if (npcBody.prevRootPosValid && safeDt > 1e-4f) {
   const float rawSpd = std::hypot(npcPos.x - npcBody.prevRootPos.x, npcPos.z - npcBody.prevRootPos.z) / safeDt;
   // Clamp teleport spikes (>10 m/s) and smooth for crisp walk/stop transitions
   const float clamped = (rawSpd > 10.f) ? 0.f : rawSpd;
   npcBody.measuredSpeed += (clamped - npcBody.measuredSpeed) * (1.f - std::exp(-12.f * safeDt));
  }
  npcBody.prevRootPos = npcPos;
  npcBody.prevRootPosValid = true;
  npcPos.y += 0.9f;
  WriteValue(SetPosition, liquidState.d3dMarkerTr, npcPos);
  const float s = liquidState.d3dTriedLitRetry ? 0.08f : 3.2f;
  PoseMath::Vector3 sc{s, s, s};
  WriteValue(SetLocalScale, liquidState.d3dMarkerTr, sc);
  SetD3DMarkerActive(true);
 }

 // Also keep d3dMarker anchored to the exact locked H-scene spot (never chasing patrol drift!)
 if (npcBody.hSceneActive && npcMaleH.anchorValid) {
  npcPos = npcMaleH.anchorNpcPos;
  npcPos.y += 0.9f;
  WriteValue(SetPosition, liquidState.d3dMarkerTr, npcPos);
  WriteValue(SetPosition, npcBody.npcRoot, npcMaleH.anchorNpcPos);
  WriteValue(SetWorldRotation, npcBody.npcRoot, npcMaleH.anchorNpcRot);
 }
 EaiNpcBody::NpcBodyFrame frame{};
 frame.active = true;
 frame.boneCount = uint32_t(npcBody.asset.bones.size());
 frame.underwearMask = (npcBody.stripStage == 1 && !npcBody.hSceneActive) ? 1.f : 0.f;
 frame.bodyMode = npcBody.asset.isV2 ? 1.f : 0.f;
 frame.skinBase[0] = npcBody.asset.baseSkinLin[0];
 frame.skinBase[1] = npcBody.asset.baseSkinLin[1];
 frame.skinBase[2] = npcBody.asset.baseSkinLin[2];
 if (npcBody.asset.isV2) {
  ResolveNpcSkinLinearRgb(frame.skinTint);
 }

 if (npcBody.useFk) {
  ReferenceMatrix rootWorld{};
  if (npcBody.hSceneActive && npcMaleH.anchorValid) {
   // Lock patrolling/walking NPCs ROCK-SOLID to the immutable H-scene anchor BEFORE building rootWorld
   // so Endfield's patrol/locomotion script can NEVER make the body, head, tail, or male drift during sex!
   WriteValue(SetPosition, npcBody.npcRoot, npcMaleH.anchorNpcPos);
   WriteValue(SetWorldRotation, npcBody.npcRoot, npcMaleH.anchorNpcRot);
   NpcMat::MakeFromQuat(npcMaleH.anchorNpcRot, rootWorld.m);
   rootWorld.m[12] = npcMaleH.anchorNpcPos.x;
   rootWorld.m[13] = npcMaleH.anchorNpcPos.y;
   rootWorld.m[14] = npcMaleH.anchorNpcPos.z;
   npcBody.measuredSpeed = 0.f;
   npcBody.prevRootPos = npcMaleH.anchorNpcPos;
   npcBody.prevRootPosValid = true;
  } else {
   if (!Value(LocalToWorld, npcBody.npcRoot, rootWorld)) return;
  }

  std::array<PoseMath::Vector3, EaiNpcBody::kMaxBones> targetPos{};
  std::array<PoseMath::Quaternion, EaiNpcBody::kMaxBones> targetRot{};
  bool evaluatedClip = false;
  if (npcBody.hSceneActive && npcBody.hPartnerClip && npcBody.hPartnerClip->duration > 0.f) {
   npcBody.hTime += safeDt * animationSpeed;
   npcBody.hTime = std::fmod(npcBody.hTime, npcBody.hPartnerClip->duration);
   evaluatedClip = EvaluateNpcFkFromClip(*npcBody.hPartnerClip, npcBody.hTime, npcBody.bodyScale, targetPos, targetRot);
   UpdateNpcMaleH(safeDt, npcBody.hTime, targetPos, targetRot, rootWorld);
  }
  if (!evaluatedClip) {
   EvaluateNpcFkProcedural(safeDt, npcBody.bodyScale, targetPos, targetRot);
  }

  // Smooth 0.22s crossfade across idle/walk/H-position transitions
  if (npcBody.fkPrevValid && npcBody.hCrossfadeT < 1.f) {
   npcBody.hCrossfadeT = std::min(1.f, npcBody.hCrossfadeT + safeDt / 0.22f);
   const float u = npcBody.hCrossfadeT;
   const float sm = u * u * (3.f - 2.f * u);
   for (uint32_t i = 0; i < frame.boneCount; ++i) {
    npcBody.fkCurPos[i] = PoseMath::Lerp(npcBody.fkPrevPos[i], targetPos[i], sm);
    npcBody.fkCurRot[i] = PoseMath::Nlerp(npcBody.fkPrevRot[i], targetRot[i], sm);
   }
  } else {
   npcBody.fkCurPos = targetPos;
   npcBody.fkCurRot = targetRot;
  }

  for (uint32_t i = 0; i < frame.boneCount; ++i) {
   NpcFk::BuildSkinMatrix(rootWorld.m, npcBody.fkCurPos[i], npcBody.fkCurRot[i],
                          npcBody.bodyScale, npcBody.asset.bones[i].restPos, &frame.skinMatrices[i * 16]);
  }

  // Sync NPC's original head/face/hair/headset anchor Transform(s) flush onto the FK Head
  // in ALL body-replaced states (Stage 1 underwear, Stage 2 nude, AND H-scene)!
  if (npcBody.headBaseSaved && npcBody.headTrackTr && Living(npcBody.headTrackTr) &&
      (npcBody.stripStage >= 1 || npcBody.hSceneActive)) {
   const float* m = rootWorld.m;
   const auto& hp = npcBody.fkCurPos[4];
   const PoseMath::Vector3 worldHead{
    m[0] * hp.x + m[4] * hp.y + m[8] * hp.z + m[12],
    m[1] * hp.x + m[5] * hp.y + m[9] * hp.z + m[13],
    m[2] * hp.x + m[6] * hp.y + m[10] * hp.z + m[14],
   };
   WriteValue(SetPosition, npcBody.headTrackTr, worldHead);
   PoseMath::Quaternion rootWorldQ{};
   PoseMath::Quaternion worldHeadQ{};
   bool haveHeadQ = false;
   const bool haveRootQ = (npcBody.hSceneActive && npcMaleH.anchorValid)
    ? ((rootWorldQ = npcMaleH.anchorNpcRot), PoseMath::Normalize(rootWorldQ))
    : (Value(WorldRotation, npcBody.npcRoot, rootWorldQ) && PoseMath::Normalize(rootWorldQ));
   if (haveRootQ) {
    constexpr PoseMath::Quaternion kCamToHead{0.5f, -0.5f, -0.5f, 0.5f};
    worldHeadQ = PoseMath::Multiply(PoseMath::Multiply(rootWorldQ, npcBody.fkCurRot[4]), kCamToHead);
    haveHeadQ = PoseMath::Normalize(worldHeadQ);
    if (haveHeadQ) WriteValue(SetWorldRotation, npcBody.headTrackTr, worldHeadQ);
   }
   // Also move any detached head/hair/headset (Head=4), tail (Pelvis=0), and wing (Spine2=2) SMRs!
   if (haveHeadQ) {
    for (const auto& part : npcBody.headParts) {
     if (!part.tr || !Living(part.tr)) continue;
     if (part.useRootFrame && part.boneIdx >= 0 && part.boneIdx < int(EaiNpcBody::kMaxBones)) {
      const auto& bp = npcBody.fkCurPos[part.boneIdx];
      const PoseMath::Vector3 boneWPos{
       m[0] * bp.x + m[4] * bp.y + m[8] * bp.z + m[12],
       m[1] * bp.x + m[5] * bp.y + m[9] * bp.z + m[13],
       m[2] * bp.x + m[6] * bp.y + m[10] * bp.z + m[14],
      };
      auto boneWQ = PoseMath::Multiply(rootWorldQ, npcBody.fkCurRot[part.boneIdx]);
      if (PoseMath::Normalize(boneWQ)) {
       const auto rOff = PoseMath::Rotate(boneWQ, part.relPosFromHead);
       const PoseMath::Vector3 partPos{boneWPos.x + rOff.x, boneWPos.y + rOff.y, boneWPos.z + rOff.z};
       auto partRot = PoseMath::Multiply(boneWQ, part.relRotFromHead);
       if (PoseMath::Normalize(partRot)) {
        WriteValue(SetPosition, part.tr, partPos);
        WriteValue(SetWorldRotation, part.tr, partRot);
       }
      }
      continue;
     }
     const auto rOff = PoseMath::Rotate(worldHeadQ, part.relPosFromHead);
     const PoseMath::Vector3 partPos{worldHead.x + rOff.x, worldHead.y + rOff.y, worldHead.z + rOff.z};
     auto partRot = PoseMath::Multiply(worldHeadQ, part.relRotFromHead);
     if (PoseMath::Normalize(partRot)) {
      WriteValue(SetPosition, part.tr, partPos);
      WriteValue(SetWorldRotation, part.tr, partRot);
     }
    }
   }
  }
 } else {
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
 }
 const PoseMath::Vector3 lightDir{0.35f, 0.85f, 0.38f};
 EaiLiquidD3D::PublishNpcBodyFrame(frame, mainCam, lightDir);

 const auto st = EaiLiquidD3D::GetNpcBodyStats();
 if (st.drawsRendered > 0 && !npcBody.drawLogged) {
  npcBody.drawLogged = true;
  Log("[NpcBody] D3D11 skinned body active! draws=" + std::to_string(st.drawsRendered) +
      " verts=" + std::to_string(st.lastVerts) + " idx=" + std::to_string(st.lastIndices) +
      " underwear=" + std::to_string(int(frame.underwearMask > 0.5f)));
 }
}

void PinNpcHSceneAnchorPreRender() {
 if (!npcBody.hSceneActive || !npcMaleH.anchorValid) return;
 if (Living(npcBody.npcRoot)) {
  WriteValue(SetPosition, npcBody.npcRoot, npcMaleH.anchorNpcPos);
  WriteValue(SetWorldRotation, npcBody.npcRoot, npcMaleH.anchorNpcRot);
 }
 if (Living(liquidState.d3dMarkerTr)) {
  PoseMath::Vector3 mp = npcMaleH.anchorNpcPos;
  mp.y += 0.9f;
  WriteValue(SetPosition, liquidState.d3dMarkerTr, mp);
 }
 // Re-pin head/hair/hs/tail onto exact immutable anchor matrix so late patrol ticks cause ZERO drift!
 if (npcBody.useFk && npcBody.headBaseSaved && npcBody.headTrackTr && Living(npcBody.headTrackTr)) {
  float m[16]{};
  NpcMat::MakeFromQuat(npcMaleH.anchorNpcRot, m);
  m[12] = npcMaleH.anchorNpcPos.x;
  m[13] = npcMaleH.anchorNpcPos.y;
  m[14] = npcMaleH.anchorNpcPos.z;
  const auto& hp = npcBody.fkCurPos[4];
  const PoseMath::Vector3 worldHead{
   m[0] * hp.x + m[4] * hp.y + m[8] * hp.z + m[12],
   m[1] * hp.x + m[5] * hp.y + m[9] * hp.z + m[13],
   m[2] * hp.x + m[6] * hp.y + m[10] * hp.z + m[14],
  };
  WriteValue(SetPosition, npcBody.headTrackTr, worldHead);
  constexpr PoseMath::Quaternion kCamToHead{0.5f, -0.5f, -0.5f, 0.5f};
  auto worldHeadQ = PoseMath::Multiply(PoseMath::Multiply(npcMaleH.anchorNpcRot, npcBody.fkCurRot[4]), kCamToHead);
  if (PoseMath::Normalize(worldHeadQ)) {
   WriteValue(SetWorldRotation, npcBody.headTrackTr, worldHeadQ);
   for (const auto& part : npcBody.headParts) {
    if (!part.tr || !Living(part.tr)) continue;
    if (part.useRootFrame && part.boneIdx >= 0 && part.boneIdx < int(EaiNpcBody::kMaxBones)) {
     const auto& bp = npcBody.fkCurPos[part.boneIdx];
     const PoseMath::Vector3 boneWPos{
      m[0] * bp.x + m[4] * bp.y + m[8] * bp.z + m[12],
      m[1] * bp.x + m[5] * bp.y + m[9] * bp.z + m[13],
      m[2] * bp.x + m[6] * bp.y + m[10] * bp.z + m[14],
     };
     auto boneWQ = PoseMath::Multiply(npcMaleH.anchorNpcRot, npcBody.fkCurRot[part.boneIdx]);
     if (PoseMath::Normalize(boneWQ)) {
      const auto rOff = PoseMath::Rotate(boneWQ, part.relPosFromHead);
      const PoseMath::Vector3 partPos{boneWPos.x + rOff.x, boneWPos.y + rOff.y, boneWPos.z + rOff.z};
      auto partRot = PoseMath::Multiply(boneWQ, part.relRotFromHead);
      if (PoseMath::Normalize(partRot)) {
       WriteValue(SetPosition, part.tr, partPos);
       WriteValue(SetWorldRotation, part.tr, partRot);
      }
     }
     continue;
    }
    const auto rOff = PoseMath::Rotate(worldHeadQ, part.relPosFromHead);
    const PoseMath::Vector3 partPos{worldHead.x + rOff.x, worldHead.y + rOff.y, worldHead.z + rOff.z};
    auto partRot = PoseMath::Multiply(worldHeadQ, part.relRotFromHead);
    if (PoseMath::Normalize(partRot)) {
     WriteValue(SetPosition, part.tr, partPos);
     WriteValue(SetWorldRotation, part.tr, partRot);
    }
   }
  }
 }
}
