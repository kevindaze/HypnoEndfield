// Free-camera UNIVERSAL EFMI cloth pull & strip runtime.
// - Strictly active ONLY when Free Camera is ON and Bone Adjustment Mode is OFF.
// - Zero hardcoded character/mod name tables: binds ANY unknown/renamed/future EFMI mod
//   automatically via live d3d11.dll GPU render hit-probing.
// - Zero regex guessing: evaluates the mod's 3DMigoto INI directly via EfmiIniEval
//   and re-evaluates live after every strip/restore for arbitrary multi-layer outfits.

struct ClothPullBoneBind {
 void* bone = nullptr;
 ClothPull::Mat4 bindPose{};
 ClothPull::Mat4 invBindPose{};
 ClothPull::Vec3 bindOrigin{};
};

struct ClothPullSample {
 int boneIdx = -1;
 ClothPull::Vec3 bindPos{};
 ClothPull::Vec3 boneLocalPos{};
};

struct ClothPullBufferSlice {
 std::filesystem::path file;
 int stride = 16;
 const ExternalMesh::Bytes* baseline = nullptr;
 ExternalMesh::Bytes deformed;
 std::vector<uint32_t> vertexIndices;
 uint64_t slotKey = 0;
 bool submitted = false;
 bool sidecarWritten = false;
 bool hiddenByNan = false;
 ULONGLONG lastSidecarWriteAt = 0;
};

struct ClothPullCachedDrawMesh {
 std::vector<ClothPullSample> verts;
 std::vector<std::array<uint32_t, 3>> tris;
 ClothPull::Vec3 bmin{1e9f, 1e9f, 1e9f};
 ClothPull::Vec3 bmax{-1e9f, -1e9f, -1e9f};
 bool hasBounds = false;
};

struct ClothPullGarmentRuntime {
 EfmiIniEval::LiveGarment def;
 float softRadius = 0.24f;
 bool hiddenByNan = false;
 std::vector<ClothPullBufferSlice> buffers;
 std::vector<ClothPullSample> samples;
 std::vector<std::array<uint32_t, 3>> pickTris;
};

struct ClothPullStrippedRecord {
 int modIndex = -1;
 std::string modSpace;
 std::string controlBinding;
 std::string displayName;
 float previousValue = 0.0f;
 bool usedNanFallback = false;
 std::vector<std::filesystem::path> nanFiles;
 std::vector<uint64_t> nanSlotKeys;
};

struct ClothPullCompiledMod {
 bool valid = false;
 EfmiIniEval::Program program;
 bool hasPullable = false;
 std::filesystem::path probeVb0;
};

struct ClothPullActorBinding {
 int actor = 1; // 1 = partner, 0 = main
 std::string identity;
 void* modelGo = nullptr;
 void* rootBone = nullptr;
 void* headBone = nullptr;
 int modIndex = -1;
 std::unique_ptr<Pins> pins;
 std::vector<ClothPullBoneBind> bones;
 std::map<std::string, float> livePersist;
 std::map<std::wstring, ExternalMesh::Bytes> fileCache;
 std::set<std::wstring> oversizedFiles;
 std::map<EfmiIniEval::ActiveDraw, ClothPullCachedDrawMesh> drawMeshCache;
 std::vector<ClothPullGarmentRuntime> garments;
 std::vector<ClothPullSample> occluderVerts;
 std::vector<std::array<uint32_t, 3>> occluderTris;
};

struct ClothPullProxyLimb {
 void* boneA = nullptr;
 void* boneB = nullptr; // nullptr => sphere/octahedron at boneA; non-null => 6-sided limb prism A->B
 float radius = 0.09f;
};

struct ClothPullProxyActor {
 int actor = 0;
 void* modelGo = nullptr;
 std::unique_ptr<Pins> pins;
 std::vector<ClothPullProxyLimb> limbs;
};

enum class ClothPullPhase { Idle, Dragging, Rebounding, Detaching };

struct ClothPullGpuProbeState {
 enum class Stage { Idle, ScanRange, Disambiguate };
 enum class StepPhase { Ready, Settling, Measuring };
 Stage stage = Stage::Idle;
 StepPhase stepPhase = StepPhase::Ready;
 std::string targetIdentity;
 int targetActorRole = 1;
 void* targetModelGo = nullptr;
 void* targetRootBone = nullptr;
 std::unique_ptr<Pins> targetPins;
 std::vector<int> candidates;
 std::vector<std::pair<size_t, size_t>> rangeStack;
 std::pair<size_t, size_t> currentRange{0, 0};
 std::vector<std::pair<int, ULONGLONG>> activeMods; // {modIdx, scanRangeLeafMisses}
 size_t disambigIdx = 0;
 std::vector<uint64_t> activeSlots;
 bool sentinelActive = false;
 ULONGLONG baselineHits = 0;
 ULONGLONG baselineMisses = 0;
 ULONGLONG ambientHitsMax = 0;
 ULONGLONG startedAt = 0;
 ULONGLONG stepPhaseAt = 0;
 int stepTicks = 0;
};

struct ClothPullRuntime {
 bool enabled = true;
 float thresholdCm = 9.0f;
 bool overlayActive = false;
 ULONGLONG lastScanAt = 0;
 uint64_t catalogGeneration = 0;
 uint64_t nextSlotCounter = 0;
 std::string status = "自由鏡頭未啟用（非骨架模式生效）";

 std::vector<ClothPullCompiledMod> catalog;
 std::map<std::string, int> gpuBoundMods; // role identity -> GPU-proven modIndex (>= 0 only)
 std::map<std::string, ULONGLONG> gpuProbeRetryAfter; // cooldown before re-probing unbound actor
 ClothPullGpuProbeState probe;

 std::vector<ClothPullActorBinding> actors;
 std::vector<ClothPullProxyActor> proxyOccluders;
 std::vector<ClothPullStrippedRecord> strippedStack;

 ClothPullPhase phase = ClothPullPhase::Idle;
 int activeActorIdx = -1;
 int activeGarmentIdx = -1;
 int activeSampleIdx = -1;
 ClothPull::Vec3 activeBoneLocalPos{};
 ClothPull::Vec3 grabBindPos{};
 ClothPull::Vec3 anchorWorldPos{};
 float grabDepth = 1.0f;
 float cursorNormX = 0.5f, cursorNormY = 0.5f;
 ClothPull::Vec3 currentWorldPull{};
 ClothPull::Vec3 reboundVel{};
 ClothPull::Vec3 detachWorldDir{};
 float currentTension = 0.0f;
 float detachTimer = 0.0f;

 std::mutex inputMutex;
 struct PendingInput {
  bool hasBegin = false;
  int beginGarmentGlobal = -1;
  int beginSample = -1;
  float beginX = 0.f, beginY = 0.f;
  bool hasMove = false;
  float moveX = 0.f, moveY = 0.f;
  bool hasEnd = false;
  bool hasCancel = false;
 } pending;
} clothPull;

// Disjoint high slot key spaces ('CLOT' and 'PRBE') never colliding with mouthContact's keys.
constexpr uint64_t kClothPullSlotKeyBase  = 0x434C4F5400000100ULL;
constexpr uint64_t kClothPullProbeSlotBase = 0x5052424500000100ULL;
constexpr size_t kClothPullFastFollowLimit = 8u * 1024u * 1024u;
constexpr size_t kClothPullRamCacheLimit   = 16u * 1024u * 1024u;
constexpr size_t kClothPullSidecarLimit    = 64u * 1024u * 1024u;

constexpr uint64_t kClothPullProbeSentinelSlot = kClothPullProbeSlotBase + 31;

void ClothPullClearProbeSlots(bool keepSentinel = false) {
 const bool hasSubmit = ConnectMouthRenderer() && mouthContact.submitInstance != nullptr;
 if (!clothPull.probe.activeSlots.empty()) {
  if (hasSubmit) {
   for (uint64_t sk : clothPull.probe.activeSlots) {
    mouthContact.submitInstance(nullptr, sk, 0.f, 0.f, 0.f, nullptr, 0);
   }
  }
  clothPull.probe.activeSlots.clear();
 }
 if (!keepSentinel && clothPull.probe.sentinelActive) {
  if (hasSubmit) {
   mouthContact.submitInstance(nullptr, kClothPullProbeSentinelSlot, 0.f, 0.f, 0.f, nullptr, 0);
  }
  clothPull.probe.sentinelActive = false;
 }
}

void ClothPullEnsureProbeSentinel() {
 if (clothPull.probe.sentinelActive) return;
 if (!ConnectMouthRenderer() || !mouthContact.submitInstance) return;
 static const uint8_t kSentinelByte = 0;
 if (mouthContact.submitInstance(
      L"__eai_probe_sentinel__", kClothPullProbeSentinelSlot,
      99999.f, 99999.f, 99999.f, &kSentinelByte, 1)) {
  clothPull.probe.sentinelActive = true;
 }
}

void ClothPullAbortProbe() {
 ClothPullClearProbeSlots(false);
 clothPull.probe.stage = ClothPullGpuProbeState::Stage::Idle;
 clothPull.probe.stepPhase = ClothPullGpuProbeState::StepPhase::Ready;
 clothPull.probe.targetPins.reset();
 clothPull.probe.targetModelGo = nullptr;
 clothPull.probe.targetRootBone = nullptr;
 clothPull.probe.targetIdentity.clear();
 clothPull.probe.candidates.clear();
 clothPull.probe.rangeStack.clear();
 clothPull.probe.activeMods.clear();
 clothPull.probe.ambientHitsMax = 0;
}

bool ClothPullWriteSidecar(ClothPullBufferSlice& buf, bool forceWrite) {
 const auto now = GetTickCount64();
 if (!forceWrite && buf.sidecarWritten && (now - buf.lastSidecarWriteAt < 33)) return true;
 try {
  const auto livePath = ExternalMesh::LivePath(buf.file);
  if (std::filesystem::exists(livePath) && !ExternalMesh::IsLiveFile(livePath)) return false;
  WIN32_FILE_ATTRIBUTE_DATA source{};
  if (!GetFileAttributesExW(buf.file.c_str(), GetFileExInfoStandard, &source)) return false;
  const auto temp = ExternalMesh::LiveTemporary(livePath);
  std::ofstream out(temp, std::ios::binary | std::ios::trunc);
  out.write(ExternalMesh::LiveMagic, sizeof(ExternalMesh::LiveMagic) - 1);
  out.write(reinterpret_cast<const char*>(&source.ftLastWriteTime), sizeof(FILETIME));
  out.write(reinterpret_cast<const char*>(buf.deformed.data()), static_cast<std::streamsize>(buf.deformed.size()));
  out.close();
  if (!out) {
   std::error_code ec;
   std::filesystem::remove(temp, ec);
   return false;
  }
  ExternalMesh::PublishLiveFile(temp, livePath);
  buf.sidecarWritten = true;
  buf.lastSidecarWriteAt = now;
  return true;
 } catch (...) {
  return false;
 }
}

void ClothPullRemoveSidecar(const std::filesystem::path& sourceFile) {
 if (sourceFile.empty()) return;
 try {
  const auto livePath = ExternalMesh::LivePath(sourceFile);
  if (std::filesystem::exists(livePath) && ExternalMesh::IsLiveFile(livePath)) {
   std::error_code ec;
   std::filesystem::remove(livePath, ec);
  }
 } catch (...) {}
}

bool ClothPullSubmitBufferSlice(ClothPullBufferSlice& buf, bool forceSidecar) {
 if (buf.deformed.size() <= kClothPullFastFollowLimit &&
     ConnectMouthRenderer() && mouthContact.submitInstance) {
  const float nanV = std::numeric_limits<float>::quiet_NaN();
  if (mouthContact.submitInstance(
       buf.file.c_str(), buf.slotKey, nanV, nanV, nanV,
       buf.deformed.data(), static_cast<UINT>(buf.deformed.size()))) {
   buf.submitted = true;
   return true;
  }
 }
 // Never hammer the SSD with multi-MB sidecar writes during live drag; reserve sidecar
 // strictly for forced NaN-hide fallback when EaiPreviewIniVariable is unavailable.
 if (forceSidecar && buf.deformed.size() <= kClothPullSidecarLimit) {
  return ClothPullWriteSidecar(buf, true);
 }
 return false;
}

bool ClothPullPreviewControl(const std::string& modSpace, const std::string& binding, float value) {
 if (efmiScan.bundledMods.empty() || modSpace.empty() || binding.empty()) return false;
 const auto path = efmiScan.efmiRoot / L"d3d11.dll";
 const auto library = GetModuleHandleW(path.c_str());
 if (!library) return false;
 using Preview = BOOL(WINAPI*)(const wchar_t*, const wchar_t*, float);
 const auto preview = reinterpret_cast<Preview>(GetProcAddress(library, "EaiPreviewIniVariable"));
 if (!preview) return false;
 const std::filesystem::path scope(std::u8string(modSpace.begin(), modSpace.end()));
 const std::wstring wbind(binding.begin(), binding.end());
 return preview(scope.c_str(), wbind.c_str(), value) != FALSE;
}

void ClothPullClearSubmittedBuffers(ClothPullGarmentRuntime& garment, bool includeNanHidden = false) {
 const bool hasSubmit = ConnectMouthRenderer() && mouthContact.submitInstance != nullptr;
 for (auto& b : garment.buffers) {
  if (!includeNanHidden && b.hiddenByNan) continue;
  if (b.submitted && b.slotKey && hasSubmit) {
   mouthContact.submitInstance(nullptr, b.slotKey, 0.f, 0.f, 0.f, nullptr, 0);
   b.submitted = false;
  }
  if (b.sidecarWritten) {
   ClothPullRemoveSidecar(b.file);
   b.sidecarWritten = false;
  }
  if (!b.hiddenByNan || includeNanHidden) b.deformed.clear();
  if (includeNanHidden) b.hiddenByNan = false;
 }
 if (includeNanHidden) garment.hiddenByNan = false;
}

void ClothPullClearAllSubmitted(bool includeNanHidden = false) {
 for (auto& act : clothPull.actors) {
  for (auto& g : act.garments) ClothPullClearSubmittedBuffers(g, includeNanHidden);
 }
}

