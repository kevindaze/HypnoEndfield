// HypnoEndfield runtime bridge: connects HypnoEndfield::SessionState
// to EAI's live expression driver (ahegao.settings) and paired animation playback.

HypnoEndfield::SessionState hypnoSession;
std::map<std::string, HypnoEndfield::SessionState> hypnoSessionsByKey;
std::string hypnoLockedKey;
std::string hypnoLockedName;
bool hypnoLockedIsNpc = false;
std::unique_ptr<Pins> hypnoLockedPins;
void* hypnoLockedGo = nullptr;
bool hypnoFreeUnlock = false;
std::string hypnoActivePosition = "seijoui";
std::string hypnoActivePhase = "Weak";
std::string hypnoLastVoice = "re_reply_01";
std::string hypnoStatus = "催眠相機就緒（請將鏡頭對準女角或 NPC 再發動催眠）";
HypnoEndfield::Stage hypnoLastSyncedStage = HypnoEndfield::Stage::Awake;
bool hypnoExpressionLinked = false;

inline float HypnoDepthForKey(const std::string& key) {
 if (key.empty()) return 0.f;
 if (key == hypnoLockedKey) return hypnoSession.depth;
 auto it = hypnoSessionsByKey.find(key);
 return it != hypnoSessionsByKey.end() ? it->second.depth : 0.f;
}

inline void SwitchHypnoTarget(const std::string& key, const std::string& displayName, bool isNpc) {
 if (key.empty()) return;
 if (!hypnoLockedKey.empty() && hypnoLockedKey != key) {
  hypnoSessionsByKey[hypnoLockedKey] = hypnoSession;
 }
 hypnoLockedKey = key;
 hypnoLockedName = displayName;
 hypnoLockedIsNpc = isNpc;
 auto it = hypnoSessionsByKey.find(key);
 if (it != hypnoSessionsByKey.end()) {
  hypnoSession = it->second;
 } else {
  const auto curMode = hypnoSession.activeMode;
  hypnoSession = HypnoEndfield::SessionState{};
  hypnoSession.activeMode = curMode;
  hypnoSessionsByKey[key] = hypnoSession;
 }
 hypnoExpressionLinked = false;
}

std::string FindHypnoPairId(const std::string& key, const std::string& phase) {
 std::string lowerPhase = phase;
 for (char& c : lowerPhase) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
 const std::string wantedClip = "clip:hw_" + key + "_" + lowerPhase + "_m";
 for (const auto& pair : pairedAnimations.pairs) {
  if (pair.base.controlledAnimation == wantedClip) return pair.id;
 }
 // Fallback to Weak if requested phase doesn't exist for this position
 const std::string fallbackClip = "clip:hw_" + key + "_weak_m";
 for (const auto& pair : pairedAnimations.pairs) {
  if (pair.base.controlledAnimation == fallbackClip) return pair.id;
 }
 return {};
}

void SyncHypnoExpression(bool force = false) {
 const auto stage = hypnoSession.CurrentStage();
 if (!force && hypnoExpressionLinked && stage == hypnoLastSyncedStage) return;
 hypnoLastSyncedStage = stage;
 hypnoLastVoice = std::string(hypnoSession.ActiveVoiceCue());
 // NEVER drive Pelica / squad operator facial expressions when the hypnotized target is a street NPC!
 if (hypnoLockedIsNpc) {
  hypnoExpressionLinked = true;
  return;
 }
 const auto expr = HypnoEndfield::ExpressionForStageAndMode(stage, hypnoSession.activeMode);
 ahegao.directBoneActive = false;
 ahegao.settings.autoLink = false;
 ahegao.settings.gazeMode = expr.gazeMode;
 ahegao.settings.pupilShrink = expr.pupilShrink;
 ahegao.settings.gazeHold = expr.gazeHold;
 ahegao.settings.mouthMode = expr.mouthMode;
 ahegao.settings.blushMode = expr.blushMode;
 ahegao.settings.blushIndex = expr.blushIndex;
 ahegao.settings.climaxPreset = expr.climaxPreset;
 ahegao.settings.presetStage = expr.presetStage;
 ahegao.settings.browsMode = (stage == HypnoEndfield::Stage::Awake) ? 0 : 1;
 ahegao.settings.tremorMode = (static_cast<int>(stage) >= static_cast<int>(HypnoEndfield::Stage::DeepTrance)) ? 2 : 1;
 ahegao.settings.tongueMode = (stage == HypnoEndfield::Stage::Obedient) ? 2 : 1;
 SyncExpressionIdleStatus();
 hypnoExpressionLinked = true;
}

