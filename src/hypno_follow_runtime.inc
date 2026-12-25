// HypnoWorker "ついてきて" (Follow Me) walking runtime for spawned or squad female partners.
// Drives world position + facing yaw toward a slot behind/beside the protagonist, plus a
// mathematically verified right-axis Bip001 gait swing (thigh/calf/upperArm + subtle pelvis bob).

struct HypnoFollowState {
 bool enabled = false;
 std::unique_ptr<Pins> pins;
 void* actorGo = nullptr;
 void* actorRoot = nullptr;
 void* pelvis = nullptr;
 void* thigh[2]{nullptr, nullptr};
 void* calf[2]{nullptr, nullptr};
 void* upperArm[2]{nullptr, nullptr};
 void* thighParent[2]{nullptr, nullptr};
 void* calfParent[2]{nullptr, nullptr};
 void* armParent[2]{nullptr, nullptr};
 PoseMath::Quaternion baseThigh[2]{}, baseCalf[2]{}, baseArm[2]{};
 PoseMath::Quaternion writtenThigh[2]{}, writtenCalf[2]{}, writtenArm[2]{};
 bool boneWrote = false;
 float walkPhase = 0.f;
 float currentSpeed = 0.f;
 std::string status = "未啟用跟我來";
} hypnoFollow;

namespace FollowMath {
inline PoseMath::Quaternion AxisAngle(const PoseMath::Vector3& axis, float rad) {
 const float len = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
 if (len < 1e-6f) return {};
 const float half = rad * 0.5f;
 const float s = std::sin(half) / len;
 return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}
inline float WrapAngleDeg(float d) { return std::remainder(d, 360.f); }
inline float YawOf(const PoseMath::Quaternion& q) {
 const auto fwd = PoseMath::Rotate(q, {0.f, 0.f, 1.f});
 return std::atan2(fwd.x, fwd.z) * 57.29577951f;
}
inline float SmoothYaw(float cur, float target, float dt, float rate = 9.f) {
 const float delta = WrapAngleDeg(target - cur);
 return WrapAngleDeg(cur + delta * (1.f - std::exp(-rate * std::min(dt, 0.05f))));
}
} // namespace FollowMath

void RestoreHypnoFollowBones() {
 if (!hypnoFollow.boneWrote) return;
 for (int i = 0; i < 2; ++i) {
  PoseMath::Quaternion cur{};
  if (Living(hypnoFollow.thigh[i]) && Rotation(hypnoFollow.thigh[i], cur) && PoseMath::SameRotation(cur, hypnoFollow.writtenThigh[i])) {
   WriteRotation(hypnoFollow.thigh[i], hypnoFollow.baseThigh[i]);
  }
  if (Living(hypnoFollow.calf[i]) && Rotation(hypnoFollow.calf[i], cur) && PoseMath::SameRotation(cur, hypnoFollow.writtenCalf[i])) {
   WriteRotation(hypnoFollow.calf[i], hypnoFollow.baseCalf[i]);
  }
  if (Living(hypnoFollow.upperArm[i]) && Rotation(hypnoFollow.upperArm[i], cur) && PoseMath::SameRotation(cur, hypnoFollow.writtenArm[i])) {
   WriteRotation(hypnoFollow.upperArm[i], hypnoFollow.baseArm[i]);
  }
 }
 hypnoFollow.boneWrote = false;
}

void ClearHypnoFollowCache() {
 RestoreHypnoFollowBones();
 hypnoFollow.pins.reset();
 hypnoFollow.actorGo = hypnoFollow.actorRoot = hypnoFollow.pelvis = nullptr;
 for (int i = 0; i < 2; ++i) {
  hypnoFollow.thigh[i] = hypnoFollow.calf[i] = hypnoFollow.upperArm[i] = nullptr;
  hypnoFollow.thighParent[i] = hypnoFollow.calfParent[i] = hypnoFollow.armParent[i] = nullptr;
 }
 hypnoFollow.currentSpeed = 0.f;
}