void ClothPullResetInteraction(bool clearOverlay = false, bool clearNanHidden = false) {
 ClothPullClearAllSubmitted(clearNanHidden);
 ClothPullClearProbeSlots();
 clothPull.phase = ClothPullPhase::Idle;
 clothPull.activeActorIdx = -1;
 clothPull.activeGarmentIdx = -1;
 clothPull.activeSampleIdx = -1;
 clothPull.currentWorldPull = {};
 clothPull.reboundVel = {};
 clothPull.detachWorldDir = {};
 clothPull.currentTension = 0.f;
 clothPull.detachTimer = 0.f;
 if (clearOverlay && clothPull.overlayActive) {
  InteractionPanel::ClearClothPullOverlay();
  clothPull.overlayActive = false;
 }
}

void ClothPullEnsureCatalog() {
 EnsureAttachmentCatalog();
 if (clothPull.catalogGeneration == efmiScanGeneration &&
     clothPull.catalog.size() == efmiScan.mods.size()) {
  return;
 }
 clothPull.catalogGeneration = efmiScanGeneration;
 clothPull.catalog.clear();
 clothPull.catalog.resize(efmiScan.mods.size());
 clothPull.gpuBoundMods.clear();
 clothPull.gpuProbeRetryAfter.clear();
 ClothPullAbortProbe();

 for (size_t mi = 0; mi < efmiScan.mods.size(); ++mi) {
  const auto& mod = efmiScan.mods[mi];
  auto& entry = clothPull.catalog[mi];
  try {
   const auto iniText = EfmiBridge::ReadFile(mod.file);
   entry.program = EfmiIniEval::Compile(iniText, mod);
   std::map<std::string, float> defaults;
   for (const auto& c : mod.controls) defaults[EfmiBridge::Lower(c.binding)] = c.value;
   const auto live = EfmiIniEval::ExtractLiveGarments(static_cast<int>(mi), mod, entry.program, defaults);
   entry.hasPullable = !live.empty();
   // Prefer the primary body/garment LOD0 VB0 (largest draw index count among live garments)
   // so GPU probing hits the body/outfit component rather than a head-attached hair mesh.
   std::map<std::string, uint64_t> garmentVbScore;
   for (const auto& lg : live) {
    for (const auto& d : lg.draws) {
     garmentVbScore[d.vb0] += d.count;
    }
   }
   uint64_t bestScore = 0;
   for (const auto& [vbName, score] : garmentVbScore) {
    if (score <= bestScore) continue;
    auto rit = mod.resources.find(vbName);
    if (rit == mod.resources.end() || rit->second.file.empty()) continue;
    try {
     const auto f = ExternalMesh::ResourceFile(mod, rit->second);
     if (std::filesystem::is_regular_file(f)) {
      entry.probeVb0 = f;
      bestScore = score;
     }
    } catch (...) {}
   }
   if (entry.probeVb0.empty()) {
    const auto baseDraws = EfmiIniEval::EvaluateDraws(entry.program, defaults);
    for (const auto& d : baseDraws) {
     auto rit = mod.resources.find(d.vb0);
     if (rit == mod.resources.end() || rit->second.file.empty()) continue;
     try {
      const auto f = ExternalMesh::ResourceFile(mod, rit->second);
      if (std::filesystem::is_regular_file(f)) {
       entry.probeVb0 = f;
       break;
      }
     } catch (...) {}
    }
   }
   entry.valid = true;
  } catch (...) {
   entry.valid = false;
  }
 }
}

template <typename LoadFn>
const ClothPullCachedDrawMesh* ClothPullGetOrBuildDrawMesh(ClothPullActorBinding& act,
                                                           const EfmiBridge::Mod& mod,
                                                           const EfmiIniEval::ActiveDraw& draw,
                                                           LoadFn&& loadCachedFile) {
 if (auto it = act.drawMeshCache.find(draw); it != act.drawMeshCache.end()) {
  return &it->second;
 }

 ClothPullCachedDrawMesh cached{};
 auto vbIt = mod.resources.find(draw.vb0);
 auto ibIt = mod.resources.find(draw.ib);
 if (vbIt == mod.resources.end() || ibIt == mod.resources.end() || act.bones.empty()) {
  auto [ins, _] = act.drawMeshCache.emplace(draw, std::move(cached));
  return &ins->second;
 }
 const auto& vbRes = vbIt->second;
 const auto& ibRes = ibIt->second;
 if (vbRes.stride < 12 || vbRes.stride > 128 || (vbRes.stride % 4) != 0) {
  auto [ins, _] = act.drawMeshCache.emplace(draw, std::move(cached));
  return &ins->second;
 }
 const auto ibFmt = EfmiBridge::Lower(ibRes.format);
 const size_t ibWidth = ibFmt.find("r32_uint") != ibFmt.npos ? 4 : ibFmt.find("r16_uint") != ibFmt.npos ? 2 : 0;
 if (!ibWidth || draw.count < 3) {
  auto [ins, _] = act.drawMeshCache.emplace(draw, std::move(cached));
  return &ins->second;
 }

 try {
  const auto vbFile = ExternalMesh::ResourceFile(mod, vbRes);
  const auto ibFile = ExternalMesh::ResourceFile(mod, ibRes);
  std::error_code ec1, ec2;
  const uint64_t vbSize = std::filesystem::file_size(vbFile, ec1);
  const uint64_t ibSize = std::filesystem::file_size(ibFile, ec2);
  if (ec1 || ec2 || vbSize == 0 || ibSize == 0 ||
      (vbSize % static_cast<uint64_t>(vbRes.stride)) != 0 || (ibSize % ibWidth) != 0) {
   auto [ins, _] = act.drawMeshCache.emplace(draw, std::move(cached));
   return &ins->second;
  }
  const uint64_t totalVerts = vbSize / static_cast<uint64_t>(vbRes.stride);
  const uint64_t totalIndices = ibSize / ibWidth;
  if (draw.start > totalIndices || draw.count > totalIndices - draw.start) {
   auto [ins, _] = act.drawMeshCache.emplace(draw, std::move(cached));
   return &ins->second;
  }

  // Obtain index slice: either from RAM cache (<= 16 MB) or direct seekg slice for giant buffers (e.g. 90 MB IB).
  const ExternalMesh::Bytes* ibCached = (ibSize <= kClothPullRamCacheLimit) ? loadCachedFile(ibFile) : nullptr;
  ExternalMesh::Bytes ibSliceLocal;
  const unsigned char* ibRaw = nullptr;
  const size_t usableCount = static_cast<size_t>(std::min<uint64_t>(draw.count, 300000ULL));
  const size_t usableTris = usableCount / 3;
  size_t ibBaseOffset = 0;
  if (ibCached) {
   ibRaw = ibCached->data();
   ibBaseOffset = static_cast<size_t>(draw.start);
  } else {
   ibSliceLocal.resize(usableTris * 3 * ibWidth);
   std::ifstream ifs(ibFile, std::ios::binary);
   ifs.seekg(static_cast<std::streamoff>(draw.start * ibWidth), std::ios::beg);
   ifs.read(reinterpret_cast<char*>(ibSliceLocal.data()), static_cast<std::streamsize>(ibSliceLocal.size()));
   if (static_cast<size_t>(ifs.gcount()) < ibSliceLocal.size()) {
    auto [ins, _] = act.drawMeshCache.emplace(draw, std::move(cached));
    return &ins->second;
   }
   ibRaw = ibSliceLocal.data();
   ibBaseOffset = 0;
  }

  auto readIdx = [&](size_t localIdx, uint32_t& outVi) -> bool {
   const size_t pos = ibBaseOffset + localIdx;
   int64_t idx = 0;
   if (ibWidth == 4) {
    uint32_t v32 = 0;
    std::memcpy(&v32, ibRaw + pos * 4, 4);
    idx = static_cast<int64_t>(v32) + draw.base;
   } else {
    uint16_t v16 = 0;
    std::memcpy(&v16, ibRaw + pos * 2, 2);
    idx = static_cast<int64_t>(v16) + draw.base;
   }
   if (idx < 0 || static_cast<uint64_t>(idx) >= totalVerts) return false;
   outVi = static_cast<uint32_t>(idx);
   return true;
  };

  // Obtain vertex buffer: either RAM cache (<= 16 MB) or contiguous [minVi..maxVi] seek slice for giant VB0 (e.g. 198 MB).
  const ExternalMesh::Bytes* vbCached = (vbSize <= kClothPullRamCacheLimit) ? loadCachedFile(vbFile) : nullptr;
  ExternalMesh::Bytes vbSliceLocal;
  uint32_t vbSliceBaseVi = 0;
  uint32_t vbSliceCount = 0;
  std::ifstream vbStream;
  bool useVbStream = false;

  if (!vbCached) {
   uint32_t minVi = UINT32_MAX, maxVi = 0;
   for (size_t i = 0; i < usableTris * 3; ++i) {
    uint32_t vi = 0;
    if (readIdx(i, vi)) {
     if (vi < minVi) minVi = vi;
     if (vi > maxVi) maxVi = vi;
    }
   }
   if (minVi <= maxVi) {
    const uint64_t spanBytes = static_cast<uint64_t>(maxVi - minVi + 1) * static_cast<uint64_t>(vbRes.stride);
    if (spanBytes <= kClothPullRamCacheLimit) {
     vbSliceLocal.resize(static_cast<size_t>(spanBytes));
     std::ifstream vfs(vbFile, std::ios::binary);
     vfs.seekg(static_cast<std::streamoff>(static_cast<uint64_t>(minVi) * static_cast<uint64_t>(vbRes.stride)), std::ios::beg);
     vfs.read(reinterpret_cast<char*>(vbSliceLocal.data()), static_cast<std::streamsize>(vbSliceLocal.size()));
     if (static_cast<size_t>(vfs.gcount()) == vbSliceLocal.size()) {
      vbSliceBaseVi = minVi;
      vbSliceCount = maxVi - minVi + 1;
     } else {
      vbSliceLocal.clear();
     }
    } else {
     vbStream.open(vbFile, std::ios::binary);
     useVbStream = vbStream.is_open();
    }
   }
  }

  auto readPos = [&](uint32_t vi, ClothPull::Vec3& outP) -> bool {
   if (vbCached) {
    const auto v = ExternalMesh::Vertex(*vbCached, static_cast<size_t>(vi) * static_cast<size_t>(vbRes.stride));
    outP = {v[0], v[1], v[2]};
   } else if (vbSliceCount > 0 && vi >= vbSliceBaseVi && (vi - vbSliceBaseVi) < vbSliceCount) {
    const auto v = ExternalMesh::Vertex(vbSliceLocal, static_cast<size_t>(vi - vbSliceBaseVi) * static_cast<size_t>(vbRes.stride));
    outP = {v[0], v[1], v[2]};
   } else if (useVbStream) {
    float xyz[3]{};
    vbStream.seekg(static_cast<std::streamoff>(static_cast<uint64_t>(vi) * static_cast<uint64_t>(vbRes.stride)), std::ios::beg);
    vbStream.read(reinterpret_cast<char*>(xyz), sizeof(xyz));
    if (vbStream.gcount() != sizeof(xyz)) return false;
    outP = {xyz[0], xyz[1], xyz[2]};
   } else {
    return false;
   }
   return ClothPull::Finite(outP) &&
          std::abs(outP.x) < 20.f && std::abs(outP.y) < 20.f && std::abs(outP.z) < 20.f;
  };

  // Sample bounding box quickly.
  const size_t boundStep = std::max<size_t>(1, (usableTris * 3) / 400);
  for (size_t i = 0; i < usableTris * 3; i += boundStep) {
   uint32_t vi = 0;
   ClothPull::Vec3 p{};
   if (!readIdx(i, vi) || !readPos(vi, p)) continue;
   cached.bmin.x = std::min(cached.bmin.x, p.x); cached.bmin.y = std::min(cached.bmin.y, p.y); cached.bmin.z = std::min(cached.bmin.z, p.z);
   cached.bmax.x = std::max(cached.bmax.x, p.x); cached.bmax.y = std::max(cached.bmax.y, p.y); cached.bmax.z = std::max(cached.bmax.z, p.z);
   cached.hasBounds = true;
  }
  if (!cached.hasBounds) {
   auto [ins, _] = act.drawMeshCache.emplace(draw, std::move(cached));
   return &ins->second;
  }

  const float diag = ClothPull::Length(ClothPull::Sub(cached.bmax, cached.bmin));
  float cell = std::clamp(diag / 16.0f, 0.012f, 0.028f);

  struct ClusterAcc {
   double sx = 0.0, sy = 0.0, sz = 0.0;
   uint32_t count = 0;
  };
  std::vector<ClusterAcc> clusters;
  std::vector<std::array<uint32_t, 3>> rawTris;

  // Single raw pass over the draw's triangles (never re-read IB multiple times!).
  const size_t triStride = useVbStream ? std::max<size_t>(1, usableTris / 2500) : 1;
  {
   const float invCell = 1.0f / std::max(1e-4f, cell);
   std::unordered_map<uint64_t, uint32_t> cellToId;
   std::unordered_set<uint64_t> seenTris;
   cellToId.reserve(512);
   seenTris.reserve(1024);

   auto getCluster = [&](const ClothPull::Vec3& p) -> uint32_t {
    const int32_t gx = std::clamp(static_cast<int32_t>(std::floor(p.x * invCell)), -500000, 500000) + 524288;
    const int32_t gy = std::clamp(static_cast<int32_t>(std::floor(p.y * invCell)), -500000, 500000) + 524288;
    const int32_t gz = std::clamp(static_cast<int32_t>(std::floor(p.z * invCell)), -500000, 500000) + 524288;
    const uint64_t key = (static_cast<uint64_t>(gx & 0xFFFFF) << 40) |
                         (static_cast<uint64_t>(gy & 0xFFFFF) << 20) |
                         static_cast<uint64_t>(gz & 0xFFFFF);
    auto [it, inserted] = cellToId.emplace(key, static_cast<uint32_t>(clusters.size()));
    if (inserted) clusters.push_back({});
    auto& acc = clusters[it->second];
    acc.sx += p.x; acc.sy += p.y; acc.sz += p.z; acc.count += 1;
    return it->second;
   };

   for (size_t t = 0; t < usableTris; t += triStride) {
    uint32_t i0 = 0, i1 = 0, i2 = 0;
    if (!readIdx(t * 3, i0) || !readIdx(t * 3 + 1, i1) || !readIdx(t * 3 + 2, i2)) continue;
    ClothPull::Vec3 p0{}, p1{}, p2{};
    if (!readPos(i0, p0) || !readPos(i1, p1) || !readPos(i2, p2)) continue;
    const uint32_t c0 = getCluster(p0), c1 = getCluster(p1), c2 = getCluster(p2);
    if (c0 == c1 || c1 == c2 || c2 == c0) continue;
    uint32_t a = c0, b = c1, c = c2;
    if (a > b) std::swap(a, b);
    if (b > c) std::swap(b, c);
    if (a > b) std::swap(a, b);
    const uint64_t tk = (static_cast<uint64_t>(a & 0xFFFFF) << 40) |
                        (static_cast<uint64_t>(b & 0xFFFFF) << 20) |
                        static_cast<uint64_t>(c & 0xFFFFF);
    if (seenTris.insert(tk).second) rawTris.push_back({c0, c1, c2});
   }
  }

  // Fallback for tiny accessories smaller than cell size.
  if (rawTris.empty() && usableTris > 0 && !useVbStream) {
   clusters.clear();
   const float invCell = 1.0f / 0.002f;
   std::unordered_map<uint64_t, uint32_t> cellToId;
   std::unordered_set<uint64_t> seenTris;
   auto getCluster = [&](const ClothPull::Vec3& p) -> uint32_t {
    const int32_t gx = std::clamp(static_cast<int32_t>(std::floor(p.x * invCell)), -500000, 500000) + 524288;
    const int32_t gy = std::clamp(static_cast<int32_t>(std::floor(p.y * invCell)), -500000, 500000) + 524288;
    const int32_t gz = std::clamp(static_cast<int32_t>(std::floor(p.z * invCell)), -500000, 500000) + 524288;
    const uint64_t key = (static_cast<uint64_t>(gx & 0xFFFFF) << 40) |
                         (static_cast<uint64_t>(gy & 0xFFFFF) << 20) |
                         static_cast<uint64_t>(gz & 0xFFFFF);
    auto [it, inserted] = cellToId.emplace(key, static_cast<uint32_t>(clusters.size()));
    if (inserted) clusters.push_back({});
    auto& acc = clusters[it->second];
    acc.sx += p.x; acc.sy += p.y; acc.sz += p.z; acc.count += 1;
    return it->second;
   };
   for (size_t t = 0; t < std::min<size_t>(usableTris, 2000); ++t) {
    uint32_t i0 = 0, i1 = 0, i2 = 0;
    if (!readIdx(t * 3, i0) || !readIdx(t * 3 + 1, i1) || !readIdx(t * 3 + 2, i2)) continue;
    ClothPull::Vec3 p0{}, p1{}, p2{};
    if (!readPos(i0, p0) || !readPos(i1, p1) || !readPos(i2, p2)) continue;
    const uint32_t c0 = getCluster(p0), c1 = getCluster(p1), c2 = getCluster(p2);
    if (c0 == c1 || c1 == c2 || c2 == c0) continue;
    uint32_t a = c0, b = c1, c = c2;
    if (a > b) std::swap(a, b);
    if (b > c) std::swap(b, c);
    if (a > b) std::swap(a, b);
    const uint64_t tk = (static_cast<uint64_t>(a & 0xFFFFF) << 40) |
                        (static_cast<uint64_t>(b & 0xFFFFF) << 20) |
                        static_cast<uint64_t>(c & 0xFFFFF);
    if (seenTris.insert(tk).second) rawTris.push_back({c0, c1, c2});
   }
  }

  // Fast in-memory decimation if a huge single draw exceeds per-draw vertex/tri budget (never re-reads IB!).
  constexpr size_t kMaxDrawVerts = 260;
  constexpr size_t kMaxDrawTris = 560;
  std::vector<ClothPull::Vec3> pts(clusters.size());
  for (size_t ci = 0; ci < clusters.size(); ++ci) {
   const float inv = (clusters[ci].count > 0) ? (1.0f / static_cast<float>(clusters[ci].count)) : 0.f;
   pts[ci] = {static_cast<float>(clusters[ci].sx * inv),
              static_cast<float>(clusters[ci].sy * inv),
              static_cast<float>(clusters[ci].sz * inv)};
  }
  for (int pass = 0; pass < 4 && (pts.size() > kMaxDrawVerts || rawTris.size() > kMaxDrawTris); ++pass) {
   cell *= 1.42f;
   const float invCell = 1.0f / cell;
   std::unordered_map<uint64_t, uint32_t> cellToId;
   std::vector<ClusterAcc> nextClusters;
   std::vector<uint32_t> vMap(pts.size(), 0);
   for (size_t i = 0; i < pts.size(); ++i) {
    const auto& p = pts[i];
    const int32_t gx = std::clamp(static_cast<int32_t>(std::floor(p.x * invCell)), -500000, 500000) + 524288;
    const int32_t gy = std::clamp(static_cast<int32_t>(std::floor(p.y * invCell)), -500000, 500000) + 524288;
    const int32_t gz = std::clamp(static_cast<int32_t>(std::floor(p.z * invCell)), -500000, 500000) + 524288;
    const uint64_t key = (static_cast<uint64_t>(gx & 0xFFFFF) << 40) |
                         (static_cast<uint64_t>(gy & 0xFFFFF) << 20) |
                         static_cast<uint64_t>(gz & 0xFFFFF);
    auto [it, inserted] = cellToId.emplace(key, static_cast<uint32_t>(nextClusters.size()));
    if (inserted) nextClusters.push_back({});
    auto& acc = nextClusters[it->second];
    acc.sx += p.x; acc.sy += p.y; acc.sz += p.z; acc.count += 1;
    vMap[i] = it->second;
   }
   std::unordered_set<uint64_t> seenTris;
   std::vector<std::array<uint32_t, 3>> nextTris;
   nextTris.reserve(rawTris.size());
   for (const auto& t : rawTris) {
    const uint32_t c0 = vMap[t[0]], c1 = vMap[t[1]], c2 = vMap[t[2]];
    if (c0 == c1 || c1 == c2 || c2 == c0) continue;
    uint32_t a = c0, b = c1, c = c2;
    if (a > b) std::swap(a, b);
    if (b > c) std::swap(b, c);
    if (a > b) std::swap(a, b);
    const uint64_t tk = (static_cast<uint64_t>(a & 0xFFFFF) << 40) |
                        (static_cast<uint64_t>(b & 0xFFFFF) << 20) |
                        static_cast<uint64_t>(c & 0xFFFFF);
    if (seenTris.insert(tk).second) nextTris.push_back({c0, c1, c2});
   }
   if (nextTris.empty()) break;
   pts.resize(nextClusters.size());
   for (size_t ci = 0; ci < nextClusters.size(); ++ci) {
    const float inv = 1.0f / static_cast<float>(nextClusters[ci].count);
    pts[ci] = {static_cast<float>(nextClusters[ci].sx * inv),
               static_cast<float>(nextClusters[ci].sy * inv),
               static_cast<float>(nextClusters[ci].sz * inv)};
   }
   rawTris.swap(nextTris);
  }

  std::vector<int32_t> remap(pts.size(), -1);
  cached.verts.reserve(pts.size());
  for (size_t ci = 0; ci < pts.size(); ++ci) {
   const auto& bp = pts[ci];
   int bestBone = -1;
   float bestD2 = std::numeric_limits<float>::infinity();
   for (int bi = 0; bi < static_cast<int>(act.bones.size()); ++bi) {
    const float d2 = ClothPull::LengthSq(ClothPull::Sub(bp, act.bones[static_cast<size_t>(bi)].bindOrigin));
    if (d2 < bestD2) { bestD2 = d2; bestBone = bi; }
   }
   if (bestBone < 0) continue;
   ClothPullSample s{};
   s.boneIdx = bestBone;
   s.bindPos = bp;
   s.boneLocalPos = ClothPull::TransformPoint(act.bones[static_cast<size_t>(bestBone)].bindPose, bp);
   if (!ClothPull::Finite(s.boneLocalPos)) continue;
   remap[ci] = static_cast<int32_t>(cached.verts.size());
   cached.verts.push_back(s);
  }
  cached.tris.reserve(rawTris.size());
  for (const auto& t : rawTris) {
   if (t[0] >= remap.size() || t[1] >= remap.size() || t[2] >= remap.size()) continue;
   const int32_t r0 = remap[t[0]], r1 = remap[t[1]], r2 = remap[t[2]];
   if (r0 < 0 || r1 < 0 || r2 < 0 || r0 == r1 || r1 == r2 || r2 == r0) continue;
   cached.tris.push_back({static_cast<uint32_t>(r0), static_cast<uint32_t>(r1), static_cast<uint32_t>(r2)});
  }
 } catch (...) {}

 auto [ins, _] = act.drawMeshCache.emplace(draw, std::move(cached));
 return &ins->second;
}