void PumpHypnosis(float dt) {
 if (!hypnoExpressionLinked && hypnoSession.depth <= 0.0f) return;
 const auto before = hypnoSession.CurrentStage();
 hypnoSession.Tick(dt);
 if (!hypnoLockedKey.empty()) hypnoSessionsByKey[hypnoLockedKey] = hypnoSession;
 const auto after = hypnoSession.CurrentStage();
 if (after != before) {
  SyncHypnoExpression(true);
 }
}

Presets::Json HypnoJson() {
 const auto stage = hypnoSession.CurrentStage();
 const auto expr = HypnoEndfield::ExpressionForStageAndMode(stage, hypnoSession.activeMode);
 const auto ov = HypnoEndfield::OverlayForStage(stage);
 auto positions = Presets::Json::array();
 for (const auto& p : HypnoEndfield::kPositions) {
  const std::string key(p.key);
  const std::string pairId = FindHypnoPairId(key, hypnoActivePhase);
  const bool stageUnlocked = static_cast<int>(stage) >= static_cast<int>(p.requiredStage);
  positions.push_back({
   {"key", key},
   {"name", std::string(p.zhName)},
   {"required_stage", static_cast<int>(p.requiredStage)},
   {"required_stage_name", std::string(HypnoEndfield::StageNameZh(p.requiredStage))},
   {"attach", std::string(p.attachTarget)},
   {"unlocked", stageUnlocked || hypnoFreeUnlock},
   {"stage_unlocked", stageUnlocked},
   {"pair_id", pairId},
   {"active", key == hypnoActivePosition}
  });
 }
 return {
  {"depth", std::round(hypnoSession.depth * 10.0f) / 10.0f},
  {"resistance", std::round(hypnoSession.resistance * 10.0f) / 10.0f},
  {"arousal", std::round(hypnoSession.arousal * 10.0f) / 10.0f},
  {"development", std::round(hypnoSession.development * 10.0f) / 10.0f},
  {"stage", static_cast<int>(stage)},
  {"stage_name", std::string(HypnoEndfield::StageNameZh(stage))},
  {"mode", static_cast<int>(hypnoSession.activeMode)},
  {"mode_name", std::string(HypnoEndfield::ModeNameZh(hypnoSession.activeMode))},
  {"archetype", static_cast<int>(hypnoSession.archetype)},
  {"weak_point", static_cast<int>(hypnoSession.weakPoint)},
  {"free_unlock", hypnoFreeUnlock},
  {"active_position", hypnoActivePosition},
  {"active_phase", hypnoActivePhase},
  {"recommended_phase", std::string(HypnoEndfield::RecommendedPhase(stage))},
  {"voice_cue", hypnoLastVoice},
  {"status", hypnoStatus},
  {"linked_pairs", static_cast<int>(pairedAnimations.pairs.size())},
  {"loaded_clips", static_cast<int>(animationLibrary.size())},
  {"connected", hook != 0},
  {"overlay", {{"vignette", ov.vignette}, {"spiral_alpha", ov.spiralAlpha}, {"pulse_hz", ov.pulseHz}}},
  {"expression_directive", {
   {"gaze_mode", expr.gazeMode},
   {"pupil_shrink", expr.pupilShrink},
   {"gaze_hold", expr.gazeHold},
   {"mouth_mode", expr.mouthMode},
   {"blush_mode", expr.blushMode},
   {"blush_index", expr.blushIndex},
   {"climax_preset", expr.climaxPreset},
   {"preset_stage", expr.presetStage}
  }},
  {"positions", positions}
 };
}

