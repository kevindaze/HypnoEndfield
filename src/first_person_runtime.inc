// Desktop First-Person Camera (no OpenXR headset required).
// Runs entirely in the existing gameplay TailLateTick + CinemachineBrain.PushStateToUnityCamera hooks.
struct FirstPersonState {
 bool enabled = false;
 bool autoHideHead = true;
 float eyeForwardCm = 6.f;
 float eyeUpCm = 4.f;
 float fovDeg = 68.f;
 int lookMode = 0; // 0=partner_face, 1=partner_body (chest/pelvis by position), 2=head_forward
 float lookYawOffset = 0.f;
 float lookPitchOffset = 0.f;
 float smoothedYaw = 0.f;
 float smoothedPitch = 0.f;
 bool smoothedValid = false;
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
 firstPerson.pins = std::move(pins);
 firstPerson.camera = pCam;
 firstPerson.camTransform = pCamTr;
 firstPerson.mainGo = pGo;
 firstPerson.mainRoot = pRoot;
 firstPerson.mainHead = head;
 firstPerson.mainSpine2 = find("Bip001_Spine2");
 firstPerson.mainUpperArm[0] = find("Bip001_L_UpperArm");
 firstPerson.mainUpperArm[1] = find("Bip001_R_UpperArm");
 return true;
}