template <typename LoadFn>
void ClothPullAssembleSurface(ClothPullActorBinding& act,
                              const EfmiBridge::Mod& mod,
                              const std::vector<EfmiIniEval::ActiveDraw>& draws,
                              LoadFn&& loadCachedFile,
                              size_t maxTrisBudget,
                              std::vector<ClothPullSample>& outVerts,
                              std::vector<std::array<uint32_t, 3>>& outTris,
                              ClothPull::Vec3* outBmin = nullptr,
                              ClothPull::Vec3* outBmax = nullptr) {
 outVerts.clear();
 outTris.clear();
 ClothPull::Vec3 bmin{1e9f, 1e9f, 1e9f}, bmax{-1e9f, -1e9f, -1e9f};
 bool hasBounds = false;
 std::vector<const ClothPullCachedDrawMesh*> parts;
 parts.reserve(draws.size());
 size_t totalTris = 0;
 for (const auto& d : draws) {
  const auto* m = ClothPullGetOrBuildDrawMesh(act, mod, d, loadCachedFile);
  if (!m || m->verts.empty()) continue;
  parts.push_back(m);
  totalTris += m->tris.size();
  if (m->hasBounds) {
   bmin.x = std::min(bmin.x, m->bmin.x); bmin.y = std::min(bmin.y, m->bmin.y); bmin.z = std::min(bmin.z, m->bmin.z);
   bmax.x = std::max(bmax.x, m->bmax.x); bmax.y = std::max(bmax.y, m->bmax.y); bmax.z = std::max(bmax.z, m->bmax.z);
   hasBounds = true;
  }
 }
 const size_t triStride = (totalTris > maxTrisBudget && maxTrisBudget > 0) ? std::max<size_t>(1, totalTris / maxTrisBudget) : 1;
 for (const auto* m : parts) {
  const uint32_t vBase = static_cast<uint32_t>(outVerts.size());
  outVerts.insert(outVerts.end(), m->verts.begin(), m->verts.end());
  for (size_t i = 0; i < m->tris.size(); i += triStride) {
   const auto& t = m->tris[i];
   outTris.push_back({vBase + t[0], vBase + t[1], vBase + t[2]});
  }
 }
 if (hasBounds) {
  if (outBmin) *outBmin = bmin;
  if (outBmax) *outBmax = bmax;
 }
}