bool TrySwapHypnoClipsInPlace(const Presets::Entry& entry, const std::string& pairId, bool posChanged) {
 if (!hook || !pose.pins || pose.mode != Mode::Custom || !pose.clip || !pose.controlledClip) return false;
 if (pose.mainStopped || pose.partnerStopped) return false;
 if (!Living(pose.root) || !Living(pose.reverse.root) || !Living(pose.head) ||
     !Living(pose.model) || !Living(pose.targetModel)) return false;
 if (!leases->owns(pose.root, id, pose.lease) || !leases->owns(pose.reverse.root, id, pose.reverse.lease)) return false;
 if (!entry.animation.starts_with("clip:") || !entry.controlledAnimation.starts_with("clip:")) return false;
 const std::string partnerCur = Presets::Identity(ObjectName(pose.targetModel));
 if (entry.target != partnerCur) return false;
 const auto pIt = animationLibrary.find(entry.animation.substr(5));
 const auto mIt = animationLibrary.find(entry.controlledAnimation.substr(5));
 if (pIt == animationLibrary.end() || mIt == animationLibrary.end()) return false;
 auto newPartner = pIt->second;
 auto newMain = mIt->second;
 if (!newPartner || !newMain || !newPartner->absolute || !newMain->absolute) return false;
 if (newPartner->targetActor != 1 || newMain->targetActor != 0) return false;
 if (newPartner->targetCharacter != pose.clip->targetCharacter ||
     newMain->targetCharacter != pose.controlledClip->targetCharacter) return false;

 // Snapshot current visual bone transforms before swapping tracks so the transition crossfades smoothly.
 std::vector<std::pair<bool, PoseMath::Quaternion>> prevRots(pose.customBones.size());
 std::vector<std::pair<bool, PoseMath::Vector3>> prevPoss(pose.customBones.size());
 for (size_t i = 0; i < pose.customBones.size(); ++i) {
  auto& b = pose.customBones[i];
  if (b.wrote) prevRots[i] = {true, b.written};
  else {
   PoseMath::Quaternion q{};
   prevRots[i] = {Living(b.bone) && Rotation(b.bone, q), q};
  }
  if (b.positionWrote) prevPoss[i] = {true, b.positionWritten};
  else {
   PoseMath::Vector3 v{};
   prevPoss[i] = {Living(b.bone) && Value(LocalPosition, b.bone, v), v};
  }
 }
 const PoseMath::Vector3 prevPartnerAnchor = pose.partnerPlacement.anchor;
 const PoseMath::Quaternion prevPartnerAnchorRot = pose.partnerPlacement.anchorRotation;

 // Build bone-name lookup for both new clips and rebind tracks in place.
 std::map<std::string, size_t> mainTrackByName, partnerTrackByName;
 for (size_t i = 0; i < newMain->tracks.size(); ++i) {
  if (newMain->tracks[i].actor == 0 && !newMain->tracks[i].keys.empty()) {
   mainTrackByName[newMain->tracks[i].bone] = i;
  }
 }
 for (size_t i = 0; i < newPartner->tracks.size(); ++i) {
  if (newPartner->tracks[i].actor == 1 && !newPartner->tracks[i].keys.empty()) {
   partnerTrackByName[newPartner->tracks[i].bone] = i;
  }
 }
 for (auto& b : pose.customBones) {
  if (!Living(b.bone)) continue;
  const auto& map = (b.actor == 0) ? mainTrackByName : partnerTrackByName;
  const auto clipSz = (b.actor == 0) ? newMain->tracks.size() : newPartner->tracks.size();
  const auto name = ObjectName(b.bone);
  if (auto it = map.find(name); it != map.end()) {
   b.track = it->second;
   b.holdRotation = false;
  } else if (b.track < clipSz) {
   b.track = clipSz;
  }
 }

 // Swap clip pointers & playback clocks without touching leases or exiting the H-scene.
 pose.clip = newPartner;
 pose.controlledClip = newMain;
 pose.clipTime = 0.f;
 pose.mainTime = 0.f;
 pose.rangeStart = 0.f;
 pose.rangeEnd = newPartner->duration;
 pose.mainStart = 0.f;
 pose.mainEnd = newMain->duration;
 pose.rangeLoop = false;
 pose.mainRangeLoop = false;
 pose.clipPaused = false;
 pose.mainPaused = false;
 pose.scrubbing = false;
 pose.mainScrubbing = false;
 pose.loopCount = 0;
 pose.crossfadeDuration = 0.f;
 pose.blendFromAnchorValid = false;
 pendingSeek.reset();
 pendingMainSeek.reset();
 pendingPreview = false;
 pendingSelectionStop = false;
 restoreRequested = false;

 // Re-apply draft metadata & attachment settings in place.
 workflow.draft = entry;
 workflow.draft.enabled = true;
 workflow.draft.pairId = pairId;
 gripTarget = entry.grip;
 gripCurrent = entry.grip;
 boneTarget = entry.bones;
 controlledPose = entry.controlledPose;
 controlledSupport = entry.controlledSupport;
 supportTarget = entry.support;
 selectedClip = newPartner->id;
 selectedControlledClip = newMain->id;
 timelineDraft = {newPartner->id, 0.f, 0.f, newPartner->duration, false};
 mainTimelineDraft = {newMain->id, 0.f, 0.f, newMain->duration, false};
 pose.contactAlignment = entry.contactAlignment;
 pose.contactPairId = pairId;
 ApplyDraftAttachment();

 // Update partner placement anchor from sourceScene delta (if available) with smooth lerp.
 RuntimeRetarget::SourceScenePlacement sp{};
 if (newMain->sourceScene && newPartner->sourceScene) {
  sp = RuntimeRetarget::ComputeSourceSceneRootDelta(*newMain->sourceScene, *newPartner->sourceScene, nullptr, nullptr);
 }
 auto& a = pose.placement;
 auto& b = pose.partnerPlacement;
 if (sp.active) {
  b.anchor = Handshake::Add(a.anchor, PoseMath::Rotate(a.startRotation, sp.rootDelta));
 } else {
  b.anchor = Handshake::Add(a.anchor, PoseMath::Rotate(a.startRotation, {0.f, 0.f, newPartner->distance}));
 }
 b.anchorRotation = PoseMath::Multiply(a.startRotation, PoseMath::YawPitch(newPartner->partnerYaw, 0.f));

 // Compute auto-contact offset BEFORE turning on crossfade so backfill/contact sampling uses exact t=0.
 ComputeAutoContactOffset();

 // Activate smooth crossfade over 0.22s (hides phase jumps & guriguri's 180° flip smoothly).
 for (size_t i = 0; i < pose.customBones.size(); ++i) {
  pose.customBones[i].blendFromValid = prevRots[i].first;
  pose.customBones[i].blendFromRot = prevRots[i].second;
  pose.customBones[i].blendFromPosValid = prevPoss[i].first;
  pose.customBones[i].blendFromPos = prevPoss[i].second;
 }
 pose.blendFromPartnerAnchor = prevPartnerAnchor;
 pose.blendFromPartnerAnchorRot = prevPartnerAnchorRot;
 pose.blendFromAnchorValid = true;
 pose.crossfadeElapsed = 0.f;
 pose.crossfadeDuration = 0.22f;
 Log("[HypnoSwap] In-place crossfade swap -> " + newPartner->id + " / " + newMain->id +
     " (posChanged=" + std::to_string(int(posChanged)) + ", xf=0.22s)");
 return true;
}

