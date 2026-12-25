// Desktop First-Person Camera (no OpenXR headset required).
// Runs entirely in the existing gameplay TailLateTick + CinemachineBrain.PushStateToUnityCamera hooks.
 struct FirstPersonState {
 bool enabled = false;
 bool autoHideHead = true;
 bool hypnoHideGameUi = true;
 bool orbitAutoEnable = true;
 bool orbitEnabled = false;
 float orbitBaseYaw = 0.f;
 float orbitYaw = 0.f, orbitYawGoal = 0.f;
 float orbitPitch = 8.f, orbitPitchGoal = 8.f;
 float orbitDist = 1.65f, orbitDistGoal = 1.65f;
 float orbitPanX = 0.f, orbitPanXGoal = 0.f;
 float orbitPanY = 0.f, orbitPanYGoal = 0.f;
 void* orbitModelGo = nullptr;

 float eyeForwardCm = 0.f;
 float eyeUpCm = 0.f;
 float fovDeg = 68.f;
 float fovGoal = 68.f;
 int lookMode = 0; // 0=eyes_forward (exact Bip001_Head gaze + local drag offset), 1=partner_face, 2=free_world_look
 int lastLookMode = -1;
 std::string lastPositionKey;
 float lookYawOffset = 0.f;
 float lookPitchOffset = 0.f;
 float fpYaw = 0.f, fpYawGoal = 0.f;
 float fpPitch = 0.f, fpPitchGoal = 0.f;
 bool fpLookValid = false;
 bool reaimRequested = false;
 float smoothedYaw = 0.f;
 float smoothedPitch = 0.f;
 bool smoothedValid = false;
 PoseMath::Vector3 smoothedPos{};
 bool smoothedPosValid = false;
 PoseMath::Quaternion smoothedRot{};
 bool smoothedRotValid = false;
 bool prevF6 = false;

 bool fpHidHead = false;
 int savedControlledVisMode = 0;

 std::unique_ptr<Pins> pins;
 void* camera = nullptr;
 void* camTransform = nullptr;
 void* mainGo = nullptr;
 void* mainRoot = nullptr;
 void* mainHead = nullptr;
 void* mainSpine2 = nullptr;
 void* mainUpperArm[2]{nullptr, nullptr};

 std::unique_ptr<Pins> partnerPins;
 void* partnerGo = nullptr;
 void* partnerHead = nullptr;
 void* partnerSpine2 = nullptr;
 void* partnerPelvis = nullptr;

 PoseMath::Vector3 savedPosition{};
 PoseMath::Quaternion savedRotation{};
 float savedFov = 60.f;
 float savedNearClip = 0.1f;
 bool fovSaved = false;
 bool nearSaved = false;
 bool wrote = false;
 PoseMath::Vector3 writtenPosition{};
 PoseMath::Quaternion writtenRotation{};
 float writtenFov = -1.f;
 float writtenNearClip = -1.f;

 std::string status = "第一人稱已關閉 (F6)";
} firstPerson;

bool BundledLiveMesh();
void SetControlledVisibilityMode(int newMode);
void StopFreeCamera(const char* status);
void StopOrbitCamera();
void* GetNpcBodyGoPtr();
bool TryGetNpcBodyFkWorldPivot(std::string_view focus, PoseMath::Vector3& outPos);

namespace FirstPersonMath {
inline float WrapDeg(float deg) {
 return std::remainder(deg, 360.f);
}
inline bool DirToYawPitch(const PoseMath::Vector3& dir, float& outYaw, float& outPitch) {
 if (!PoseMath::Finite(dir)) return false;
 const float lenSq = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
 if (lenSq < 1e-6f) return false;
 const float horiz = std::hypot(dir.x, dir.z);
 constexpr float kRadToDeg = 57.29577951f;
 outYaw = std::atan2(dir.x, dir.z) * kRadToDeg;
 outPitch = -std::atan2(dir.y, std::max(horiz, 1e-4f)) * kRadToDeg;
 return std::isfinite(outYaw) && std::isfinite(outPitch);
}
inline float SmoothAngle(float current, float target, float dt, float rate = 12.f) {
 if (!std::isfinite(dt) || dt <= 0.f) return target;
 const float delta = WrapDeg(target - current);
 return WrapDeg(current + delta * (1.f - std::exp(-rate * std::min(dt, 0.05f))));
}
} // namespace FirstPersonMath

void ClearFirstPersonBoneCache() {
 firstPerson.partnerPins.reset();
 firstPerson.partnerGo = nullptr;
 firstPerson.partnerHead = firstPerson.partnerSpine2 = firstPerson.partnerPelvis = nullptr;
 firstPerson.pins.reset();
 firstPerson.camera = firstPerson.camTransform = nullptr;
 firstPerson.mainGo = firstPerson.mainRoot = firstPerson.mainHead = firstPerson.mainSpine2 = nullptr;
 firstPerson.mainUpperArm[0] = firstPerson.mainUpperArm[1] = nullptr;
}