bool ClothPullRebuildActorGarments(ClothPullActorBinding& act) {
 // Clear any submitted GPU overrides belonging to this actor before rebuilding its garment list.
 for (auto& g : act.garments) ClothPullClearSubmittedBuffers(g, false);
 act.garments.clear();
 act.occluderVerts.clear();
 act.occluderTris.clear();

 if (act.modIndex < 0 || act.modIndex >= static_cast<int>(efmiScan.mods.size()) ||
     act.modIndex >= static_cast<int>(clothPull.catalog.size()) ||
     !clothPull.catalog[static_cast<size_t>(act.modIndex)].valid) {
  return false;
 }
 const auto& mod = efmiScan.mods[static_cast<size_t>(act.modIndex)];
 const auto& prog = clothPull.catalog[static_cast<size_t>(act.modIndex)].program;
 const auto liveList = EfmiIniEval::ExtractLiveGarments(act.modIndex, mod, prog, act.livePersist);
 const auto allLiveDraws = EfmiIniEval::EvaluateDraws(prog, act.livePersist);

 auto loadCachedFile = [&](const std::filesystem::path& p) -> const ExternalMesh::Bytes* {
  const auto key = p.wstring();
  if (act.oversizedFiles.contains(key)) return nullptr;
  auto it = act.fileCache.find(key);
  if (it != act.fileCache.end()) return &it->second;
  try {
   std::error_code ec;
   const uint64_t fsz = std::filesystem::file_size(p, ec);
   if (ec || fsz == 0 || fsz > kClothPullRamCacheLimit) {
    act.oversizedFiles.insert(key);
    return nullptr;
   }
   auto bytes = ExternalMesh::Read(p);
   if (bytes.empty() || bytes.size() > kClothPullRamCacheLimit) {
    act.oversizedFiles.insert(key);
    return nullptr;
   }
   auto [ins, _] = act.fileCache.emplace(key, std::move(bytes));
   return &ins->second;
  } catch (...) {
   act.oversizedFiles.insert(key);
   return nullptr;
  }
 };

 std::set<EfmiIniEval::ActiveDraw> garmentDrawSet;

 for (const auto& lg : liveList) {
  ClothPullGarmentRuntime gr{};
  gr.def = lg;

  std::map<std::wstring, size_t> fileToBufIdx;

  for (const auto& draw : lg.draws) {
   garmentDrawSet.insert(draw);
   auto vbIt = mod.resources.find(draw.vb0);
   auto ibIt = mod.resources.find(draw.ib);
   if (vbIt == mod.resources.end() || ibIt == mod.resources.end()) continue;
   const auto& vbRes = vbIt->second;
   const auto& ibRes = ibIt->second;
   if (vbRes.stride < 12 || vbRes.stride > 128 || (vbRes.stride % 4) != 0) continue;
   const auto ibFmt = EfmiBridge::Lower(ibRes.format);
   const size_t ibWidth = ibFmt.find("r32_uint") != ibFmt.npos ? 4 : ibFmt.find("r16_uint") != ibFmt.npos ? 2 : 0;
   if (!ibWidth) continue;

   try {
    const auto vbFile = ExternalMesh::ResourceFile(mod, vbRes);
    const auto ibFile = ExternalMesh::ResourceFile(mod, ibRes);
    // Attach real-time GPU deformation buffers ONLY for fast in-memory VB0s (<= 8 MB) so dragging
    // never triggers multi-MB disk sidecar stutters; large VB0s (> 8 MB) remain 100% pickable & strippable!
    std::error_code ecVb;
    const uint64_t vbSz = std::filesystem::file_size(vbFile, ecVb);
    if (ecVb || vbSz == 0 || vbSz > kClothPullFastFollowLimit) continue;
    const auto* vbBytes = loadCachedFile(vbFile);
    const auto* ibBytes = loadCachedFile(ibFile);
    if (!vbBytes || !ibBytes) continue;
    if (vbBytes->size() % static_cast<size_t>(vbRes.stride) != 0) continue;
    if (ibBytes->size() % ibWidth != 0) continue;
    const size_t totalVerts = vbBytes->size() / static_cast<size_t>(vbRes.stride);
    const size_t totalIndices = ibBytes->size() / ibWidth;
    if (draw.start > totalIndices || draw.count > totalIndices - draw.start) continue;

    const auto key = vbFile.wstring();
    size_t bufIdx = 0;
    if (!fileToBufIdx.contains(key)) {
     ClothPullBufferSlice slice{};
     slice.file = vbFile;
     slice.stride = vbRes.stride;
     slice.baseline = vbBytes; // zero-copy pointer into stable std::map entry; deformed is allocated lazily on drag!
     slice.slotKey = kClothPullSlotKeyBase + (++clothPull.nextSlotCounter);
     bufIdx = gr.buffers.size();
     fileToBufIdx[key] = bufIdx;
     gr.buffers.push_back(std::move(slice));
    } else {
     bufIdx = fileToBufIdx.at(key);
    }

    auto& slice = gr.buffers[bufIdx];
    std::set<uint32_t> uniqueIds;
    const unsigned char* ibRaw = ibBytes->data();
    for (size_t i = draw.start; i < draw.start + draw.count; ++i) {
     int64_t idx = 0;
     if (ibWidth == 4) { uint32_t v32 = 0; std::memcpy(&v32, ibRaw + i * 4, 4); idx = int64_t(v32) + draw.base; }
     else { uint16_t v16 = 0; std::memcpy(&v16, ibRaw + i * 2, 2); idx = int64_t(v16) + draw.base; }
     if (idx >= 0 && static_cast<uint64_t>(idx) < totalVerts) uniqueIds.insert(static_cast<uint32_t>(idx));
    }
    slice.vertexIndices.reserve(slice.vertexIndices.size() + uniqueIds.size());
    for (uint32_t vi : uniqueIds) slice.vertexIndices.push_back(vi);
   } catch (...) {
    continue;
   }
  }

  for (auto& b : gr.buffers) {
   std::sort(b.vertexIndices.begin(), b.vertexIndices.end());
   b.vertexIndices.erase(std::unique(b.vertexIndices.begin(), b.vertexIndices.end()), b.vertexIndices.end());
  }

  // Assemble watertight surface mesh from per-draw cache (supports giant > 16 MB buffers via seekg!).
  ClothPull::Vec3 bmin{0.f, 0.f, 0.f}, bmax{0.f, 0.f, 0.f};
  ClothPullAssembleSurface(act, mod, lg.draws, loadCachedFile, 950, gr.samples, gr.pickTris, &bmin, &bmax);
  if (gr.samples.empty()) continue;

  const float diag = ClothPull::Length(ClothPull::Sub(bmax, bmin));
  gr.softRadius = std::clamp(diag * 0.55f, 0.14f, 0.44f);
  act.garments.push_back(std::move(gr));
 }

 // Build non-strippable occluder mesh from all currently rendered body/nude/fixed draws of this actor.
 std::vector<EfmiIniEval::ActiveDraw> occluderDraws;
 occluderDraws.reserve(allLiveDraws.size());
 for (const auto& d : allLiveDraws) {
  if (!garmentDrawSet.contains(d)) occluderDraws.push_back(d);
 }
 if (!occluderDraws.empty()) {
  ClothPullAssembleSurface(act, mod, occluderDraws, loadCachedFile, 1600, act.occluderVerts, act.occluderTris);
 }

 return !act.garments.empty();
}

void ClothPullSyncControlValueInScan(int modIndex, const std::string& binding, float value) {
 if (modIndex < 0 || modIndex >= static_cast<int>(efmiScan.mods.size())) return;
 const auto lowBind = EfmiBridge::Lower(binding);
 for (auto& c : efmiScan.mods[static_cast<size_t>(modIndex)].controls) {
  if (EfmiBridge::Lower(c.binding) == lowBind) {
   c.value = value;
   break;
  }
 }
 for (auto& act : clothPull.actors) {
  if (act.modIndex == modIndex) {
   act.livePersist[lowBind] = value;
   ClothPullRebuildActorGarments(act);
  }
 }
}

void ClothPullRestoreRecord(const ClothPullStrippedRecord& rec) {
 if (rec.usedNanFallback) {
  const bool hasSubmit = ConnectMouthRenderer() && mouthContact.submitInstance != nullptr;
  for (uint64_t sk : rec.nanSlotKeys) {
   if (sk && hasSubmit) mouthContact.submitInstance(nullptr, sk, 0.f, 0.f, 0.f, nullptr, 0);
  }
  for (const auto& f : rec.nanFiles) ClothPullRemoveSidecar(f);
  for (auto& act : clothPull.actors) {
   for (auto& g : act.garments) {
    if (g.def.modIndex == rec.modIndex && EfmiBridge::Lower(g.def.controlBinding) == EfmiBridge::Lower(rec.controlBinding)) {
     ClothPullClearSubmittedBuffers(g, true);
    }
   }
  }
 } else {
  ClothPullPreviewControl(rec.modSpace, rec.controlBinding, rec.previousValue);
  ClothPullSyncControlValueInScan(rec.modIndex, rec.controlBinding, rec.previousValue);
 }
}

bool ClothPullRestoreLast() {
 if (clothPull.strippedStack.empty()) return false;
 const auto rec = clothPull.strippedStack.back();
 clothPull.strippedStack.pop_back();
 ClothPullRestoreRecord(rec);
 clothPull.status = "已穿回服裝：" + rec.displayName;
 Log("[ClothPull] Restored last garment: " + rec.displayName + " (" + rec.controlBinding + ")");
 return true;
}

int ClothPullRestoreAll() {
 int count = 0;
 while (!clothPull.strippedStack.empty()) {
  const auto rec = clothPull.strippedStack.back();
  clothPull.strippedStack.pop_back();
  ClothPullRestoreRecord(rec);
  ++count;
 }
 if (count > 0) {
  clothPull.status = "已穿回全部脫落服裝";
  Log("[ClothPull] Restored all stripped garments: count=" + std::to_string(count));
 }
 return count;
}

void ClothPullOnSceneReset(bool triggerRescan) {
 ClothPullRestoreAll();
 ClothPullAbortProbe();
 ClothPullResetInteraction(false, true);
 if (triggerRescan) {
  clothPull.actors.clear();
  clothPull.proxyOccluders.clear();
  clothPull.gpuProbeRetryAfter.clear();
  clothPull.lastScanAt = 0;
 }
}

bool ClothPullCollectSkinnedBones(Pins& pins, void* modelGo, std::vector<ClothPullBoneBind>& outBones) {
 outBones.clear();
 if (!Living(modelGo) || !skinnedRenderer.type_object || !methods[BindPoses].resolved.method_info ||
     !methods[MeshBones].resolved.method_info || !methods[SharedMesh].resolved.method_info) {
  return false;
 }
 bool inactive = true;
 void* args[]{skinnedRenderer.type_object, &inactive};
 auto renderers = pins.Keep(Call(Components, modelGo, args));
 int dim = 0, count = 0;
 void* lenArgs[]{&dim};
 if (!renderers || !Value(Length, renderers, count, lenArgs) || count < 1 || count > 256) return false;

 // Collect bones from ALL SkinnedMeshRenderers on the character (sorted largest first,
 // deduplicated by bone pointer) so secondary SMR cloth/cloak/skirt physics bones are included!
 struct SmrEntry { int n; void* palette; void* bind; };
 std::vector<SmrEntry> smrs;
 for (int i = 0; i < count; ++i) {
  void* idx[]{&i};
  auto renderer = pins.Keep(Call(Item, renderers, idx));
  auto mesh = renderer ? pins.Keep(Call(SharedMesh, renderer)) : nullptr;
  auto palette = renderer ? pins.Keep(Call(MeshBones, renderer)) : nullptr;
  auto bind = mesh ? pins.Keep(Call(BindPoses, mesh)) : nullptr;
  int n = 0, m = 0;
  if (!palette || !bind || !Value(Length, palette, n, lenArgs) || !Value(Length, bind, m, lenArgs) ||
      n != m || n < 4 || n > 1200) {
   continue;
  }
  smrs.push_back({n, palette, bind});
 }
 if (smrs.empty()) return false;
 std::sort(smrs.begin(), smrs.end(), [](const SmrEntry& a, const SmrEntry& b) { return a.n > b.n; });

 std::unordered_set<void*> seenBones;
 outBones.reserve(static_cast<size_t>(smrs.front().n) + 64);
 for (const auto& smr : smrs) {
  for (int j = 0; j < smr.n; ++j) {
   void* idx[]{&j};
   void* bone = pins.Keep(Call(Item, smr.palette, idx));
   if (!Living(bone) || !seenBones.insert(bone).second) continue;
   ReferenceMatrix rm{};
   if (!Value(Item, smr.bind, rm, idx)) continue;
   ClothPullBoneBind bb{};
   bb.bone = bone;
   bb.bindPose = ClothPull::Mat4::FromRaw(rm.m);
   if (!ClothPull::InvertAffine(bb.bindPose, bb.invBindPose)) continue;
   bb.bindOrigin = ClothPull::TransformPoint(bb.invBindPose, {0.f, 0.f, 0.f});
   if (!ClothPull::Finite(bb.bindOrigin)) continue;
   outBones.push_back(bb);
  }
 }
 return !outBones.empty();
}

void ClothPullUpdateStatusText() {
 int totalGarments = 0;
 for (const auto& a : clothPull.actors) totalGarments += static_cast<int>(a.garments.size());
 if (clothPull.probe.stage != ClothPullGpuProbeState::Stage::Idle) {
  clothPull.status = "正在自動偵測角色外型模組...";
 } else if (totalGarments > 0) {
  clothPull.status = "已辨識 " + std::to_string(totalGarments) + " 件可拉扯服裝（自由鏡頭下左鍵拖曳）";
 } else {
  clothPull.status = "目前場上角色未偵測到可開關的 EFMI 服裝配件";
 }
}

bool ClothPullAttachActorToMod(int actorRole,
                               const std::string& identity,
                               void* modelGo,
                               void* rootBone,
                               std::unique_ptr<Pins> pins,
                               int modIndex) {
 if (modIndex < 0 || modIndex >= static_cast<int>(efmiScan.mods.size()) || !Living(modelGo) || !pins) return false;
 std::vector<ClothPullBoneBind> bones;
 if (!ClothPullCollectSkinnedBones(*pins, modelGo, bones)) {
  Log("[ClothPull] Failed to collect skinned bones for " + identity);
  return false;
 }
 ClothPullActorBinding binding{};
 binding.actor = actorRole;
 binding.identity = identity;
 binding.modelGo = modelGo;
 binding.rootBone = rootBone;
 binding.modIndex = modIndex;
 binding.pins = std::move(pins);
 binding.bones = std::move(bones);
 for (const auto& bb : binding.bones) {
  if (Living(bb.bone) && ObjectName(bb.bone) == "Bip001_Head") {
   binding.headBone = bb.bone;
   break;
  }
 }
 if (!binding.headBone && Living(rootBone)) {
  binding.headBone = FindBodyHead(rootBone, *binding.pins);
 }
 for (const auto& c : efmiScan.mods[static_cast<size_t>(modIndex)].controls) {
  binding.livePersist[EfmiBridge::Lower(c.binding)] = c.value;
 }
 if (!ClothPullRebuildActorGarments(binding)) return false;

 // Replace any existing binding for the same modelGo / actorRole.
 std::erase_if(clothPull.actors, [&](const ClothPullActorBinding& a) {
  return a.modelGo == modelGo || a.actor == actorRole;
 });
 Log("[ClothPull] Universal GPU-bound " + identity + " -> " + efmiScan.mods[static_cast<size_t>(modIndex)].name +
     " (" + std::to_string(binding.garments.size()) + " live garments, " +
     std::to_string(binding.occluderTris.size()) + " occluder tris, " +
     std::to_string(binding.bones.size()) + " bones)");
 clothPull.actors.push_back(std::move(binding));
 ClothPullUpdateStatusText();
 return true;
}

void ClothPullCollectKeyBonePositions(void* tr, int depth, int& budget, Pins& pins, std::vector<PoseMath::Vector3>& out) {
 if (!Living(tr) || depth > 16 || budget <= 0 || out.size() >= 6) return;
 --budget;
 const std::string name = ObjectName(tr);
 if (name == "Bip001" || name == "Bip001_Pelvis" || name == "Bip001_Spine2" || name == "Bip001_Head") {
  PoseMath::Vector3 p{};
  if (Value(Position, tr, p) && PoseMath::Finite(p)) {
   out.push_back(p);
  }
 }
 int count = 0;
 if (!Value(ChildCount, tr, count) || count < 0 || count > 256) return;
 for (int i = 0; i < count && budget > 0 && out.size() < 6; ++i) {
  void* args[]{&i};
  ClothPullCollectKeyBonePositions(pins.Keep(Call(Child, tr, args)), depth + 1, budget, pins, out);
 }
}