std::string hypnoPendingNpcPosKey;
std::string hypnoPendingNpcPhase;
bool hypnoPendingNpcHStart = false;
bool hypnoPendingNpcHStop = false;
bool hypnoNpcHActiveFlag = false;

bool PlayHypnoPosition(const std::string& key, const std::string& phase) {
 // For hypnotized Valley IV / street NPCs: play the exact HypnoWorker female clip directly
 // on the GPU-skinned 21-bone hw_body_female.hwb FK animator (NEVER falls back to Pelica!).
 if (hypnoLockedIsNpc) {
  const bool foundSpec = std::any_of(HypnoEndfield::kPositions.begin(), HypnoEndfield::kPositions.end(),
   [&](const auto& p) { return p.key == key; });
  if (!foundSpec) { hypnoStatus = "找不到指定體位：" + key; return false; }
  const std::string effPhase = phase.empty() ? std::string(HypnoEndfield::RecommendedPhase(hypnoSession.CurrentStage())) : phase;
  hypnoActivePosition = key;
  hypnoActivePhase = effPhase;
  hypnoPendingNpcPosKey = key;
  hypnoPendingNpcPhase = effPhase;
  hypnoPendingNpcHStart = true;
  hypnoNpcHActiveFlag = true;
  hypnoStatus = "NPC 素體動畫：" + hypnoLockedName + " · " + key + " (" + effPhase + ")";
  Log("[HypnoNpcH] Queued FK clip -> " + key + "_" + effPhase + "_f for " + hypnoLockedKey);
  return true;
 }
 if (!hypnoLockedKey.empty()) {
  workflow.draft.target = hypnoLockedKey;
  selectedIdentity = hypnoLockedKey;
 }
 const bool foundSpec = std::any_of(HypnoEndfield::kPositions.begin(), HypnoEndfield::kPositions.end(),
  [&](const auto& p) { return p.key == key; });
 if (!foundSpec) { hypnoStatus = "找不到指定體位：" + key; return false; }
 if (!hypnoFreeUnlock && !hypnoSession.IsPositionUnlocked(key)) {
  hypnoStatus = "尚未解鎖此體位（請先提升催眠深度，或開啟「自由解鎖」）";
  return false;
 }
 const bool posChanged = (key != hypnoActivePosition);
 const std::string effPhase = phase.empty() ? std::string(HypnoEndfield::RecommendedPhase(hypnoSession.CurrentStage())) : phase;
 const std::string pairId = FindHypnoPairId(key, effPhase);
 if (pairId.empty()) {
  hypnoStatus = "找不到對應配對動畫：" + key + " (" + effPhase + ")";
  return false;
 }
 hypnoActivePosition = key;
 hypnoActivePhase = effPhase;
 syncAnimations = true;
 calibrationLoop = true;
 controlledLoop = true;

 // Fast path: seamless in-place clip swap when already playing an H-scene with the same partner.
 if (hook && pose.pins && pose.mode == Mode::Custom) {
  const auto selected = pendingRoleSelection.empty() ? workflow.draft.target : pendingRoleSelection;
  const auto activeControlled = Presets::ValidCharacter(lastControlled) ? lastControlled : workflow.draft.controlled;
  Presets::Entry entry;
  if (pairedAnimations.Resolve(pairId, activeControlled, selected, true, entry) &&
      TrySwapHypnoClipsInPlace(entry, pairId, posChanged)) {
   SyncHypnoExpression(true);
   hypnoStatus = "已無縫切換：" + key + " (" + effPhase + ")";
   pairedUiPending = true;
   return true;
  }
 }

 if (!LoadPairedDraft(pairId)) {
  hypnoStatus = "載入體位失敗：" + panelStatus;
  return false;
 }
 SyncHypnoExpression(true);
 if (hook) {
  QueueCalibrationPreview(false, false);
  hypnoStatus = "已切換體位：" + key + " (" + effPhase + ") — 雙人同步播放中";
 } else {
  hypnoStatus = "已預先選取體位：" + key + " (" + effPhase + ") — 請先連接遊戲入口後再播放";
 }
 pairedUiPending = true;
 return true;
}