bool EnsureFirstPersonMainBones() {
 void* main = Call(Main);
 void* model = main ? Call(Model, main) : nullptr;
 void* go = model ? Call(ModelGo, model) : nullptr;
 if (!Living(go)) return false;
 if (go == firstPerson.mainGo && Living(firstPerson.mainHead) && Living(firstPerson.mainRoot)) {
  return true;
 }
 void* cam = firstPerson.camera;
 void* camTr = firstPerson.camTransform;
 void* root = Call(GoTransform, go);
 if (!Living(root)) return false;
 auto pins = std::make_unique<Pins>();
 void* pCam = cam ? pins->Keep(cam) : nullptr;
 void* pCamTr = camTr ? pins->Keep(camTr) : nullptr;
 void* pGo = pins->Keep(go);
 void* pRoot = pins->Keep(root);
 auto find = [&](const char* name) -> void* {
  int budget = 4096;
  void* node = BreastFind(pRoot, name, *pins, budget);
  return Living(node) ? node : nullptr;
 };
 void* head = find("Bip001_Head");
 if (!head) return false;
 void* spine2 = find("Bip001_Spine2");
 void* armL = find("Bip001_L_UpperArm");
 void* armR = find("Bip001_R_UpperArm");
 firstPerson.pins = std::move(pins);
 firstPerson.camera = pCam;
 firstPerson.camTransform = pCamTr;
 firstPerson.mainGo = pGo;
 firstPerson.mainRoot = pRoot;
 firstPerson.mainHead = head;
 firstPerson.mainSpine2 = spine2;
 firstPerson.mainUpperArm[0] = armL;
 firstPerson.mainUpperArm[1] = armR;
 return true;
}

void EnsureFirstPersonPartnerBones() {
 void* candidateGo = nullptr;
 if (hypnoNpcHActiveFlag && Living(GetNpcBodyGoPtr())) {
  candidateGo = GetNpcBodyGoPtr();
 } else if (pose.pins && Living(pose.targetModel)) {
  candidateGo = pose.targetModel;
 } else if (!hypnoLockedKey.empty() && hypnoLockedGo && Living(hypnoLockedGo)) {
  candidateGo = hypnoLockedGo;
 } else {
  Pins scanPins;
  EachPartner(scanPins, [&](void*, void* go, int) {
   if (candidateGo || !Living(go)) return;
   const auto id = Presets::Identity(ObjectName(go));
   if (!selectedIdentity.empty() && id != selectedIdentity) return;
   candidateGo = go;
  });
  if (!candidateGo) {
   EachPartner(scanPins, [&](void*, void* go, int) {
    if (!candidateGo && Living(go)) candidateGo = go;
   });
  }
 }
 if (!Living(candidateGo)) {
  firstPerson.partnerPins.reset();
  firstPerson.partnerGo = nullptr;
  firstPerson.partnerHead = firstPerson.partnerSpine2 = firstPerson.partnerPelvis = nullptr;
  return;
 }
 if (candidateGo == firstPerson.partnerGo && Living(firstPerson.partnerHead)) return;
 void* root = Call(GoTransform, candidateGo);
 if (!Living(root)) return;
 auto pins = std::make_unique<Pins>();
 void* pGo = pins->Keep(candidateGo);
 void* pRoot = pins->Keep(root);
 auto find = [&](const char* name) -> void* {
  int budget = 4096;
  void* node = BreastFind(pRoot, name, *pins, budget);
  return Living(node) ? node : nullptr;
 };
 void* pHead = find("Bip001_Head");
 void* pSpine2 = find("Bip001_Spine2");
 void* pPelvis = find("Bip001_Pelvis");
 firstPerson.partnerPins = std::move(pins);
 firstPerson.partnerGo = pGo;
 firstPerson.partnerHead = pHead;
 firstPerson.partnerSpine2 = pSpine2;
 firstPerson.partnerPelvis = pPelvis;
}

void RestoreFirstPersonCamera(bool keepHeadChoice = false) {
 FreeCameraInput::fpActive = false;
 if (firstPerson.wrote && Living(firstPerson.camTransform)) {
  WriteValue(SetPosition, firstPerson.camTransform, firstPerson.savedPosition);
  WriteValue(SetWorldRotation, firstPerson.camTransform, firstPerson.savedRotation);
 }
 if (Living(firstPerson.camera)) {
  if (firstPerson.fovSaved) WriteValue(CameraSetFov, firstPerson.camera, firstPerson.savedFov);
  if (firstPerson.nearSaved) WriteValue(CameraSetNearClip, firstPerson.camera, firstPerson.savedNearClip);
 }
 firstPerson.enabled = false;
 firstPerson.orbitEnabled = false;
 firstPerson.orbitModelGo = nullptr;
 firstPerson.wrote = false;
 firstPerson.fovSaved = false;
 firstPerson.nearSaved = false;
 firstPerson.writtenFov = -1.f;
 firstPerson.writtenNearClip = -1.f;
 firstPerson.smoothedValid = false;
 firstPerson.smoothedPosValid = false;
 firstPerson.smoothedRotValid = false;
 firstPerson.fpLookValid = false;
 firstPerson.reaimRequested = false;
 FreeCameraInput::orbitActive = false;
 ClearFirstPersonBoneCache();
 if (!keepHeadChoice && firstPerson.fpHidHead) {
  firstPerson.fpHidHead = false;
  if (controlledVis.mode == 1 || controlledVis.mode == 2 || controlledVis.mode == 3) {
   SetControlledVisibilityMode(firstPerson.savedControlledVisMode);
  }
 }
}