std::vector<PoseMath::Vector3> ClothPullCollectActorProbePoints(void* modelGo, void* rootBone, Pins* pins) {
 std::vector<PoseMath::Vector3> pts;
 auto addUnique = [&](const PoseMath::Vector3& p) {
  if (!PoseMath::Finite(p)) return;
  for (const auto& e : pts) {
   const float dx = p.x - e.x, dy = p.y - e.y, dz = p.z - e.z;
   if (dx * dx + dy * dy + dz * dz < 0.30f * 0.30f) return;
  }
  if (pts.size() < 12) pts.push_back(p);
 };

 // Highest priority: live animated body bones (Bip001 / Pelvis / Spine2 / Head).
 // During offset animations (e.g. lying/kneeling/chair), Bip001_Pelvis can be 1+ meter away from @root!
 if (pins) {
  void* startTr = Living(rootBone) ? rootBone : (Living(modelGo) ? pins->Keep(Call(GoTransform, modelGo)) : nullptr);
  if (Living(startTr)) {
   std::vector<PoseMath::Vector3> bonePts;
   int budget = 1024;
   ClothPullCollectKeyBonePositions(startTr, 0, budget, *pins, bonePts);
   for (const auto& bp : bonePts) addUnique(bp);
   if (!bonePts.empty()) {
    const auto& primary = bonePts.front();
    addUnique({primary.x, primary.y - 0.50f, primary.z});
    addUnique({primary.x, primary.y + 0.50f, primary.z});
   }
  }
 }

 PoseMath::Vector3 rootPos{}, goPos{};
 const bool hasRoot = Living(rootBone) && Value(Position, rootBone, rootPos) && PoseMath::Finite(rootPos);
 bool hasGo = false;
 if (auto tr = (pins && Living(modelGo)) ? pins->Keep(Call(GoTransform, modelGo)) : nullptr; Living(tr)) {
  hasGo = Value(Position, tr, goPos) && PoseMath::Finite(goPos);
 }
 if (hasRoot) addUnique(rootPos);
 if (hasGo) addUnique(goPos);
 // Cover full standing/seated vertical capsule (feet -> torso -> head) within d3d11.dll's 0.65m sphere.
 if (hasGo) {
  addUnique({goPos.x, goPos.y + 0.75f, goPos.z});
  addUnique({goPos.x, goPos.y + 1.45f, goPos.z});
 }
 if (hasRoot) {
  addUnique({rootPos.x, rootPos.y - 0.55f, rootPos.z});
  addUnique({rootPos.x, rootPos.y + 0.55f, rootPos.z});
 }
 return pts;
}

bool ClothPullIsActorInView(void* modelGo, void* rootBone, Pins* pins, const EaiLiquidD3D::CameraSnapshot& camSnap) {
 if (!camSnap.valid) return true;
 const auto pts = ClothPullCollectActorProbePoints(modelGo, rootBone, pins);
 if (pts.empty()) return true;
 for (const auto& p : pts) {
  float sx = 0.f, sy = 0.f, sd = 0.f;
  if (BoneGizmo::ProjectPoint(camSnap.view, camSnap.proj, {p.x, p.y, p.z}, sx, sy, sd) &&
      sx >= -0.25f && sx <= 1.25f && sy >= -0.25f && sy <= 1.25f) {
   return true;
  }
 }
 return false;
}

void ClothPullStartGpuProbeForActor(int actorRole,
                                    const std::string& identity,
                                    void* modelGo,
                                    void* rootBone,
                                    std::unique_ptr<Pins> pins) {
 ClothPullAbortProbe();
 if (!ConnectMouthRenderer() || !mouthContact.submitInstance || !mouthContact.getDebug) return;

 std::set<int> usedMods;
 for (const auto& a : clothPull.actors) {
  if (a.modIndex >= 0 && a.modelGo != modelGo) usedMods.insert(a.modIndex);
 }

 std::vector<int> candidates;
 for (size_t mi = 0; mi < clothPull.catalog.size(); ++mi) {
  const auto& entry = clothPull.catalog[mi];
  if (!entry.valid || !entry.hasPullable || entry.probeVb0.empty()) continue;
  if (usedMods.contains(static_cast<int>(mi))) continue;
  candidates.push_back(static_cast<int>(mi));
 }
 if (candidates.empty()) {
  clothPull.gpuProbeRetryAfter[identity] = GetTickCount64() + 5000;
  return;
 }

 auto& pr = clothPull.probe;
 pr.stage = ClothPullGpuProbeState::Stage::ScanRange;
 pr.stepPhase = ClothPullGpuProbeState::StepPhase::Ready;
 pr.targetIdentity = identity;
 pr.targetActorRole = actorRole;
 pr.targetModelGo = modelGo;
 pr.targetRootBone = rootBone;
 pr.targetPins = std::move(pins);
 pr.candidates = std::move(candidates);
 pr.rangeStack.clear();
 pr.rangeStack.emplace_back(0, pr.candidates.size());
 pr.activeMods.clear();
 pr.ambientHitsMax = 0;
 pr.startedAt = GetTickCount64();
 pr.stepPhaseAt = pr.startedAt;
 pr.stepTicks = 0;
 ClothPullEnsureProbeSentinel();
 ClothPullUpdateStatusText();
}

void ClothPullStepGpuProbe(const EaiLiquidD3D::CameraSnapshot& camSnap) {
 auto& pr = clothPull.probe;
 if (pr.stage == ClothPullGpuProbeState::Stage::Idle) return;
 if (!Living(pr.targetModelGo) || !ConnectMouthRenderer() || !mouthContact.submitInstance || !mouthContact.getDebug) {
  ClothPullAbortProbe();
  return;
 }

 // Always keep camera position fresh for camera-relative original_vs_cb matching.
 if (mouthContact.setCamera && camSnap.valid) {
  mouthContact.setCamera(camSnap.camPos.x, camSnap.camPos.y, camSnap.camPos.z);
 }

 const auto now = GetTickCount64();
 static const uint8_t kProbeDummyByte = 0;

 // Phase 1: Settling — let Present latch the new probe slot list and drain any prior frame's counters.
 if (pr.stepPhase == ClothPullGpuProbeState::StepPhase::Settling) {
  ++pr.stepTicks;
  if (pr.stepTicks < 3 || (now - pr.stepPhaseAt) < 55) return;
  ULONGLONG curHits = 0, curMisses = 0;
  mouthContact.getDebug(nullptr, nullptr, nullptr, nullptr, nullptr, &curHits, &curMisses, nullptr);
  pr.baselineHits = curHits;
  pr.baselineMisses = curMisses;
  pr.stepPhase = ClothPullGpuProbeState::StepPhase::Measuring;
  pr.stepTicks = 0;
  pr.stepPhaseAt = now;
  return;
 }

 // Phase 2: Measuring — read strictly isolated counter deltas for the current probe slot list.
 if (pr.stepPhase == ClothPullGpuProbeState::StepPhase::Measuring) {
  ++pr.stepTicks;
  if (pr.stepTicks < 4 || (now - pr.stepPhaseAt) < 70) return;

  ULONGLONG hits = 0, misses = 0;
  int cbFound = 0, hasPos = 0;
  float instMax = 0.f, instY = 0.f, instZ = 0.f;
  mouthContact.getDebug(&cbFound, &hasPos, &instMax, &instY, &instZ, &hits, &misses, nullptr);
  // Keep sentinel slot alive between steps so eai_follow_reset_pending never triggers mid-probe.
  ClothPullClearProbeSlots(true);
  pr.stepPhase = ClothPullGpuProbeState::StepPhase::Ready;

  const ULONGLONG hitsDelta = (hits >= pr.baselineHits) ? (hits - pr.baselineHits) : 0;
  const ULONGLONG missesDelta = (misses >= pr.baselineMisses) ? (misses - pr.baselineMisses) : 0;

  if (pr.stage == ClothPullGpuProbeState::Stage::ScanRange) {
   if (hitsDelta > pr.ambientHitsMax) pr.ambientHitsMax = hitsDelta;
   const auto [lo, hi] = pr.currentRange;
   if (missesDelta > 0) {
    if (hi - lo == 1) {
     pr.activeMods.emplace_back(pr.candidates[lo], missesDelta);
    } else {
     const size_t mid = lo + (hi - lo) / 2;
     pr.rangeStack.emplace_back(mid, hi);
     pr.rangeStack.emplace_back(lo, mid);
    }
   }
  } else if (pr.stage == ClothPullGpuProbeState::Stage::Disambiguate) {
   const auto [modIdx, scanMisses] = pr.activeMods[pr.disambigIdx];
   const auto& modName = efmiScan.mods[static_cast<size_t>(modIdx)].name;
   const ULONGLONG extraHits = (hitsDelta > pr.ambientHitsMax) ? (hitsDelta - pr.ambientHitsMax) : 0;
   const ULONGLONG minExtra = (pr.ambientHitsMax == 0) ? 1ULL : std::max<ULONGLONG>(6ULL, pr.ambientHitsMax / 5);
   const bool missesDropped = (scanMisses >= 2) && (missesDelta * 2 <= scanMisses);
   const bool confirmedHit = (hasPos != 0) && (extraHits >= minExtra) &&
                             (missesDropped || (scanMisses > 0 && missesDelta * 4 < scanMisses * 3));
   Log("[ClothPull] GPU probe disambig " + pr.targetIdentity + " vs " + modName +
       ": hits=+" + std::to_string(hitsDelta) + " misses=+" + std::to_string(missesDelta) +
       " scanMisses=" + std::to_string(scanMisses) +
       " amb=" + std::to_string(pr.ambientHitsMax) + " hasPos=" + std::to_string(hasPos));

   if (confirmedHit) {
    const auto elapsed = now - pr.startedAt;
    const auto idCopy = pr.targetIdentity;
    const int roleCopy = pr.targetActorRole;
    void* goCopy = pr.targetModelGo;
    void* rootCopy = pr.targetRootBone;
    auto pinsCopy = std::move(pr.targetPins);
    clothPull.gpuBoundMods[idCopy] = modIdx;
    clothPull.gpuProbeRetryAfter.erase(idCopy);
    ClothPullAbortProbe();
    Log("[ClothPull] GPU probe disambiguated " + idCopy + " -> " + modName +
        " (" + std::to_string(elapsed) + " ms)");
    ClothPullAttachActorToMod(roleCopy, idCopy, goCopy, rootCopy, std::move(pinsCopy), modIdx);
    return;
   }
   ++pr.disambigIdx;
   if (pr.disambigIdx >= pr.activeMods.size()) {
    const auto idCopy = pr.targetIdentity;
    int chosenMod = -1;
    if (hasPos == 0 && pr.activeMods.size() == 1) {
     chosenMod = pr.activeMods.front().first;
    }
    if (chosenMod >= 0) {
     const auto elapsed = now - pr.startedAt;
     const int roleCopy = pr.targetActorRole;
     void* goCopy = pr.targetModelGo;
     void* rootCopy = pr.targetRootBone;
     auto pinsCopy = std::move(pr.targetPins);
     clothPull.gpuBoundMods[idCopy] = chosenMod;
     clothPull.gpuProbeRetryAfter.erase(idCopy);
     ClothPullAbortProbe();
     Log("[ClothPull] GPU probe fallback-bound " + idCopy + " -> " +
         efmiScan.mods[static_cast<size_t>(chosenMod)].name + " (" + std::to_string(elapsed) + " ms)");
     ClothPullAttachActorToMod(roleCopy, idCopy, goCopy, rootCopy, std::move(pinsCopy), chosenMod);
    } else {
     // Cooldown retry (never permanent -1) in case the character was occluded or out of frame.
     clothPull.gpuProbeRetryAfter[idCopy] = now + 4500;
     ClothPullAbortProbe();
     Log("[ClothPull] GPU probe confirmed no pullable mod at " + idCopy + "'s position (will retry later)");
     ClothPullUpdateStatusText();
    }
    return;
   }
  }
 }

 // Phase 0 (Ready): Submit next probe step.
 ClothPullEnsureProbeSentinel();
 if (pr.stage == ClothPullGpuProbeState::Stage::ScanRange) {
  while (!pr.rangeStack.empty()) {
   auto rng = pr.rangeStack.back();
   pr.rangeStack.pop_back();
   if (rng.second <= rng.first) continue;
   // Split ranges larger than 14 so we never exceed d3d11.dll's 32-entry slot list even alongside Ryu.
   if (rng.second - rng.first > 14) {
    const size_t mid = rng.first + (rng.second - rng.first) / 2;
    pr.rangeStack.emplace_back(mid, rng.second);
    pr.rangeStack.emplace_back(rng.first, mid);
    continue;
   }
   pr.currentRange = rng;
   uint64_t slotOffset = 0;
   for (size_t i = rng.first; i < rng.second; ++i) {
    const int modIdx = pr.candidates[i];
    const auto& vbFile = clothPull.catalog[static_cast<size_t>(modIdx)].probeVb0;
    const uint64_t sk = kClothPullProbeSlotBase + (++slotOffset);
    if (mouthContact.submitInstance(vbFile.c_str(), sk, 99999.f, 99999.f, 99999.f, &kProbeDummyByte, 1)) {
     pr.activeSlots.push_back(sk);
    }
   }
   pr.stepPhase = ClothPullGpuProbeState::StepPhase::Settling;
   pr.stepPhaseAt = now;
   pr.stepTicks = 0;
   return;
  }

  // ScanRange finished! Log active mods discovered and verify world-position hit in Disambiguate.
  const auto elapsed = now - pr.startedAt;
  if (pr.activeMods.empty()) {
   Log("[ClothPull] GPU probe found 0 active pullable mods for " + pr.targetIdentity +
       " (" + std::to_string(elapsed) + " ms)");
   clothPull.gpuProbeRetryAfter[pr.targetIdentity] = now + 4000;
   ClothPullAbortProbe();
   ClothPullUpdateStatusText();
   return;
  }
  std::string activeNames;
  for (size_t i = 0; i < pr.activeMods.size(); ++i) {
   if (i) activeNames += ", ";
   activeNames += efmiScan.mods[static_cast<size_t>(pr.activeMods[i].first)].name;
  }
  Log("[ClothPull] GPU probe ScanRange for " + pr.targetIdentity + " active=[" + activeNames +
      "] ambHits=" + std::to_string(pr.ambientHitsMax) + " (" + std::to_string(elapsed) + " ms)");
  pr.stage = ClothPullGpuProbeState::Stage::Disambiguate;
  pr.disambigIdx = 0;
 }

 if (pr.stage == ClothPullGpuProbeState::Stage::Disambiguate && pr.disambigIdx < pr.activeMods.size()) {
  const int modIdx = pr.activeMods[pr.disambigIdx].first;
  const auto& vbFile = clothPull.catalog[static_cast<size_t>(modIdx)].probeVb0;
  const auto pts = ClothPullCollectActorProbePoints(pr.targetModelGo, pr.targetRootBone, pr.targetPins.get());
  uint64_t slotOffset = 0;
  for (const auto& p : pts) {
   const uint64_t sk = kClothPullProbeSlotBase + (++slotOffset);
   if (mouthContact.submitInstance(vbFile.c_str(), sk, p.x, p.y, p.z, &kProbeDummyByte, 1)) {
    pr.activeSlots.push_back(sk);
   }
  }
  if (pr.activeSlots.empty()) {
   ++pr.disambigIdx;
   return;
  }
  pr.stepPhase = ClothPullGpuProbeState::StepPhase::Settling;
  pr.stepPhaseAt = now;
  pr.stepTicks = 0;
 }
}