void SetHypnoFollowEnabled(bool en) {
 if (hypnoFollow.enabled == en) return;
 hypnoFollow.enabled = en;
 if (!en) {
  ClearHypnoFollowCache();
  hypnoFollow.status = "已停止跟隨";
  Log("[HypnoFollow] Disabled");
 } else {
  hypnoFollow.walkPhase = 0.f;
  hypnoFollow.currentSpeed = 0.f;
  hypnoFollow.status = "跟隨中（WASD 走動時會跟上）";
  Log("[HypnoFollow] Enabled");
 }
}

void* ResolveHypnoFollowTargetGo() {
 // 1. ALWAYS prioritize the character/NPC you actually hypnotized!
 if (!hypnoLockedKey.empty() && hypnoLockedGo && Living(hypnoLockedGo)) {
  return hypnoLockedGo;
 }
 if (spawnedCharacter.object && Living(spawnedCharacter.object)) {
  return spawnedCharacter.object;
 }
 void* found = nullptr;
 Pins scan;
 const std::string wanted = !selectedIdentity.empty() ? selectedIdentity : workflow.draft.target;
 EachPartner(scan, [&](void*, void* go, int) {
  if (found || !Living(go)) return;
  if (!wanted.empty() && Presets::Identity(ObjectName(go)) != wanted) return;
  found = go;
 });
 if (!found) {
  EachPartner(scan, [&](void*, void* go, int) {
   if (!found && Living(go)) found = go;
  });
 }
 return found;
}

bool EnsureHypnoFollowBones(void* go) {
 if (!Living(go)) return false;
 if (go == hypnoFollow.actorGo && Living(hypnoFollow.actorRoot)) return true;
 ClearHypnoFollowCache();
 void* root = Call(GoTransform, go);
 if (!Living(root)) return false;
 auto pins = std::make_unique<Pins>();
 void* pGo = pins->Keep(go);
 void* pRoot = pins->Keep(root);
 auto find = [&](const char* name) -> void* {
  int budget = 4096;
  void* node = BreastFind(pRoot, name, *pins, budget);
  return Living(node) ? node : nullptr;
 };
 void* pelvis = find("Bip001_Pelvis");
 void* thigh[2]{find("Bip001_L_Thigh"), find("Bip001_R_Thigh")};
 void* calf[2]{find("Bip001_L_Calf"), find("Bip001_R_Calf")};
 void* upperArm[2]{find("Bip001_L_UpperArm"), find("Bip001_R_UpperArm")};
 void* thighParent[2]{nullptr, nullptr};
 void* calfParent[2]{nullptr, nullptr};
 void* armParent[2]{nullptr, nullptr};
 for (int i = 0; i < 2; ++i) {
  thighParent[i] = thigh[i] ? pins->Keep(Call(Parent, thigh[i])) : nullptr;
  calfParent[i] = calf[i] ? pins->Keep(Call(Parent, calf[i])) : nullptr;
  armParent[i] = upperArm[i] ? pins->Keep(Call(Parent, upperArm[i])) : nullptr;
 }
 hypnoFollow.pins = std::move(pins);
 hypnoFollow.actorGo = pGo;
 hypnoFollow.actorRoot = pRoot;
 hypnoFollow.pelvis = pelvis;
 for (int i = 0; i < 2; ++i) {
  hypnoFollow.thigh[i] = thigh[i];
  hypnoFollow.calf[i] = calf[i];
  hypnoFollow.upperArm[i] = upperArm[i];
  hypnoFollow.thighParent[i] = thighParent[i];
  hypnoFollow.calfParent[i] = calfParent[i];
  hypnoFollow.armParent[i] = armParent[i];
 }
 return true;
}