void StopFirstPersonCamera(const char* status = "第一人稱已關閉 (F6)") {
 if (!firstPerson.enabled) return;
 RestoreFirstPersonCamera(false);
 firstPerson.status = status;
 Log("[FirstPerson] Stopped: " + std::string(status));
}

bool BeginFirstPersonCamera() {
 if (!hook) {
  firstPerson.status = "請先連接遊戲入口";
  return false;
 }
 if (vrState.active) {
  firstPerson.status = "VR 串流進行中，請先關閉 VR";
  return false;
 }
 if (!InstallCameraOutput()) {
  firstPerson.status = "相機輸出掛鉤未接通，無法啟用第一人稱";
  return false;
 }
 if (freeCamera.enabled) {
  StopFreeCamera("已切換至第一人稱視角");
 }
 StopOrbitCamera();
 void* cam = Call(CameraMain);
 void* camTr = cam ? Call(ComponentTransform, cam) : nullptr;
 PoseMath::Vector3 pos{};
 PoseMath::Quaternion rot{};
 if (!Living(cam) || !Living(camTr) || !Value(Position, camTr, pos) ||
     !Value(WorldRotation, camTr, rot) || !PoseMath::Normalize(rot)) {
  firstPerson.status = "找不到遊戲主相機";
  return false;
 }
 ClearFirstPersonBoneCache();
 firstPerson.pins = std::make_unique<Pins>();
 firstPerson.camera = firstPerson.pins->Keep(cam);
 firstPerson.camTransform = firstPerson.pins->Keep(camTr);
 if (!EnsureFirstPersonMainBones()) {
  ClearFirstPersonBoneCache();
  firstPerson.status = "找不到主控角色頭部骨骼 (Bip001_Head)";
  return false;
 }
 firstPerson.savedPosition = pos;
 firstPerson.savedRotation = rot;
 firstPerson.fovSaved = Value(CameraGetFov, firstPerson.camera, firstPerson.savedFov);
 firstPerson.nearSaved = Value(CameraNearClip, firstPerson.camera, firstPerson.savedNearClip);
 firstPerson.writtenFov = -1.f;
 firstPerson.writtenNearClip = -1.f;
 firstPerson.wrote = false;
 firstPerson.smoothedValid = false;
 firstPerson.smoothedPosValid = false;
 firstPerson.smoothedRotValid = false;
 firstPerson.fpLookValid = false;
 firstPerson.reaimRequested = true;
 firstPerson.lastLookMode = firstPerson.lookMode;
 firstPerson.lastPositionKey = hypnoActivePosition;
 firstPerson.fovGoal = std::clamp(firstPerson.fovDeg, 40.f, 100.f);
 firstPerson.lookYawOffset = 0.f;
 firstPerson.lookPitchOffset = 0.f;
 firstPerson.enabled = true;
 FreeCameraInput::ClearMotion();
 FreeCameraInput::fpActive = true;

 if (firstPerson.autoHideHead && controlledVis.mode == 0) {
  firstPerson.savedControlledVisMode = controlledVis.mode;
  firstPerson.fpHidHead = true;
  // Standard Unity/Koikatsu/VaM H-scene POV fix: hide male head, neck, shoulders, back, and torso
  // so Ryu's back never blocks the camera. Use Penis-Only (mode 2) when EFMI Ryu/dih mesh is present;
  // otherwise fall back to full male hide (mode 3).
  if (efmiScan.folder.empty()) EnsureAttachmentCatalog();
  const auto att = FindAttachmentMesh(efmiScan);
  const int povVisMode = (att.mesh && att.mod) ? 2 : 3;
  SetControlledVisibilityMode(povVisMode);
  Log("[FirstPerson] AutoVisMode=" + std::to_string(povVisMode) +
      " (hasRyu=" + std::to_string(int(att.ryu)) + ")");
 } else {
  firstPerson.fpHidHead = false;
 }
 firstPerson.status = "第一人稱已開啟 · 罪袋眼睛視角 · 左/右拖微調 · F6 關閉";
 Log("[FirstPerson] Enabled (autoHideHead=" + std::to_string(firstPerson.autoHideHead) +
     ", visMode=" + std::to_string(controlledVis.mode) +
     ", lookMode=" + std::to_string(firstPerson.lookMode) + ")");
 return true;
}