void ClothPullWalkProxyBones(void* tr, int depth, int& budget, Pins& pins, std::map<std::string, void*>& out) {
 if (!Living(tr) || depth > 28 || budget <= 0) return;
 --budget;
 const std::string name = ObjectName(tr);
 if (name == "Bip001_Pelvis" || name == "Bip001_Spine" || name == "Bip001_Spine1" ||
     name == "Bip001_Spine2" || name == "Bip001_Head" ||
     name == "Bip001_L_Thigh" || name == "Bip001_R_Thigh" ||
     name == "Bip001_L_Calf" || name == "Bip001_R_Calf" ||
     name == "Bip001_L_Foot" || name == "Bip001_R_Foot" ||
     name == "Bip001_L_UpperArm" || name == "Bip001_R_UpperArm" ||
     name == "Bip001_L_Forearm" || name == "Bip001_R_Forearm") {
  out.try_emplace(name, tr);
 }
 int count = 0;
 if (!Value(ChildCount, tr, count) || count < 0 || count > 512) return;
 for (int i = 0; i < count && budget > 0; ++i) {
  void* args[]{&i};
  ClothPullWalkProxyBones(pins.Keep(Call(Child, tr, args)), depth + 1, budget, pins, out);
 }
}

bool ClothPullBuildProxyActor(int actorRole, void* modelGo, void* rootBone, ClothPullProxyActor& out) {
 out = {};
 if (!Living(modelGo)) return false;
 out.actor = actorRole;
 out.modelGo = modelGo;
 out.pins = std::make_unique<Pins>();
 void* startTr = Living(rootBone) ? rootBone : out.pins->Keep(Call(GoTransform, modelGo));
 if (!Living(startTr)) return false;
 std::map<std::string, void*> b;
 int budget = 2048;
 ClothPullWalkProxyBones(startTr, 0, budget, *out.pins, b);
 auto addPrism = [&](const char* a, const char* c, float r) {
  auto ia = b.find(a), ic = b.find(c);
  if (ia != b.end() && ic != b.end()) out.limbs.push_back({ia->second, ic->second, r});
 };
 auto addSphere = [&](const char* a, float r) {
  auto ia = b.find(a);
  if (ia != b.end()) out.limbs.push_back({ia->second, nullptr, r});
 };
 addPrism("Bip001_Pelvis", "Bip001_Spine", 0.115f);
 addPrism("Bip001_Spine", "Bip001_Spine1", 0.110f);
 addPrism("Bip001_Spine1", "Bip001_Spine2", 0.120f);
 addSphere("Bip001_Pelvis", 0.115f);
 addSphere("Bip001_Spine2", 0.120f);
 addSphere("Bip001_Head", 0.095f);
 addPrism("Bip001_L_Thigh", "Bip001_L_Calf", 0.068f);
 addPrism("Bip001_R_Thigh", "Bip001_R_Calf", 0.068f);
 addPrism("Bip001_L_Calf", "Bip001_L_Foot", 0.048f);
 addPrism("Bip001_R_Calf", "Bip001_R_Foot", 0.048f);
 addPrism("Bip001_L_UpperArm", "Bip001_L_Forearm", 0.046f);
 addPrism("Bip001_R_UpperArm", "Bip001_R_Forearm", 0.046f);
 return !out.limbs.empty();
}

void ClothPullRebuildActors(ULONGLONG now, bool forceReprobe = false, const EaiLiquidD3D::CameraSnapshot* camSnap = nullptr) {
 clothPull.lastScanAt = now;
 ClothPullEnsureCatalog();
 if (forceReprobe) {
  clothPull.gpuBoundMods.clear();
  clothPull.gpuProbeRetryAfter.clear();
  ClothPullAbortProbe();
 }
 if (efmiScan.mods.empty()) {
  clothPull.actors.clear();
  clothPull.proxyOccluders.clear();
  clothPull.status = "未偵測到可拖曳的 EFMI 外型模組";
  return;
 }

 struct CandidateActor {
  int actor = 1;
  std::string identity;
  void* modelGo = nullptr;
  void* rootBone = nullptr;
  std::unique_ptr<Pins> pins;
 };
 std::vector<CandidateActor> candidates;

 // Partner actor: prefer live pose target, then spawnedCharacter.object, then team partner matching draft target.
 {
  CandidateActor c;
  c.actor = 1;
  c.pins = std::make_unique<Pins>();
  if (pose.pins && Living(pose.targetModel)) {
   c.modelGo = pose.targetModel;
   c.identity = Presets::Identity(ObjectName(pose.targetModel));
   c.rootBone = Living(pose.reverse.root) ? pose.reverse.root : BodyRoot(pose.targetModel, *c.pins);
  } else if (Living(spawnedCharacter.object) && !spawnedCharacter.identity.empty()) {
   c.modelGo = spawnedCharacter.object;
   c.identity = spawnedCharacter.identity;
   c.rootBone = BodyRoot(spawnedCharacter.object, *c.pins);
  } else if (!workflow.draft.target.empty()) {
   EachPartner(*c.pins, [&](void*, void* g, int) {
    if (c.modelGo) return;
    if (Presets::Identity(ObjectName(g)) != workflow.draft.target) return;
    c.modelGo = g;
    c.identity = workflow.draft.target;
    c.rootBone = BodyRoot(g, *c.pins);
   });
  }
  if (Living(c.modelGo) && !c.identity.empty()) candidates.push_back(std::move(c));
 }
 // Main actor
 {
  CandidateActor c;
  c.actor = 0;
  c.pins = std::make_unique<Pins>();
  auto leader = c.pins->Keep(Call(Main));
  auto model = leader ? c.pins->Keep(Call(Model, leader)) : nullptr;
  auto go = model ? c.pins->Keep(Call(ModelGo, model)) : nullptr;
  if (Living(go)) {
   c.modelGo = go;
   c.identity = Presets::Identity(ObjectName(go));
   c.rootBone = BodyRoot(go, *c.pins);
   if (!c.identity.empty()) candidates.push_back(std::move(c));
  }
 }

 if (forceReprobe) {
  ClothPullResetInteraction(false, false);
  clothPull.actors.clear();
  clothPull.proxyOccluders.clear();
 } else {
  // Prune dead or no-longer-candidate actors without tearing down still-valid actors.
  std::erase_if(clothPull.actors, [&](ClothPullActorBinding& a) {
   if (!Living(a.modelGo)) return true;
   for (const auto& c : candidates) {
    if (c.modelGo == a.modelGo && c.actor == a.actor) return false;
   }
   for (auto& g : a.garments) ClothPullClearSubmittedBuffers(g, false);
   return true;
  });
 }

 bool probeLaunched = false;
 for (auto& cand : candidates) {
  bool alreadyBound = false;
  for (const auto& a : clothPull.actors) {
   if (a.modelGo == cand.modelGo && a.actor == cand.actor) {
    alreadyBound = true;
    break;
   }
  }
  if (alreadyBound) continue;

  auto git = clothPull.gpuBoundMods.find(cand.identity);
  if (git != clothPull.gpuBoundMods.end() && git->second >= 0) {
   ClothPullAttachActorToMod(cand.actor, cand.identity, cand.modelGo, cand.rootBone, std::move(cand.pins), git->second);
   continue;
  }
  auto rit = clothPull.gpuProbeRetryAfter.find(cand.identity);
  if (rit != clothPull.gpuProbeRetryAfter.end() && now < rit->second) {
   continue;
  }
  // Wait until the actor is actually in the camera view before GPU-probing them (so Unity renders them).
  if (camSnap && !ClothPullIsActorInView(cand.modelGo, cand.rootBone, cand.pins.get(), *camSnap)) {
   clothPull.gpuProbeRetryAfter[cand.identity] = now + 700;
   continue;
  }
  // Not yet GPU-probed: kick off universal GPU hit-probe (one actor at a time; next actor probes right after).
  if (!probeLaunched && clothPull.probe.stage == ClothPullGpuProbeState::Stage::Idle) {
   ClothPullStartGpuProbeForActor(cand.actor, cand.identity, cand.modelGo, cand.rootBone, std::move(cand.pins));
   probeLaunched = true;
  }
 }

 // Keep skeleton-capsule proxy occluders for any live candidate actor without an EFMI body occluder
 // (e.g. vanilla/male character standing in front of a modded partner).
 std::erase_if(clothPull.proxyOccluders, [&](const ClothPullProxyActor& p) {
  if (!Living(p.modelGo)) return true;
  for (const auto& a : clothPull.actors) {
   if (a.modelGo == p.modelGo && !a.occluderTris.empty()) return true;
  }
  for (const auto& c : candidates) {
   if (c.modelGo == p.modelGo && c.actor == p.actor) return false;
  }
  return true;
 });
 for (const auto& cand : candidates) {
  if (!Living(cand.modelGo)) continue;
  bool hasEfmiOccluder = false;
  for (const auto& a : clothPull.actors) {
   if (a.modelGo == cand.modelGo && !a.occluderTris.empty()) { hasEfmiOccluder = true; break; }
  }
  if (hasEfmiOccluder) continue;
  bool hasProxy = false;
  for (const auto& p : clothPull.proxyOccluders) {
   if (p.modelGo == cand.modelGo && p.actor == cand.actor) { hasProxy = true; break; }
  }
  if (hasProxy) continue;
  ClothPullProxyActor proxy{};
  if (ClothPullBuildProxyActor(cand.actor, cand.modelGo, cand.rootBone, proxy)) {
   clothPull.proxyOccluders.push_back(std::move(proxy));
  }
 }

 ClothPullUpdateStatusText();
}

void ClothPullSubmitDeformed(ClothPullActorBinding& act,
                             ClothPullGarmentRuntime& gr,
                             const ClothPull::Vec3& worldPull,
                             float tension,
                             float detachProgress) {
 if (clothPull.activeSampleIdx < 0 || clothPull.activeSampleIdx >= static_cast<int>(gr.samples.size())) return;
 const auto& sample = gr.samples[static_cast<size_t>(clothPull.activeSampleIdx)];
 if (sample.boneIdx < 0 || sample.boneIdx >= static_cast<int>(act.bones.size())) return;
 const auto& bb = act.bones[static_cast<size_t>(sample.boneIdx)];
 if (!Living(bb.bone)) return;

 ReferenceMatrix w2lRaw{};
 if (!Value(WorldToLocal, bb.bone, w2lRaw)) return;
 ClothPull::Mat4 w2l = ClothPull::Mat4::FromRaw(w2lRaw.m);
 const auto localDelta = ClothPull::TransformVector(w2l, worldPull);
 const auto bindDelta = ClothPull::TransformVector(bb.invBindPose, localDelta);
 if (!ClothPull::Finite(bindDelta)) return;

 for (auto& buf : gr.buffers) {
  if (!buf.baseline || buf.baseline->empty()) continue;
  // Allocate deformed copy lazily ONCE per drag (DeformClothVertices overwrites every vi in
  // vertexIndices directly from *buf.baseline, so zero per-frame megabyte memcpy is needed!).
  if (buf.deformed.size() != buf.baseline->size()) {
   buf.deformed = *buf.baseline;
  }
  ClothPull::DeformClothVertices(
   *buf.baseline, buf.deformed, buf.stride, buf.vertexIndices,
   clothPull.grabBindPos, bindDelta, gr.softRadius, tension, detachProgress);
  ClothPullSubmitBufferSlice(buf, false);
 }
}

void ClothPullBeginDetach() {
 clothPull.phase = ClothPullPhase::Detaching;
 clothPull.detachTimer = 0.0f;
 clothPull.detachWorldDir = clothPull.currentWorldPull;
 if (ClothPull::Length(clothPull.detachWorldDir) < 0.018f) {
  clothPull.detachWorldDir = {0.f, -0.06f, 0.f};
 }
}

void ClothPullFinishDetach() {
 if (clothPull.activeActorIdx >= 0 && clothPull.activeActorIdx < static_cast<int>(clothPull.actors.size())) {
  auto& act = clothPull.actors[static_cast<size_t>(clothPull.activeActorIdx)];
  if (clothPull.activeGarmentIdx >= 0 && clothPull.activeGarmentIdx < static_cast<int>(act.garments.size())) {
   auto& gr = act.garments[static_cast<size_t>(clothPull.activeGarmentIdx)];
   const int modIdx = gr.def.modIndex;
   const std::string modSpace = gr.def.modSpace;
   const std::string binding = gr.def.controlBinding;
   const std::string displayName = gr.def.displayName;
   const float prevVal = gr.def.currentValue;
   const float hideVal = gr.def.hideValue;
   const bool previewOk = ClothPullPreviewControl(modSpace, binding, hideVal);
   ClothPullStrippedRecord rec{
    modIdx, modSpace, binding, displayName, prevVal, false, {}, {}
   };
   if (previewOk) {
    ClothPullClearSubmittedBuffers(gr, false);
    // Re-evaluates the actor's live garments immediately so newly revealed inner layers become draggable!
    ClothPullSyncControlValueInScan(modIdx, binding, hideVal);
    Log("[ClothPull] Stripped via EFMI var: " + displayName + " (" + binding +
        " " + std::to_string(prevVal) + " -> " + std::to_string(hideVal) + ")");
   } else {
    rec.usedNanFallback = true;
    gr.hiddenByNan = true;
    for (auto& buf : gr.buffers) {
     if (!buf.baseline || buf.baseline->empty()) continue;
     if (buf.deformed.size() != buf.baseline->size()) buf.deformed = *buf.baseline;
     ClothPull::HideClothVerticesNaN(buf.deformed, buf.stride, buf.vertexIndices);
     ClothPullSubmitBufferSlice(buf, true);
     buf.hiddenByNan = true;
     rec.nanFiles.push_back(buf.file);
     rec.nanSlotKeys.push_back(buf.slotKey);
    }
    Log("[ClothPull] Stripped via NaN fallback: " + displayName + " (EaiPreviewIniVariable unavailable for " +
        modSpace + "\\" + binding + ")");
   }
   clothPull.strippedStack.push_back(std::move(rec));
   clothPull.status = "已褪下服裝：" + displayName;
  }
 }
 ClothPullResetInteraction(false, false);
}