bool HandleHypnoCommand(const std::string& command, const Presets::Json& payload, const char* request) {
 if (command != "hypno_get" && command != "hypno_config" &&
     command != "hypno_action" && command != "hypno_play_position") {
  return false;
 }
 bool ok = true;
 if (command == "hypno_config") {
  if (payload.contains("archetype")) hypnoSession.archetype = static_cast<HypnoEndfield::Archetype>(std::clamp(payload.at("archetype").get<int>(), 0, 3));
  if (payload.contains("weak_point")) hypnoSession.weakPoint = static_cast<HypnoEndfield::WeakPoint>(std::clamp(payload.at("weak_point").get<int>(), 0, 4));
  if (payload.contains("free_unlock")) hypnoFreeUnlock = payload.at("free_unlock").get<bool>();
  if (payload.contains("phase")) {
   auto ph = payload.at("phase").get<std::string>();
   if (ph == "Standby" || ph == "Insert" || ph == "Weak" || ph == "Strong" || ph == "Finish" || ph == "After")
    hypnoActivePhase = ph;
  }
  hypnoStatus = "已更新催眠設定";
 } else if (command == "hypno_action") {
  const auto actStr = payload.value("action", std::string("focus_app"));
  const auto wp = static_cast<HypnoEndfield::WeakPoint>(std::clamp(payload.value("touched_part", static_cast<int>(hypnoSession.weakPoint)), 0, 4));
  const float intensity = std::clamp(payload.value("intensity", 1.0f), 0.1f, 3.0f);
  HypnoEndfield::Action act = HypnoEndfield::Action::FocusApp;
  std::string label = "催眠導入";
  if (actStr == "whisper") { act = HypnoEndfield::Action::Whisper; label = "低聲耳語誘導"; }
  else if (actStr == "massage") { act = HypnoEndfield::Action::Massage; label = "按摩放鬆"; }
  else if (actStr == "command") { act = HypnoEndfield::Action::Command; label = "服從指令"; }
  else if (actStr == "intimate") { act = HypnoEndfield::Action::Intimate; label = "親密推進"; }
  else if (actStr == "snap_release") { act = HypnoEndfield::Action::SnapRelease; label = "響指喚醒"; }
  const auto before = hypnoSession.CurrentStage();
  hypnoSession.ApplyAction(act, wp, intensity);
  const auto after = hypnoSession.CurrentStage();
  SyncHypnoExpression(true);
  if (act == HypnoEndfield::Action::SnapRelease) {
   ResetExpressionSettings();
   hypnoExpressionLinked = false;
   hypnoStatus = "已響指喚醒，狀態與表情已重設";
  } else {
   hypnoStatus = label + " → 階段「" + std::string(HypnoEndfield::StageNameZh(after)) + "」（深度 " +
                 std::to_string(int(std::round(hypnoSession.depth))) + "%）";
   if (after != before) {
    hypnoActivePhase = std::string(HypnoEndfield::RecommendedPhase(after));
   }
  }
 } else if (command == "hypno_play_position") {
  const auto key = payload.value("key", hypnoActivePosition);
  const auto ph = payload.value("phase", hypnoActivePhase);
  ok = PlayHypnoPosition(key, ph);
 }
 auto body = Presets::Json{
  {"hypnosis", HypnoJson()},
  {"expression", ExpressionJson()},
  {"status", ok ? "completed" : "failed"},
  {"detail", hypnoStatus}
 }.dump();
 host->reply(host->context, request, ok ? BE_Result_Ok : BE_Result_InvalidArgument, body.c_str());
 return true;
}