bool TryGetActivePartnerWorldPivot(std::string_view focus, PoseMath::Vector3& outPos) {
 // 1. Live FK world bone position for CPU-animated street/Valley IV NPCs!
 if (TryGetNpcBodyFkWorldPivot(focus, outPos)) return true;
 // 2. Native operator skeleton bones
 EnsureFirstPersonPartnerBones();
 if (focus == "mouth" && Living(firstPerson.partnerHead)) {
  return Value(Position, firstPerson.partnerHead, outPos) && PoseMath::Finite(outPos);
 }
 if (focus == "chest" && Living(firstPerson.partnerSpine2)) {
  return Value(Position, firstPerson.partnerSpine2, outPos) && PoseMath::Finite(outPos);
 }
 if (Living(firstPerson.partnerPelvis) && Living(firstPerson.partnerSpine2)) {
  PoseMath::Vector3 p0{}, p1{};
  if (Value(Position, firstPerson.partnerPelvis, p0) && Value(Position, firstPerson.partnerSpine2, p1)) {
   outPos = {(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f + 0.08f, (p0.z + p1.z) * 0.5f};
   return PoseMath::Finite(outPos);
  }
 }
 if (Living(firstPerson.partnerSpine2)) {
  return Value(Position, firstPerson.partnerSpine2, outPos) && PoseMath::Finite(outPos);
 }
 if (Living(firstPerson.partnerHead)) {
  return Value(Position, firstPerson.partnerHead, outPos) && PoseMath::Finite(outPos);
 }
 return false;
}

std::string_view ActivePositionAttachFocus() {
 for (const auto& p : HypnoEndfield::kPositions) {
  if (p.key == hypnoActivePosition) return p.attachTarget;
 }
 return {};
}

bool ComputeFirstPersonPose(float dt, PoseMath::Vector3& outPos, PoseMath::Quaternion& outRot) {
 if (!Living(firstPerson.mainHead) || !Living(firstPerson.mainRoot)) return false;
 PoseMath::Vector3 headPos{};
 PoseMath::Quaternion headWorldRot{};
 if (!Value(Position, firstPerson.mainHead, headPos) || !PoseMath::Finite(headPos)) return false;

 // Exact verified Endfield/Biped head-to-camera basis quaternion:
 //   Bip001_Head bind model rot = (0.5, -0.5, -0.5, 0.5)
 //   Local +Y -> world +Z (forward out of eyes)
 //   Local -X -> world +Y (up toward forehead)
 //   Local -Z -> world +X (right ear)
 // So headCamRot = headWorldRot * (-0.5, 0.5, 0.5, 0.5) faces straight out of Ryu's eyes.
 constexpr PoseMath::Quaternion kHeadToCam{-0.5f, 0.5f, 0.5f, 0.5f};
 PoseMath::Quaternion headCamRot{};
 bool hasHeadRot = false;
 if (Value(WorldRotation, firstPerson.mainHead, headWorldRot) && PoseMath::Normalize(headWorldRot)) {
  headCamRot = PoseMath::Multiply(headWorldRot, kHeadToCam);
  hasHeadRot = PoseMath::Normalize(headCamRot);
 }
 if (!hasHeadRot) {
  PoseMath::Vector3 chestPos{}, shL{}, shR{};
  if (Living(firstPerson.mainSpine2) && Living(firstPerson.mainUpperArm[0]) && Living(firstPerson.mainUpperArm[1]) &&
      Value(Position, firstPerson.mainSpine2, chestPos) &&
      Value(Position, firstPerson.mainUpperArm[0], shL) &&
      Value(Position, firstPerson.mainUpperArm[1], shR)) {
   hasHeadRot = BreastPhysics::ChestFrame(chestPos, headPos, shL, shR, headCamRot);
  }
  if (!hasHeadRot && (!Value(WorldRotation, firstPerson.mainRoot, headCamRot) || !PoseMath::Normalize(headCamRot))) {
   return false;
  }
 }

 // Place camera right between Ryu's eyes (slightly up & forward from Bip001_Head neck pivot).
 const PoseMath::Vector3 eyeLocal{0.f, 0.09f + firstPerson.eyeUpCm * 0.01f, 0.10f + firstPerson.eyeForwardCm * 0.01f};
 const auto eyeOff = PoseMath::Rotate(headCamRot, eyeLocal);
 const PoseMath::Vector3 rawPos{headPos.x + eyeOff.x, headPos.y + eyeOff.y, headPos.z + eyeOff.z};

 const float safeDt = (std::isfinite(dt) && dt > 0.f) ? std::min(dt, 0.05f) : 0.f;
 if (!firstPerson.smoothedPosValid || safeDt <= 0.f) {
  firstPerson.smoothedPos = rawPos;
  firstPerson.smoothedPosValid = true;
 } else {
  const float a = 1.f - std::exp(-20.f * safeDt);
  firstPerson.smoothedPos.x += (rawPos.x - firstPerson.smoothedPos.x) * a;
  firstPerson.smoothedPos.y += (rawPos.y - firstPerson.smoothedPos.y) * a;
  firstPerson.smoothedPos.z += (rawPos.z - firstPerson.smoothedPos.z) * a;
 }
 outPos = firstPerson.smoothedPos;

 if (firstPerson.lookMode != firstPerson.lastLookMode) {
  firstPerson.lastLookMode = firstPerson.lookMode;
  firstPerson.reaimRequested = true;
  firstPerson.smoothedRotValid = false;
 }
 if (hypnoActivePosition != firstPerson.lastPositionKey) {
  firstPerson.lastPositionKey = hypnoActivePosition;
  firstPerson.lookYawOffset = 0.f;
  firstPerson.lookPitchOffset = 0.f;
  firstPerson.reaimRequested = true;
 }

 const bool inHScene = (pose.pins && pose.mode == Mode::Custom) || hypnoNpcHActiveFlag;
 const std::string_view attachFocus = ActivePositionAttachFocus();
 PoseMath::Vector3 partnerAimPos{};
 const bool havePartnerAim = (inHScene || firstPerson.lookMode == 1) &&
                             TryGetActivePartnerWorldPivot(
                              (firstPerson.lookMode == 1 && !inHScene) ? std::string_view("mouth") : attachFocus,
                              partnerAimPos);
 bool aimLoggedNow = false;

 PoseMath::Quaternion targetRot = headCamRot;
 if (firstPerson.lookMode == 0) {
  // During H-scenes, frame the active partner contact/face right from Ryu's eyes (fixes looking over kneeling NPC in fella!).
  // Outside H-scenes, look straight forward along Ryu's Bip001_Head gaze.
  if (safeDt > 0.f) {
   const float offA = 1.f - std::exp(-18.f * safeDt);
   firstPerson.fpYaw += (firstPerson.lookYawOffset - firstPerson.fpYaw) * offA;
   firstPerson.fpPitch += (firstPerson.lookPitchOffset - firstPerson.fpPitch) * offA;
  } else {
   firstPerson.fpYaw = firstPerson.lookYawOffset;
   firstPerson.fpPitch = firstPerson.lookPitchOffset;
  }
  float aimYaw = 0.f, aimPitch = 0.f;
  if (inHScene && havePartnerAim &&
      FirstPersonMath::DirToYawPitch({partnerAimPos.x - outPos.x, partnerAimPos.y - outPos.y, partnerAimPos.z - outPos.z}, aimYaw, aimPitch)) {
   // Blend toward exact partner line-of-sight with full downward pitch range (-82 deg) for oral/paizuri/missionary!
   targetRot = PoseMath::YawPitch(
    FirstPersonMath::WrapDeg(aimYaw + firstPerson.fpYaw),
    std::clamp(aimPitch + firstPerson.fpPitch, -82.f, 75.f));
   aimLoggedNow = true;
  } else {
   targetRot = PoseMath::Multiply(headCamRot, PoseMath::YawPitch(firstPerson.fpYaw, firstPerson.fpPitch));
  }
 } else if (firstPerson.lookMode == 1) {
  // Stare from Ryu's eyes directly toward active partner's live face/contact pivot.
  float aimYaw = 0.f, aimPitch = 0.f;
  if (havePartnerAim &&
      FirstPersonMath::DirToYawPitch({partnerAimPos.x - outPos.x, partnerAimPos.y - outPos.y, partnerAimPos.z - outPos.z}, aimYaw, aimPitch)) {
   targetRot = PoseMath::YawPitch(
    FirstPersonMath::WrapDeg(aimYaw + firstPerson.lookYawOffset),
    std::clamp(aimPitch + firstPerson.lookPitchOffset, -85.f, 85.f));
   aimLoggedNow = true;
  }
 } else {
  // Optional: world-space free look anchored at Ryu's eyes (initial direction = partner pivot in H-scene, or eyes forward).
  if (!firstPerson.fpLookValid || firstPerson.reaimRequested) {
   float yaw = 0.f, pitch = 0.f;
   bool gotDir = false;
   if (inHScene && havePartnerAim) {
    gotDir = FirstPersonMath::DirToYawPitch({partnerAimPos.x - outPos.x, partnerAimPos.y - outPos.y, partnerAimPos.z - outPos.z}, yaw, pitch);
   }
   if (!gotDir) {
    const auto fwd = PoseMath::Rotate(headCamRot, {0.f, 0.f, 1.f});
    gotDir = FirstPersonMath::DirToYawPitch(fwd, yaw, pitch);
   }
   if (gotDir) {
    firstPerson.fpYawGoal = yaw;
    firstPerson.fpPitchGoal = std::clamp(pitch, -82.f, 80.f);
    if (!firstPerson.fpLookValid) {
     firstPerson.fpYaw = firstPerson.fpYawGoal;
     firstPerson.fpPitch = firstPerson.fpPitchGoal;
     firstPerson.fpLookValid = true;
    }
   }
   firstPerson.reaimRequested = false;
  }
  if (safeDt > 0.f) {
   firstPerson.fpYaw = FirstPersonMath::SmoothAngle(firstPerson.fpYaw, firstPerson.fpYawGoal, safeDt, 18.f);
   firstPerson.fpPitch += (firstPerson.fpPitchGoal - firstPerson.fpPitch) * (1.f - std::exp(-18.f * safeDt));
  }
  targetRot = PoseMath::YawPitch(FirstPersonMath::WrapDeg(firstPerson.fpYaw), std::clamp(firstPerson.fpPitch, -85.f, 85.f));
 }

 if (!PoseMath::Normalize(targetRot)) return false;
 if (!firstPerson.smoothedRotValid || safeDt <= 0.f) {
  firstPerson.smoothedRot = targetRot;
  firstPerson.smoothedRotValid = true;
 } else {
  const float rA = 1.f - std::exp(-20.f * safeDt);
  firstPerson.smoothedRot = PoseMath::Nlerp(firstPerson.smoothedRot, targetRot, rA);
 }
 outRot = firstPerson.smoothedRot;

 if (firstPerson.reaimRequested) {
  firstPerson.reaimRequested = false;
  const auto fwd = PoseMath::Rotate(outRot, {0.f, 0.f, 1.f});
  const auto up = PoseMath::Rotate(outRot, {0.f, 1.f, 0.f});
  char dbg[320]{};
  std::snprintf(dbg, sizeof(dbg),
   "[FirstPerson] EyePose pos=%s mode=%d aimOk=%d head=(%.2f,%.2f,%.2f) eye=(%.2f,%.2f,%.2f) aim=(%.2f,%.2f,%.2f) fwd=(%.2f,%.2f,%.2f)",
   hypnoActivePosition.c_str(), firstPerson.lookMode, int(aimLoggedNow),
   headPos.x, headPos.y, headPos.z, outPos.x, outPos.y, outPos.z,
   partnerAimPos.x, partnerAimPos.y, partnerAimPos.z, fwd.x, fwd.y, fwd.z);
  Log(dbg);
 }
 return PoseMath::Normalize(outRot);
}

void ResetHypnoOrbitView(bool instant = false) {
 firstPerson.orbitYawGoal = 0.f;
 firstPerson.orbitPitchGoal = 8.f;
 firstPerson.orbitDistGoal = 1.65f;
 firstPerson.orbitPanXGoal = 0.f;
 firstPerson.orbitPanYGoal = 0.f;
 if (instant) {
  firstPerson.orbitYaw = 0.f;
  firstPerson.orbitPitch = 8.f;
  firstPerson.orbitDist = 1.65f;
  firstPerson.orbitPanX = 0.f;
  firstPerson.orbitPanY = 0.f;
 }
}

bool ComputeOrbitPose(float dt, PoseMath::Vector3& outPos, PoseMath::Quaternion& outRot) {
 PoseMath::Vector3 pivot{};
 if (!TryGetActivePartnerWorldPivot(ActivePositionAttachFocus(), pivot)) return false;

 if (dt > 0.f) {
  const float alpha = 1.f - std::exp(-14.f * std::min(dt, 0.05f));
  firstPerson.orbitYaw = FirstPersonMath::SmoothAngle(firstPerson.orbitYaw, firstPerson.orbitYawGoal, dt, 14.f);
  firstPerson.orbitPitch += (firstPerson.orbitPitchGoal - firstPerson.orbitPitch) * alpha;
  firstPerson.orbitDist += (firstPerson.orbitDistGoal - firstPerson.orbitDist) * alpha;
  firstPerson.orbitPanX += (firstPerson.orbitPanXGoal - firstPerson.orbitPanX) * alpha;
  firstPerson.orbitPanY += (firstPerson.orbitPanYGoal - firstPerson.orbitPanY) * alpha;
 }

 const float camYaw = FirstPersonMath::WrapDeg(firstPerson.orbitBaseYaw + firstPerson.orbitYaw);
 const float camPitch = std::clamp(firstPerson.orbitPitch, -45.f, 75.f);
 outRot = PoseMath::YawPitch(camYaw, camPitch);
 if (!PoseMath::Normalize(outRot)) return false;

 const auto right = PoseMath::Rotate(outRot, {1.f, 0.f, 0.f});
 const auto up = PoseMath::Rotate(outRot, {0.f, 1.f, 0.f});
 const auto fwd = PoseMath::Rotate(outRot, {0.f, 0.f, 1.f});
 const PoseMath::Vector3 panPivot{
  pivot.x + right.x * firstPerson.orbitPanX + up.x * firstPerson.orbitPanY,
  pivot.y + right.y * firstPerson.orbitPanX + up.y * firstPerson.orbitPanY,
  pivot.z + right.z * firstPerson.orbitPanX + up.z * firstPerson.orbitPanY,
 };
 const float dist = std::clamp(firstPerson.orbitDist, 0.45f, 3.50f);
 outPos = {panPivot.x - fwd.x * dist, panPivot.y - fwd.y * dist, panPivot.z - fwd.z * dist};
 return PoseMath::Finite(outPos);
}

void ApplyFirstPersonCameraView(float dt) {
 if (!firstPerson.enabled && !firstPerson.orbitEnabled) return;
 if (!Living(firstPerson.camera) || !Living(firstPerson.camTransform)) return;
 if (Call(CameraMain) != firstPerson.camera) return;

 // Track game camera updates so disabling restores the live gameplay view.
 PoseMath::Vector3 obsPos{};
 PoseMath::Quaternion obsRot{};
 if (Value(Position, firstPerson.camTransform, obsPos) && Value(WorldRotation, firstPerson.camTransform, obsRot) &&
     PoseMath::Finite(obsPos) && PoseMath::Normalize(obsRot)) {
  if (!firstPerson.wrote || !PoseMath::SamePosition(obsPos, firstPerson.writtenPosition)) firstPerson.savedPosition = obsPos;
  if (!firstPerson.wrote || !PoseMath::SameRotation(obsRot, firstPerson.writtenRotation)) firstPerson.savedRotation = obsRot;
 }

 // When CinemachineBrain.PushStateToUnityCamera invokes us with dt <= 0, simply re-apply
 // the already-computed smoothed pose so smoothing is NEVER snapped back to raw every frame!
 PoseMath::Vector3 pos{};
 PoseMath::Quaternion rot{};
 if (dt <= 0.f && firstPerson.wrote) {
  pos = firstPerson.writtenPosition;
  rot = firstPerson.writtenRotation;
 } else {
  const bool ok = firstPerson.enabled ? ComputeFirstPersonPose(dt, pos, rot) : ComputeOrbitPose(dt, pos, rot);
  if (!ok) return;
 }

 if (WriteValue(SetPosition, firstPerson.camTransform, pos) && WriteValue(SetWorldRotation, firstPerson.camTransform, rot)) {
  firstPerson.wrote = true;
  firstPerson.writtenPosition = pos;
  firstPerson.writtenRotation = rot;
 }
 const float targetFov = firstPerson.enabled ? [&]() {
  const float goal = std::clamp(firstPerson.fovGoal, 40.f, 100.f);
  if (dt > 0.f) {
   firstPerson.fovDeg += (goal - firstPerson.fovDeg) * (1.f - std::exp(-14.f * std::min(dt, 0.05f)));
  }
  return std::clamp(firstPerson.fovDeg, 40.f, 100.f);
 }() : 52.f;
 if (std::abs(firstPerson.writtenFov - targetFov) > 0.1f) {
  if (WriteValue(CameraSetFov, firstPerson.camera, targetFov)) firstPerson.writtenFov = targetFov;
 }
 constexpr float kNear = 0.03f;
 if (std::abs(firstPerson.writtenNearClip - kNear) > 0.001f) {
  if (WriteValue(CameraSetNearClip, firstPerson.camera, kNear)) firstPerson.writtenNearClip = kNear;
 }
}

bool ShouldHideHypnoGameUi() {
 if (!firstPerson.hypnoHideGameUi || freeCamera.enabled || vrState.active) return false;
 if (!Call(Main)) return false;
 if (InteractionPanel::IsHypnoGameUi()) return true;
 if (firstPerson.enabled) return true;
 if (pose.pins && pose.mode == Mode::Custom) return true;
 return false;
}

void StopOrbitCamera() {
 if (!firstPerson.orbitEnabled) return;
 FreeCameraInput::orbitActive = false;
 if (!firstPerson.enabled) {
  if (firstPerson.wrote && Living(firstPerson.camTransform)) {
   WriteValue(SetPosition, firstPerson.camTransform, firstPerson.savedPosition);
   WriteValue(SetWorldRotation, firstPerson.camTransform, firstPerson.savedRotation);
  }
  if (Living(firstPerson.camera)) {
   if (firstPerson.fovSaved) WriteValue(CameraSetFov, firstPerson.camera, firstPerson.savedFov);
   if (firstPerson.nearSaved) WriteValue(CameraSetNearClip, firstPerson.camera, firstPerson.savedNearClip);
  }
  firstPerson.wrote = false;
  firstPerson.fovSaved = false;
  firstPerson.nearSaved = false;
  firstPerson.writtenFov = -1.f;
  firstPerson.writtenNearClip = -1.f;
  ClearFirstPersonBoneCache();
 }
 firstPerson.orbitEnabled = false;
 firstPerson.orbitModelGo = nullptr;
}

bool EnsureOrbitCamera() {
 if (!hook || vrState.active || freeCamera.enabled || firstPerson.enabled) return false;
 if (!InstallCameraOutput()) return false;
 void* cam = Call(CameraMain);
 void* camTr = cam ? Call(ComponentTransform, cam) : nullptr;
 if (!Living(cam) || !Living(camTr)) return false;

 EnsureFirstPersonPartnerBones();
 if (!Living(firstPerson.partnerGo)) return false;

 if (!firstPerson.orbitEnabled || firstPerson.camera != cam || firstPerson.orbitModelGo != firstPerson.partnerGo) {
  if (!firstPerson.orbitEnabled) {
   firstPerson.pins = std::make_unique<Pins>();
   firstPerson.camera = firstPerson.pins->Keep(cam);
   firstPerson.camTransform = firstPerson.pins->Keep(camTr);
   Value(Position, firstPerson.camTransform, firstPerson.savedPosition);
   Value(WorldRotation, firstPerson.camTransform, firstPerson.savedRotation);
   firstPerson.fovSaved = Value(CameraGetFov, firstPerson.camera, firstPerson.savedFov);
   firstPerson.nearSaved = Value(CameraNearClip, firstPerson.camera, firstPerson.savedNearClip);
   firstPerson.writtenFov = -1.f;
   firstPerson.writtenNearClip = -1.f;
   firstPerson.wrote = false;
  }
  firstPerson.orbitModelGo = firstPerson.partnerGo;
  // Default front-facing framing like HypnoWorker H-scene (facing the partner!)
  void* rootTr = Call(GoTransform, firstPerson.partnerGo);
  PoseMath::Quaternion pRot{};
  if (Living(rootTr) && Value(WorldRotation, rootTr, pRot) && PoseMath::Normalize(pRot)) {
   const auto fwd = PoseMath::Rotate(pRot, {0.f, 0.f, 1.f});
   firstPerson.orbitBaseYaw = FirstPersonMath::WrapDeg(std::atan2(fwd.x, fwd.z) * 57.29577951f + 180.f);
  }
  ResetHypnoOrbitView(true);
  FreeCameraInput::ClearMotion();
  firstPerson.orbitEnabled = true;
 }
 FreeCameraInput::orbitActive = true;
 return true;
}

void PumpFirstPersonCamera(float dt) {
 const bool focused = GameFocused();
 const bool f6 = (GetAsyncKeyState(VK_F6) & 0x8000) != 0;
 if (focused && !InteractionPanel::Editing() && f6 && !firstPerson.prevF6) {
  if (firstPerson.enabled) StopFirstPersonCamera();
  else BeginFirstPersonCamera();
 }
 firstPerson.prevF6 = f6;

 const bool inHSceneNow = (pose.pins && pose.mode == Mode::Custom) || hypnoNpcHActiveFlag;
 FreeCameraInput::hSceneActive = inHSceneNow;
 FreeCameraInput::phoneModeActive = InteractionPanel::Editing() && InteractionPanel::IsHypnoGameUi() && !inHSceneNow;

 // Auto-manage HypnoWorker-style third-person orbit camera during active H-scenes (both operator AND NPC!).
 const bool wantOrbit = firstPerson.orbitAutoEnable && inHSceneNow &&
                        !firstPerson.enabled && !freeCamera.enabled && !vrState.active;
 if (wantOrbit) EnsureOrbitCamera();
 else StopOrbitCamera();

 if (!firstPerson.enabled && !firstPerson.orbitEnabled) return;
 if (vrState.active) {
  if (firstPerson.enabled) StopFirstPersonCamera("已切換至 VR 模式");
  else StopOrbitCamera();
  return;
 }
 if (!Living(firstPerson.camera) || !Living(firstPerson.camTransform) || Call(CameraMain) != firstPerson.camera) {
  if (firstPerson.enabled) StopFirstPersonCamera("場景相機已變更，第一人稱已關閉");
  else StopOrbitCamera();
  return;
 }
 if (firstPerson.enabled && !EnsureFirstPersonMainBones()) {
  StopFirstPersonCamera("主控角色已變更，第一人稱已關閉");
  return;
 }

 const int odx = FreeCameraInput::orbitDx.exchange(0);
 const int ody = FreeCameraInput::orbitDy.exchange(0);
 const int wheel = FreeCameraInput::orbitWheel.exchange(0);
 const int rdx = FreeCameraInput::mouseX.exchange(0);
 const int rdy = FreeCameraInput::mouseY.exchange(0);
 const int midDbl = FreeCameraInput::orbitMidDblClicks.exchange(0);

 if (focused && !InteractionPanel::MouseOver()) {
  if (midDbl > 0) {
   if (firstPerson.enabled) {
    firstPerson.lookYawOffset = 0.f;
    firstPerson.lookPitchOffset = 0.f;
    firstPerson.reaimRequested = true;
    firstPerson.fovGoal = 68.f;
   } else {
    ResetHypnoOrbitView(false);
   }
  }
  const bool leftDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
  const bool midDown = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
  const bool rightDown = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;

  if (firstPerson.enabled) {
   if ((rightDown || leftDown) && (rdx != 0 || rdy != 0)) {
    constexpr float kSens = 0.18f;
    if (firstPerson.lookMode == 2) {
     firstPerson.fpYawGoal = FirstPersonMath::WrapDeg(firstPerson.fpYawGoal + float(rdx) * kSens);
     firstPerson.fpPitchGoal = std::clamp(firstPerson.fpPitchGoal + float(rdy) * kSens, -80.f, 80.f);
    } else {
     firstPerson.lookYawOffset = std::clamp(firstPerson.lookYawOffset + float(rdx) * kSens, -120.f, 120.f);
     firstPerson.lookPitchOffset = std::clamp(firstPerson.lookPitchOffset + float(rdy) * kSens, -75.f, 75.f);
    }
   }
   if (wheel != 0) {
    firstPerson.fovGoal = std::clamp(firstPerson.fovGoal - float(wheel) / 120.f * 3.f, 40.f, 100.f);
   }
  } else {
   // HypnoWorker 1.4 exact controls:
   //   Left-drag   = OrbitView (rotate around partner)
   //   Middle-drag = PanView (shift view pivot)
   //   Wheel       = ZoomView (distance)
   if (leftDown && (odx != 0 || ody != 0)) {
    firstPerson.orbitYawGoal = FirstPersonMath::WrapDeg(firstPerson.orbitYawGoal + float(odx) * 0.28f);
    firstPerson.orbitPitchGoal = std::clamp(firstPerson.orbitPitchGoal + float(ody) * 0.24f, -45.f, 75.f);
   } else if (midDown && (odx != 0 || ody != 0)) {
    const float panScale = 0.0018f * std::max(0.5f, firstPerson.orbitDist);
    firstPerson.orbitPanXGoal = std::clamp(firstPerson.orbitPanXGoal - float(odx) * panScale, -0.85f, 0.85f);
    firstPerson.orbitPanYGoal = std::clamp(firstPerson.orbitPanYGoal + float(ody) * panScale, -0.85f, 0.85f);
   }
   if (wheel != 0) {
    firstPerson.orbitDistGoal = std::clamp(firstPerson.orbitDistGoal - float(wheel) / 120.f * 0.16f, 0.45f, 3.50f);
   }
  }
 }
 ApplyFirstPersonCameraView(dt);
}