void ClothPullHandleOverlayInput(int type, int garmentGlobal, int sampleIdx, float normX, float normY) {
 std::lock_guard lock(clothPull.inputMutex);
 if (type == 0) {
  clothPull.pending.hasBegin = true;
  clothPull.pending.beginGarmentGlobal = garmentGlobal;
  clothPull.pending.beginSample = sampleIdx;
  clothPull.pending.beginX = normX;
  clothPull.pending.beginY = normY;
  clothPull.pending.hasEnd = false;
  clothPull.pending.hasCancel = false;
 } else if (type == 1) {
  clothPull.pending.hasMove = true;
  clothPull.pending.moveX = normX;
  clothPull.pending.moveY = normY;
 } else if (type == 2) {
  clothPull.pending.hasEnd = true;
 } else if (type == 3) {
  clothPull.pending.hasCancel = true;
 }
}

void PumpClothPull(float dt) {
#ifdef INTERACTION_NO_OVERLAY
 (void)dt;
 return;
#else
 bool boneAdjustMode = false;
 std::string dummyKey;
 int dummyField = -1;
 InteractionPanel::ReadBonePreviewFocus(boneAdjustMode, dummyKey, dummyField);

 // Active in Free Camera OR HypnoWorker H-scene orbit camera when Bone Adjustment Mode is OFF.
 const bool allowed = clothPull.enabled && (freeCamera.enabled || FreeCameraInput::orbitActive.load()) && !boneAdjustMode &&
                      !InteractionPanel::Editing() && GameFocused();
 if (!allowed) {
  ClothPullAbortProbe();
  if (clothPull.phase != ClothPullPhase::Idle) {
   ClothPullResetInteraction(true, false);
  } else if (clothPull.overlayActive) {
   InteractionPanel::ClearClothPullOverlay();
   clothPull.overlayActive = false;
  }
  return;
 }

 auto cam = Call(CameraMain);
 EaiLiquidD3D::CameraSnapshot camSnap{};
 if (!Living(cam) || !CaptureUnityCameraSnapshot(cam, camSnap) || !camSnap.valid) {
  if (clothPull.overlayActive) {
   InteractionPanel::ClearClothPullOverlay();
   clothPull.overlayActive = false;
  }
  return;
 }

 // Advance any in-flight universal GPU mod hit-probe.
 if (clothPull.probe.stage != ClothPullGpuProbeState::Stage::Idle) {
  ClothPullStepGpuProbe(camSnap);
 }

 const auto now = GetTickCount64();
 bool needRescan = false;
 if (clothPull.probe.stage == ClothPullGpuProbeState::Stage::Idle && clothPull.phase == ClothPullPhase::Idle) {
  if (clothPull.catalogGeneration != efmiScanGeneration) {
   needRescan = true;
  } else if (clothPull.actors.empty() && (now - clothPull.lastScanAt >= 800)) {
   needRescan = true;
  } else if (now - clothPull.lastScanAt >= 1200) {
   for (const auto& a : clothPull.actors) {
    if (!Living(a.modelGo)) { needRescan = true; break; }
   }
   if (!needRescan && Living(spawnedCharacter.object) && !spawnedCharacter.identity.empty()) {
    bool hasSpawned = false;
    for (const auto& a : clothPull.actors) if (a.modelGo == spawnedCharacter.object) hasSpawned = true;
    if (!hasSpawned) {
     const auto rit = clothPull.gpuProbeRetryAfter.find(spawnedCharacter.identity);
     if (rit == clothPull.gpuProbeRetryAfter.end() || now >= rit->second) needRescan = true;
    }
   }
   if (!needRescan && !lastControlled.empty() && !clothPull.gpuBoundMods.contains(lastControlled)) {
    const auto rit = clothPull.gpuProbeRetryAfter.find(lastControlled);
    if (rit == clothPull.gpuProbeRetryAfter.end() || now >= rit->second) needRescan = true;
   }
  }
 }
 if (needRescan) {
  ClothPullRebuildActors(now, false, &camSnap);
 }

 std::vector<std::pair<int, int>> flatGarments;
 auto rebuildFlatGarments = [&]() {
  flatGarments.clear();
  for (int ai = 0; ai < static_cast<int>(clothPull.actors.size()); ++ai) {
   const auto& act = clothPull.actors[static_cast<size_t>(ai)];
   if (!Living(act.modelGo)) continue;
   for (int gi = 0; gi < static_cast<int>(act.garments.size()); ++gi) {
    const auto& gr = act.garments[static_cast<size_t>(gi)];
    if (!gr.hiddenByNan) {
     flatGarments.emplace_back(ai, gi);
    }
   }
  }
 };
 rebuildFlatGarments();

 ClothPullRuntime::PendingInput ev{};
 {
  std::lock_guard lock(clothPull.inputMutex);
  ev = clothPull.pending;
  clothPull.pending = {};
 }

 if (ev.hasCancel) {
  ClothPullResetInteraction(false, false);
 }

 if (ev.hasBegin && clothPull.phase == ClothPullPhase::Idle &&
     ev.beginGarmentGlobal >= 0 && ev.beginGarmentGlobal < static_cast<int>(flatGarments.size())) {
  const auto [ai, gi] = flatGarments[static_cast<size_t>(ev.beginGarmentGlobal)];
  auto& act = clothPull.actors[static_cast<size_t>(ai)];
  auto& gr = act.garments[static_cast<size_t>(gi)];
  const int sampleIdx = (ev.beginSample >= 0 && ev.beginSample < static_cast<int>(gr.samples.size()))
                            ? ev.beginSample
                            : (gr.samples.empty() ? -1 : 0);
  if (sampleIdx >= 0) {
   const auto& s = gr.samples[static_cast<size_t>(sampleIdx)];
   if (s.boneIdx >= 0 && s.boneIdx < static_cast<int>(act.bones.size()) &&
       Living(act.bones[static_cast<size_t>(s.boneIdx)].bone)) {
    const auto& bb = act.bones[static_cast<size_t>(s.boneIdx)];
    ReferenceMatrix l2wRaw{};
    if (Value(LocalToWorld, bb.bone, l2wRaw)) {
     const auto wp = ClothPull::TransformPoint(ClothPull::Mat4::FromRaw(l2wRaw.m), s.boneLocalPos);
     float sx = 0.f, sy = 0.f, depth = 0.f;
     if (BoneGizmo::ProjectPoint(camSnap.view, camSnap.proj, wp, sx, sy, depth)) {
      ClothPull::Vec3 chosenLocal = s.boneLocalPos;
      ClothPull::Vec3 chosenBind = s.bindPos;
      ClothPull::Vec3 chosenWorld = wp;
      ClothPull::Vec3 clickWorld{};
      if (ClothPull::UnprojectAtDepth(camSnap.view.m, camSnap.proj.m, ev.beginX, ev.beginY, depth, clickWorld) &&
          ClothPull::Finite(clickWorld) &&
          ClothPull::Length(ClothPull::Sub(clickWorld, wp)) <= 0.14f) {
       ReferenceMatrix w2lRaw{};
       if (Value(WorldToLocal, bb.bone, w2lRaw)) {
        const auto loc = ClothPull::TransformPoint(ClothPull::Mat4::FromRaw(w2lRaw.m), clickWorld);
        const auto bp = ClothPull::TransformPoint(bb.invBindPose, loc);
        if (ClothPull::Finite(loc) && ClothPull::Finite(bp)) {
         chosenLocal = loc;
         chosenBind = bp;
         chosenWorld = clickWorld;
        }
       }
      }
      clothPull.phase = ClothPullPhase::Dragging;
      clothPull.activeActorIdx = ai;
      clothPull.activeGarmentIdx = gi;
      clothPull.activeSampleIdx = sampleIdx;
      clothPull.activeBoneLocalPos = chosenLocal;
      clothPull.grabBindPos = chosenBind;
      clothPull.anchorWorldPos = chosenWorld;
      clothPull.grabDepth = depth;
      clothPull.cursorNormX = ev.beginX;
      clothPull.cursorNormY = ev.beginY;
      clothPull.currentWorldPull = {};
      clothPull.reboundVel = {};
      clothPull.currentTension = 0.f;
      Log("[ClothPull] Begin drag: " + gr.def.displayName + " (" + gr.def.controlBinding +
          ", bufs=" + std::to_string(gr.buffers.size()) + ")");
     }
    }
   }
  }
 }

 if (ev.hasMove && clothPull.phase == ClothPullPhase::Dragging) {
  clothPull.cursorNormX = ev.moveX;
  clothPull.cursorNormY = ev.moveY;
 }

 const float threshM = std::clamp(clothPull.thresholdCm * 0.01f, 0.03f, 0.30f);

 if (clothPull.phase == ClothPullPhase::Dragging) {
  if (clothPull.activeActorIdx < 0 || clothPull.activeActorIdx >= static_cast<int>(clothPull.actors.size()) ||
      clothPull.activeGarmentIdx < 0 || clothPull.activeGarmentIdx >= static_cast<int>(clothPull.actors[static_cast<size_t>(clothPull.activeActorIdx)].garments.size())) {
   ClothPullResetInteraction(false, false);
  } else {
   auto& act = clothPull.actors[static_cast<size_t>(clothPull.activeActorIdx)];
   auto& gr = act.garments[static_cast<size_t>(clothPull.activeGarmentIdx)];
   if (clothPull.activeSampleIdx < 0 || clothPull.activeSampleIdx >= static_cast<int>(gr.samples.size())) {
    ClothPullResetInteraction(false, false);
   } else {
    const auto& s = gr.samples[static_cast<size_t>(clothPull.activeSampleIdx)];
    ReferenceMatrix l2wRaw{};
    if (s.boneIdx >= 0 && s.boneIdx < static_cast<int>(act.bones.size()) &&
        Living(act.bones[static_cast<size_t>(s.boneIdx)].bone) &&
        Value(LocalToWorld, act.bones[static_cast<size_t>(s.boneIdx)].bone, l2wRaw)) {
     clothPull.anchorWorldPos = ClothPull::TransformPoint(ClothPull::Mat4::FromRaw(l2wRaw.m), clothPull.activeBoneLocalPos);
     float asx = 0.f, asy = 0.f, adepth = 0.f;
     if (BoneGizmo::ProjectPoint(camSnap.view, camSnap.proj, clothPull.anchorWorldPos, asx, asy, adepth)) {
      clothPull.grabDepth = adepth;
     }
    }
    ClothPull::Vec3 cursorWorld{};
    if (ClothPull::UnprojectAtDepth(camSnap.view.m, camSnap.proj.m, clothPull.cursorNormX, clothPull.cursorNormY, clothPull.grabDepth, cursorWorld)) {
     const auto rawDelta = ClothPull::Sub(cursorWorld, clothPull.anchorWorldPos);
     clothPull.currentWorldPull = ClothPull::ApplyTensionResistance(rawDelta, threshM, clothPull.currentTension);
    }
    if (clothPull.currentTension >= 1.25f) {
     ClothPullBeginDetach();
    } else if (ev.hasEnd) {
     if (clothPull.currentTension >= 1.0f) {
      ClothPullBeginDetach();
     } else {
      clothPull.phase = ClothPullPhase::Rebounding;
      clothPull.reboundVel = {};
     }
    } else {
     ClothPullSubmitDeformed(act, gr, clothPull.currentWorldPull, clothPull.currentTension, 0.0f);
    }
   }
  }
 }

 if (clothPull.phase == ClothPullPhase::Rebounding) {
  if (clothPull.activeActorIdx < 0 || clothPull.activeActorIdx >= static_cast<int>(clothPull.actors.size()) ||
      clothPull.activeGarmentIdx < 0 || clothPull.activeGarmentIdx >= static_cast<int>(clothPull.actors[static_cast<size_t>(clothPull.activeActorIdx)].garments.size())) {
   ClothPullResetInteraction(false, false);
  } else {
   auto& act = clothPull.actors[static_cast<size_t>(clothPull.activeActorIdx)];
   auto& gr = act.garments[static_cast<size_t>(clothPull.activeGarmentIdx)];
   const bool settled = ClothPull::StepElasticRebound(clothPull.currentWorldPull, clothPull.reboundVel, dt);
   if (settled) {
    ClothPullClearSubmittedBuffers(gr, false);
    ClothPullResetInteraction(false, false);
   } else {
    const float t = std::clamp(ClothPull::Length(clothPull.currentWorldPull) / std::max(0.02f, threshM * 0.62f), 0.f, 1.f);
    ClothPullSubmitDeformed(act, gr, clothPull.currentWorldPull, t, 0.0f);
   }
  }
 }

 if (clothPull.phase == ClothPullPhase::Detaching) {
  if (clothPull.activeActorIdx < 0 || clothPull.activeActorIdx >= static_cast<int>(clothPull.actors.size()) ||
      clothPull.activeGarmentIdx < 0 || clothPull.activeGarmentIdx >= static_cast<int>(clothPull.actors[static_cast<size_t>(clothPull.activeActorIdx)].garments.size())) {
   ClothPullResetInteraction(false, false);
  } else {
   auto& act = clothPull.actors[static_cast<size_t>(clothPull.activeActorIdx)];
   auto& gr = act.garments[static_cast<size_t>(clothPull.activeGarmentIdx)];
   clothPull.detachTimer += std::clamp(dt, 0.001f, 0.05f);
   const float p = std::clamp(clothPull.detachTimer / 0.28f, 0.0f, 1.0f);
   ClothPullSubmitDeformed(act, gr, clothPull.detachWorldDir, 1.0f, p);
   if (p >= 1.0f) {
    ClothPullFinishDetach();
   }
  }
 }

 ClothPull::OverlayFrame frame{};
 frame.valid = true;
 frame.active = true;
 frame.dragging = (clothPull.phase == ClothPullPhase::Dragging);
 frame.detaching = (clothPull.phase == ClothPullPhase::Detaching);
 frame.tension = clothPull.currentTension;
 frame.readyToDetach = (clothPull.currentTension >= 1.0f);
 frame.cursorX = clothPull.cursorNormX;
 frame.cursorY = clothPull.cursorNormY;

 if (frame.dragging || frame.detaching) {
  float ax = 0.f, ay = 0.f, ad = 0.f;
  if (BoneGizmo::ProjectPoint(camSnap.view, camSnap.proj, clothPull.anchorWorldPos, ax, ay, ad)) {
   frame.anchorX = ax;
   frame.anchorY = ay;
  }
  if (clothPull.activeActorIdx >= 0 && clothPull.activeActorIdx < static_cast<int>(clothPull.actors.size())) {
   const auto& act = clothPull.actors[static_cast<size_t>(clothPull.activeActorIdx)];
   if (clothPull.activeGarmentIdx >= 0 && clothPull.activeGarmentIdx < static_cast<int>(act.garments.size())) {
    frame.activeLabel = act.garments[static_cast<size_t>(clothPull.activeGarmentIdx)].def.displayName;
   }
  }
 }

 auto emitTriIfOnScreen = [&](int garmentIdx, uint32_t v0, uint32_t v1, uint32_t v2, int s0, int s1, int s2) {
  const auto& a = frame.verts[v0];
  const auto& b = frame.verts[v1];
  const auto& c = frame.verts[v2];
  if (std::max({a.x, b.x, c.x}) < 0.f || std::min({a.x, b.x, c.x}) > 1.f ||
      std::max({a.y, b.y, c.y}) < 0.f || std::min({a.y, b.y, c.y}) > 1.f) {
   return;
  }
  frame.tris.push_back({garmentIdx, v0, v1, v2, s0, s1, s2});
 };

 auto emitOccluderOctahedron = [&](const ClothPull::Vec3& c, float r) {
  const ClothPull::Vec3 pts[6]{
   {c.x + r, c.y, c.z}, {c.x - r, c.y, c.z},
   {c.x, c.y + r, c.z}, {c.x, c.y - r, c.z},
   {c.x, c.y, c.z + r}, {c.x, c.y, c.z - r}
  };
  uint32_t vid[6]{};
  bool ok[6]{};
  for (int i = 0; i < 6; ++i) {
   float sx = 0.f, sy = 0.f, sd = 0.f;
   if (BoneGizmo::ProjectPoint(camSnap.view, camSnap.proj, pts[i], sx, sy, sd)) {
    vid[i] = static_cast<uint32_t>(frame.verts.size());
    frame.verts.push_back({sx, sy, sd});
    ok[i] = true;
   }
  }
  constexpr int kFaces[8][3]{
   {2, 0, 4}, {2, 4, 1}, {2, 1, 5}, {2, 5, 0},
   {3, 4, 0}, {3, 1, 4}, {3, 5, 1}, {3, 0, 5}
  };
  for (const auto& f : kFaces) {
   if (ok[f[0]] && ok[f[1]] && ok[f[2]]) {
    emitTriIfOnScreen(-1, vid[f[0]], vid[f[1]], vid[f[2]], -1, -1, -1);
   }
  }
 };

 auto emitOccluderLimb = [&](const ClothPull::Vec3& pA, const ClothPull::Vec3& pB, float r) {
  const auto diff = ClothPull::Sub(pB, pA);
  const float len = ClothPull::Length(diff);
  if (!std::isfinite(len) || len < 1e-4f) {
   emitOccluderOctahedron(pA, r);
   return;
  }
  const auto dir = ClothPull::Scale(diff, 1.0f / len);
  const ClothPull::Vec3 ref = (std::abs(dir.y) < 0.9f) ? ClothPull::Vec3{0.f, 1.f, 0.f} : ClothPull::Vec3{1.f, 0.f, 0.f};
  auto cross = [](const ClothPull::Vec3& a, const ClothPull::Vec3& b) -> ClothPull::Vec3 {
   return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
  };
  auto u = cross(dir, ref);
  const float ul = ClothPull::Length(u);
  if (ul < 1e-5f) return;
  u = ClothPull::Scale(u, 1.0f / ul);
  const auto v = cross(dir, u);

  constexpr int kSegs = 6;
  constexpr float kCos[kSegs]{1.f, 0.5f, -0.5f, -1.f, -0.5f, 0.5f};
  constexpr float kSin[kSegs]{0.f, 0.8660254f, 0.8660254f, 0.f, -0.8660254f, -0.8660254f};
  uint32_t ringA[kSegs]{}, ringB[kSegs]{}, capA = 0, capB = 0;
  bool okA[kSegs]{}, okB[kSegs]{}, okCapA = false, okCapB = false;

  auto projAdd = [&](const ClothPull::Vec3& pt, uint32_t& outVid) -> bool {
   float sx = 0.f, sy = 0.f, sd = 0.f;
   if (!BoneGizmo::ProjectPoint(camSnap.view, camSnap.proj, pt, sx, sy, sd)) return false;
   outVid = static_cast<uint32_t>(frame.verts.size());
   frame.verts.push_back({sx, sy, sd});
   return true;
  };
  for (int i = 0; i < kSegs; ++i) {
   const auto rad = ClothPull::Add(ClothPull::Scale(u, kCos[i] * r), ClothPull::Scale(v, kSin[i] * r));
   okA[i] = projAdd(ClothPull::Add(pA, rad), ringA[i]);
   okB[i] = projAdd(ClothPull::Add(pB, rad), ringB[i]);
  }
  okCapA = projAdd(ClothPull::Sub(pA, ClothPull::Scale(dir, r * 0.55f)), capA);
  okCapB = projAdd(ClothPull::Add(pB, ClothPull::Scale(dir, r * 0.55f)), capB);

  for (int i = 0; i < kSegs; ++i) {
   const int j = (i + 1) % kSegs;
   if (okA[i] && okB[i] && okB[j]) emitTriIfOnScreen(-1, ringA[i], ringB[i], ringB[j], -1, -1, -1);
   if (okA[i] && okB[j] && okA[j]) emitTriIfOnScreen(-1, ringA[i], ringB[j], ringA[j], -1, -1, -1);
   if (okCapA && okA[i] && okA[j]) emitTriIfOnScreen(-1, capA, ringA[j], ringA[i], -1, -1, -1);
   if (okCapB && okB[i] && okB[j]) emitTriIfOnScreen(-1, capB, ringB[i], ringB[j], -1, -1, -1);
  }
 };

 // Rebuild flatGarments AFTER Detaching/ClothPullFinishDetach because stripping a garment
 // calls ClothPullRebuildActorGarments and shrinks/rebuilds act.garments!
 rebuildFlatGarments();

 frame.garmentLabels.reserve(flatGarments.size());
 frame.verts.reserve(2048);
 frame.tris.reserve(4096);

 // Map (actorIdx, garmentIdx) -> globalIdx for O(1) lookup per actor.
 std::vector<std::vector<int>> actorGarmentToGlobal(clothPull.actors.size());
 for (int globalIdx = 0; globalIdx < static_cast<int>(flatGarments.size()); ++globalIdx) {
  const auto [ai, gi] = flatGarments[static_cast<size_t>(globalIdx)];
  if (ai < 0 || ai >= static_cast<int>(clothPull.actors.size())) continue;
  const auto& act = clothPull.actors[static_cast<size_t>(ai)];
  if (gi < 0 || gi >= static_cast<int>(act.garments.size())) continue;
  frame.garmentLabels.push_back(act.garments[static_cast<size_t>(gi)].def.displayName);
  if (actorGarmentToGlobal[static_cast<size_t>(ai)].empty()) {
   actorGarmentToGlobal[static_cast<size_t>(ai)].assign(act.garments.size(), -1);
  }
  actorGarmentToGlobal[static_cast<size_t>(ai)][static_cast<size_t>(gi)] = globalIdx;
 }

 // Project garment surface meshes + EFMI body occluder meshes for each bound actor.
 for (size_t ai = 0; ai < clothPull.actors.size(); ++ai) {
  const auto& act = clothPull.actors[ai];
  if (!Living(act.modelGo)) continue;

  std::vector<ClothPull::Mat4> boneWorld(act.bones.size());
  std::vector<uint8_t> boneState(act.bones.size(), 0); // 0=unfetched, 1=valid, 2=invalid
  auto getBoneMat = [&](int boneIdx) -> const ClothPull::Mat4* {
   if (boneIdx < 0 || boneIdx >= static_cast<int>(act.bones.size())) return nullptr;
   auto& st = boneState[static_cast<size_t>(boneIdx)];
   if (st == 1) return &boneWorld[static_cast<size_t>(boneIdx)];
   if (st == 2) return nullptr;
   void* bone = act.bones[static_cast<size_t>(boneIdx)].bone;
   ReferenceMatrix rm{};
   if (!Living(bone) || !Value(LocalToWorld, bone, rm)) {
    st = 2;
    return nullptr;
   }
   boneWorld[static_cast<size_t>(boneIdx)] = ClothPull::Mat4::FromRaw(rm.m);
   st = 1;
   return &boneWorld[static_cast<size_t>(boneIdx)];
  };

  auto projectSamplePool = [&](const std::vector<ClothPullSample>& pool,
                               std::vector<int32_t>& outVertMap) {
   outVertMap.assign(pool.size(), -1);
   for (size_t si = 0; si < pool.size(); ++si) {
    const auto& s = pool[si];
    const auto* mat = getBoneMat(s.boneIdx);
    if (!mat) continue;
    const auto wp = ClothPull::TransformPoint(*mat, s.boneLocalPos);
    float sx = 0.f, sy = 0.f, sd = 0.f;
    if (!BoneGizmo::ProjectPoint(camSnap.view, camSnap.proj, wp, sx, sy, sd)) continue;
    outVertMap[si] = static_cast<int32_t>(frame.verts.size());
    frame.verts.push_back({sx, sy, sd});
   }
  };

  std::vector<int32_t> vertMap;
  for (size_t gi = 0; gi < act.garments.size(); ++gi) {
   const auto& gr = act.garments[gi];
   if (gr.hiddenByNan) continue;
   const int globalIdx = (gi < actorGarmentToGlobal[ai].size()) ? actorGarmentToGlobal[ai][gi] : -1;
   if (globalIdx < 0) continue;

   projectSamplePool(gr.samples, vertMap);
   if (!gr.pickTris.empty()) {
    for (const auto& t : gr.pickTris) {
     if (t[0] >= vertMap.size() || t[1] >= vertMap.size() || t[2] >= vertMap.size()) continue;
     const int32_t v0 = vertMap[t[0]], v1 = vertMap[t[1]], v2 = vertMap[t[2]];
     if (v0 < 0 || v1 < 0 || v2 < 0) continue;
     emitTriIfOnScreen(globalIdx,
                       static_cast<uint32_t>(v0), static_cast<uint32_t>(v1), static_cast<uint32_t>(v2),
                       static_cast<int>(t[0]), static_cast<int>(t[1]), static_cast<int>(t[2]));
    }
   } else {
    for (size_t si = 0; si < vertMap.size(); ++si) {
     if (vertMap[si] < 0) continue;
     const auto& v = frame.verts[static_cast<size_t>(vertMap[si])];
     if (v.x >= 0.f && v.x <= 1.f && v.y >= 0.f && v.y <= 1.f) {
      frame.samples.push_back({globalIdx, static_cast<int>(si), v.x, v.y, v.depth});
     }
    }
   }
  }

  // Project non-strippable EFMI body/nude occluders for this actor.
  if (!act.occluderTris.empty()) {
   projectSamplePool(act.occluderVerts, vertMap);
   for (const auto& t : act.occluderTris) {
    if (t[0] >= vertMap.size() || t[1] >= vertMap.size() || t[2] >= vertMap.size()) continue;
    const int32_t v0 = vertMap[t[0]], v1 = vertMap[t[1]], v2 = vertMap[t[2]];
    if (v0 < 0 || v1 < 0 || v2 < 0) continue;
    emitTriIfOnScreen(-1, static_cast<uint32_t>(v0), static_cast<uint32_t>(v1), static_cast<uint32_t>(v2), -1, -1, -1);
   }
  }

  // Also add a conservative head proxy occluder for vanilla un-modded heads.
  if (Living(act.headBone)) {
   PoseMath::Vector3 hp{};
   if (Value(Position, act.headBone, hp) && PoseMath::Finite(hp)) {
    emitOccluderOctahedron(hp, 0.088f);
   }
  }
 }

 // Project skeleton-capsule proxy occluders for non-EFMI actors in the scene (e.g. male protagonist in front).
 for (const auto& proxy : clothPull.proxyOccluders) {
  if (!Living(proxy.modelGo)) continue;
  for (const auto& limb : proxy.limbs) {
   if (!Living(limb.boneA)) continue;
   PoseMath::Vector3 pA{};
   if (!Value(Position, limb.boneA, pA) || !PoseMath::Finite(pA)) continue;
   if (!limb.boneB) {
    emitOccluderOctahedron(pA, limb.radius);
   } else if (Living(limb.boneB)) {
    PoseMath::Vector3 pB{};
    if (Value(Position, limb.boneB, pB) && PoseMath::Finite(pB)) {
     emitOccluderLimb(pA, pB, limb.radius);
    }
   }
  }
 }

 InteractionPanel::UpdateClothPullOverlay(frame);
 clothPull.overlayActive = true;
#endif
}