void EnsureFirstPersonPartnerBones() {
 void* candidateGo = nullptr;
 if (pose.pins && Living(pose.targetModel)) {
  candidateGo = pose.targetModel;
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
 firstPerson.partnerPins = std::move(pins);
 firstPerson.partnerGo = pGo;
 firstPerson.partnerHead = find("Bip001_Head");
 firstPerson.partnerSpine2 = find("Bip001_Spine2");
 firstPerson.partnerPelvis = find("Bip001_Pelvis");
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
 firstPerson.wrote = false;
 firstPerson.fovSaved = false;
 firstPerson.nearSaved = false;
 firstPerson.writtenFov = -1.f;
 firstPerson.writtenNearClip = -1.f;
 firstPerson.smoothedValid = false;
 ClearFirstPersonBoneCache();
 if (!keepHeadChoice && firstPerson.fpHidHead) {
  firstPerson.fpHidHead = false;
  if (controlledVis.mode == 1) {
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
 firstPerson.lookYawOffset = 0.f;
 firstPerson.lookPitchOffset = 0.f;
 firstPerson.enabled = true;
 FreeCameraInput::ClearMotion();
 FreeCameraInput::fpActive = true;

 if (firstPerson.autoHideHead && controlledVis.mode == 0) {
  firstPerson.savedControlledVisMode = controlledVis.mode;
  firstPerson.fpHidHead = true;
  SetControlledVisibilityMode(1);
 } else {
  firstPerson.fpHidHead = false;
 }
 firstPerson.status = "第一人稱已開啟 · 按住右鍵拖動視角 · F6 關閉";
 Log("[FirstPerson] Enabled (autoHideHead=" + std::to_string(firstPerson.autoHideHead) +
     ", visMode=" + std::to_string(controlledVis.mode) +
     ", lookMode=" + std::to_string(firstPerson.lookMode) + ")");
 return true;
}

bool ComputeFirstPersonPose(float dt, PoseMath::Vector3& outPos, PoseMath::Quaternion& outRot) {
 if (!Living(firstPerson.mainHead) || !Living(firstPerson.mainRoot)) return false;
 PoseMath::Vector3 headPos{}, chestPos{}, shL{}, shR{};
 if (!Value(Position, firstPerson.mainHead, headPos) || !PoseMath::Finite(headPos)) return false;

 PoseMath::Quaternion chestFrame{};
 bool hasFrame = false;
 if (Living(firstPerson.mainSpine2) && Living(firstPerson.mainUpperArm[0]) && Living(firstPerson.mainUpperArm[1]) &&
     Value(Position, firstPerson.mainSpine2, chestPos) &&
     Value(Position, firstPerson.mainUpperArm[0], shL) &&
     Value(Position, firstPerson.mainUpperArm[1], shR)) {
  hasFrame = BreastPhysics::ChestFrame(chestPos, headPos, shL, shR, chestFrame);
 }
 if (!hasFrame && (!Value(WorldRotation, firstPerson.mainRoot, chestFrame) || !PoseMath::Normalize(chestFrame))) {
  return false;
 }

 const PoseMath::Vector3 eyeLocal{0.f, 0.08f + firstPerson.eyeUpCm * 0.01f, 0.07f + firstPerson.eyeForwardCm * 0.01f};
 const auto eyeOff = PoseMath::Rotate(chestFrame, eyeLocal);
 outPos = {headPos.x + eyeOff.x, headPos.y + eyeOff.y, headPos.z + eyeOff.z};

 float targetYaw = 0.f, targetPitch = 0.f;
 bool haveAim = false;

 if (firstPerson.lookMode != 2) {
  EnsureFirstPersonPartnerBones();
  void* aimBone = nullptr;
  if (firstPerson.lookMode == 0) {
   aimBone = firstPerson.partnerHead;
  } else {
   const std::string_view attachTarget = [&]() -> std::string_view {
    for (const auto& p : HypnoEndfield::kPositions) {
     if (p.key == hypnoActivePosition) return p.attachTarget;
    }
    return {};
   }();
   if (attachTarget == "mouth") {
    aimBone = firstPerson.partnerHead;
   } else if (attachTarget == "chest") {
    aimBone = Living(firstPerson.partnerSpine2) ? firstPerson.partnerSpine2 : firstPerson.partnerHead;
   } else {
    aimBone = Living(firstPerson.partnerPelvis) ? firstPerson.partnerPelvis : firstPerson.partnerSpine2;
   }
  }
  PoseMath::Vector3 aimPos{};
  if (Living(aimBone) && Value(Position, aimBone, aimPos) && PoseMath::Finite(aimPos)) {
   haveAim = FirstPersonMath::DirToYawPitch(
    {aimPos.x - outPos.x, aimPos.y - outPos.y, aimPos.z - outPos.z}, targetYaw, targetPitch);
  }
 }

 if (!haveAim) {
  const auto fwd = PoseMath::Rotate(chestFrame, {0.f, 0.f, 1.f});
  haveAim = FirstPersonMath::DirToYawPitch(fwd, targetYaw, targetPitch);
  if (!haveAim) return false;
 }

 if (!firstPerson.smoothedValid) {
  firstPerson.smoothedYaw = targetYaw;
  firstPerson.smoothedPitch = targetPitch;
  firstPerson.smoothedValid = true;
 } else if (dt > 0.f) {
  firstPerson.smoothedYaw = FirstPersonMath::SmoothAngle(firstPerson.smoothedYaw, targetYaw, dt);
  firstPerson.smoothedPitch = FirstPersonMath::SmoothAngle(firstPerson.smoothedPitch, targetPitch, dt);
 }

 const float finalYaw = FirstPersonMath::WrapDeg(firstPerson.smoothedYaw + firstPerson.lookYawOffset);
 const float finalPitch = std::clamp(firstPerson.smoothedPitch + firstPerson.lookPitchOffset, -85.f, 85.f);
 outRot = PoseMath::YawPitch(finalYaw, finalPitch);
 return PoseMath::Normalize(outRot);
}

void ApplyFirstPersonCameraView(float dt) {
 if (!firstPerson.enabled) return;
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

 PoseMath::Vector3 pos{};
 PoseMath::Quaternion rot{};
 if (!ComputeFirstPersonPose(dt, pos, rot)) return;

 if (WriteValue(SetPosition, firstPerson.camTransform, pos) && WriteValue(SetWorldRotation, firstPerson.camTransform, rot)) {
  firstPerson.wrote = true;
  firstPerson.writtenPosition = pos;
  firstPerson.writtenRotation = rot;
 }
 const float targetFov = std::clamp(firstPerson.fovDeg, 40.f, 100.f);
 if (std::abs(firstPerson.writtenFov - targetFov) > 0.1f) {
  if (WriteValue(CameraSetFov, firstPerson.camera, targetFov)) firstPerson.writtenFov = targetFov;
 }
 constexpr float kFpNear = 0.03f;
 if (std::abs(firstPerson.writtenNearClip - kFpNear) > 0.001f) {
  if (WriteValue(CameraSetNearClip, firstPerson.camera, kFpNear)) firstPerson.writtenNearClip = kFpNear;
 }
}

void PumpFirstPersonCamera(float dt) {
 const bool focused = GameFocused();
 const bool f6 = (GetAsyncKeyState(VK_F6) & 0x8000) != 0;
 if (focused && !InteractionPanel::Editing() && f6 && !firstPerson.prevF6) {
  if (firstPerson.enabled) StopFirstPersonCamera();
  else BeginFirstPersonCamera();
 }
 firstPerson.prevF6 = f6;

 if (!firstPerson.enabled) return;
 if (vrState.active) {
  StopFirstPersonCamera("已切換至 VR 模式");
  return;
 }
 if (!Living(firstPerson.camera) || !Living(firstPerson.camTransform) || Call(CameraMain) != firstPerson.camera) {
  StopFirstPersonCamera("場景相機已變更，第一人稱已關閉");
  return;
 }
 if (!EnsureFirstPersonMainBones()) {
  StopFirstPersonCamera("主控角色已變更，第一人稱已關閉");
  return;
 }
 if (focused && !InteractionPanel::Editing()) {
  const int dx = FreeCameraInput::mouseX.exchange(0);
  const int dy = FreeCameraInput::mouseY.exchange(0);
  if ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0 && (dx != 0 || dy != 0)) {
   firstPerson.lookYawOffset = std::clamp(firstPerson.lookYawOffset + float(dx) * 0.15f, -120.f, 120.f);
   firstPerson.lookPitchOffset = std::clamp(firstPerson.lookPitchOffset + float(dy) * 0.15f, -75.f, 75.f);
  }
 } else {
  FreeCameraInput::mouseX.exchange(0);
  FreeCameraInput::mouseY.exchange(0);
 }
 ApplyFirstPersonCameraView(dt);
}