void ApplyFollowBoneDelta(void* bone, void* parent, const PoseMath::Vector3& actorRight, float angleRad,
                          PoseMath::Quaternion& baseOut, PoseMath::Quaternion& writtenOut) {
 if (!Living(bone) || !Living(parent)) return;
 PoseMath::Quaternion curLocal{}, parentWorld{};
 if (!Rotation(bone, curLocal) || !Value(WorldRotation, parent, parentWorld) || !PoseMath::Normalize(parentWorld)) return;
 baseOut = curLocal;
 const auto baseWorld = PoseMath::Multiply(parentWorld, curLocal);
 const auto deltaWorld = FollowMath::AxisAngle(actorRight, angleRad);
 auto targetWorld = PoseMath::Multiply(deltaWorld, baseWorld);
 auto targetLocal = PoseMath::Multiply(PoseMath::Inverse(parentWorld), targetWorld);
 if (!PoseMath::Normalize(targetLocal)) return;
 if (WriteRotation(bone, targetLocal)) writtenOut = targetLocal;
}

void PumpHypnoFollow(float dt) {
 if (!std::isfinite(dt) || dt <= 0.f) return;
 dt = std::min(dt, 0.05f);

 // Restore procedural gait layer before each frame or when paused/disabled.
 RestoreHypnoFollowBones();

 if (!hypnoFollow.enabled) return;
 if ((pose.pins && pose.mode == Mode::Custom) || hypnoNpcHActiveFlag) {
  hypnoFollow.status = "H 互動中（暫停跟隨）";
  return;
 }
 void* main = Call(Main);
 void* mainModel = main ? Call(Model, main) : nullptr;
 void* mainGo = mainModel ? Call(ModelGo, mainModel) : nullptr;
 void* mainRoot = Living(mainGo) ? Call(GoTransform, mainGo) : nullptr;
 if (!Living(mainRoot)) return;

 void* targetGo = ResolveHypnoFollowTargetGo();
 if (!Living(targetGo) || !EnsureHypnoFollowBones(targetGo)) {
  hypnoFollow.status = "找不到跟隨目標（請先召喚女角）";
  return;
 }

 PoseMath::Vector3 mainPos{}, actorPos{};
 PoseMath::Quaternion mainRot{}, actorRot{};
 if (!Value(Position, mainRoot, mainPos) || !Value(WorldRotation, mainRoot, mainRot) ||
     !Value(Position, hypnoFollow.actorRoot, actorPos) || !Value(WorldRotation, hypnoFollow.actorRoot, actorRot) ||
     !PoseMath::Normalize(mainRot) || !PoseMath::Normalize(actorRot)) {
  return;
 }

 const auto mainFwd = PoseMath::Rotate(mainRot, {0.f, 0.f, 1.f});
 const auto mainRight = PoseMath::Rotate(mainRot, {1.f, 0.f, 0.f});
 const PoseMath::Vector3 goal{
  mainPos.x - mainFwd.x * 1.15f + mainRight.x * 0.45f,
  mainPos.y,
  mainPos.z - mainFwd.z * 1.15f + mainRight.z * 0.45f,
 };

 const float dx = goal.x - actorPos.x;
 const float dz = goal.z - actorPos.z;
 const float dist = std::hypot(dx, dz);

 float targetSpeed = 0.f;
 float desiredYaw = FollowMath::YawOf(actorRot);
 PoseMath::Vector3 nextPos = actorPos;

 const std::string labelPrefix = !hypnoLockedName.empty() ? (hypnoLockedName + " · ") : std::string{};
 if (dist > 8.5f) {
  nextPos = {mainPos.x - mainFwd.x * 2.0f, mainPos.y, mainPos.z - mainFwd.z * 2.0f};
  desiredYaw = std::atan2(mainPos.x - nextPos.x, mainPos.z - nextPos.z) * 57.29577951f;
  targetSpeed = 0.f;
  hypnoFollow.status = labelPrefix + "已瞬移跟上";
 } else if (dist > 0.28f) {
  targetSpeed = (dist > 2.4f) ? 4.3f : 2.1f;
  const float step = std::min(dist, targetSpeed * dt);
  nextPos.x += (dx / dist) * step;
  nextPos.z += (dz / dist) * step;
  nextPos.y += (goal.y - actorPos.y) * (1.f - std::exp(-8.f * dt));
  desiredYaw = std::atan2(dx, dz) * 57.29577951f;
  hypnoFollow.status = labelPrefix + ((dist > 2.4f) ? "小跑跟隨中" : "步行跟隨中");
 } else {
  // Arrived beside player: turn to face player.
  const float fx = mainPos.x - actorPos.x;
  const float fz = mainPos.z - actorPos.z;
  if (std::hypot(fx, fz) > 0.1f) {
   desiredYaw = std::atan2(fx, fz) * 57.29577951f;
  }
  nextPos.y += (goal.y - actorPos.y) * (1.f - std::exp(-8.f * dt));
  hypnoFollow.status = labelPrefix + "在身邊待機中";
 }

 const float smoothSpeedRate = 1.f - std::exp(-10.f * dt);
 hypnoFollow.currentSpeed += (targetSpeed - hypnoFollow.currentSpeed) * smoothSpeedRate;

 const float curYaw = FollowMath::YawOf(actorRot);
 const float nextYaw = FollowMath::SmoothYaw(curYaw, desiredYaw, dt, 9.f);
 const PoseMath::Quaternion nextRot = PoseMath::YawPitch(nextYaw, 0.f);

 WriteValue(SetPosition, hypnoFollow.actorRoot, nextPos);
 WriteValue(SetWorldRotation, hypnoFollow.actorRoot, nextRot);

 // Procedural Bip001 walking gait (around actor's world right axis) when moving.
 const float moveAmp = std::clamp(hypnoFollow.currentSpeed / 2.2f, 0.f, 1.15f);
 if (moveAmp > 0.04f) {
  hypnoFollow.walkPhase += dt * (6.5f + 2.8f * moveAmp);
  const float s = std::sin(hypnoFollow.walkPhase);
  const float sOpp = -s;
  const auto actorRight = PoseMath::Rotate(nextRot, {1.f, 0.f, 0.f});
  constexpr float kDeg = 0.01745329252f;
  // Thigh: negative X rotation swings leg forward (+Z); calf: positive bends knee back (-Z).
  const float thighDegL = -s * 28.f * moveAmp;
  const float thighDegR = -sOpp * 28.f * moveAmp;
  const float calfDegL = std::max(0.f, s) * 34.f * moveAmp + 5.f * moveAmp;
  const float calfDegR = std::max(0.f, sOpp) * 34.f * moveAmp + 5.f * moveAmp;
  const float armDegL = -sOpp * 16.f * moveAmp;
  const float armDegR = -s * 16.f * moveAmp;

  ApplyFollowBoneDelta(hypnoFollow.thigh[0], hypnoFollow.thighParent[0], actorRight, thighDegL * kDeg, hypnoFollow.baseThigh[0], hypnoFollow.writtenThigh[0]);
  ApplyFollowBoneDelta(hypnoFollow.thigh[1], hypnoFollow.thighParent[1], actorRight, thighDegR * kDeg, hypnoFollow.baseThigh[1], hypnoFollow.writtenThigh[1]);
  ApplyFollowBoneDelta(hypnoFollow.calf[0], hypnoFollow.calfParent[0], actorRight, calfDegL * kDeg, hypnoFollow.baseCalf[0], hypnoFollow.writtenCalf[0]);
  ApplyFollowBoneDelta(hypnoFollow.calf[1], hypnoFollow.calfParent[1], actorRight, calfDegR * kDeg, hypnoFollow.baseCalf[1], hypnoFollow.writtenCalf[1]);
  ApplyFollowBoneDelta(hypnoFollow.upperArm[0], hypnoFollow.armParent[0], actorRight, armDegL * kDeg, hypnoFollow.baseArm[0], hypnoFollow.writtenArm[0]);
  ApplyFollowBoneDelta(hypnoFollow.upperArm[1], hypnoFollow.armParent[1], actorRight, armDegR * kDeg, hypnoFollow.baseArm[1], hypnoFollow.writtenArm[1]);
  hypnoFollow.boneWrote = true;
 }
}
