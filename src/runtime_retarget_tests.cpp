#include "runtime_retarget.h"
#include "imported_animation.h"
#include "paired_animations.h"
#include "handshake_motion.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void Require(bool ok,const char* msg){
 if(!ok)throw std::runtime_error(msg);
}

float QuatAngleDeg(PoseMath::Quaternion a,PoseMath::Quaternion b){
 PoseMath::Normalize(a);
 PoseMath::Normalize(b);
 const float dot=std::clamp(std::abs(a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w),0.f,1.f);
 return 2.f*std::acos(dot)*57.29577951f;
}

float VecDist(PoseMath::Vector3 a,PoseMath::Vector3 b){
 return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);
}

// Test 1: BindSnapshot JSON round-trip, validation, Clip backward-compat & Slice preservation.
void TestBindSnapshotSerializationAndClipSlice(){
 using namespace RuntimeRetarget;
 BindSnapshot snap;
 snap.legHeight=0.86f;
 snap.pelvisBindLocal={0.01f,0.92f,-0.02f};
 snap.modelRotations["Bip001"]=Handshake::XYZ(-90.f,0.f,0.f);
 snap.modelRotations["Bip001_Pelvis"]=Handshake::XYZ(0.f,15.f,0.f);
 snap.parents["Bip001_Pelvis"]="Bip001";
 snap.modelRotations["Bip001_L_Thigh"]=Handshake::XYZ(10.f,180.f,0.f);
 snap.parents["Bip001_L_Thigh"]="Bip001_Pelvis";
 Require(snap.Valid(),"BindSnapshot must be valid");

 const auto encoded=snap.Encode();
 const auto decoded=BindSnapshot::Read(encoded);
 Require(decoded.has_value(),"BindSnapshot::Read must succeed");
 Require(std::abs(decoded->legHeight-0.86f)<1e-5f,"legHeight mismatch");
 Require(VecDist(decoded->pelvisBindLocal,snap.pelvisBindLocal)<1e-5f,"pelvisBindLocal mismatch");
 Require(decoded->parents.at("Bip001_Pelvis")=="Bip001","parent mismatch");
 Require(QuatAngleDeg(decoded->modelRotations.at("Bip001_L_Thigh"),snap.modelRotations.at("Bip001_L_Thigh"))<1e-3f,"rotation mismatch");

 // Reject invalid legHeight
 auto bad=encoded;
 bad["leg_height"]=0.01f;
 Require(!BindSnapshot::Read(bad).has_value(),"Invalid leg_height must be rejected");

 // Clip without bind_snapshot (legacy clip compatibility)
 Presets::Json legacyClip{
  {"format","endfield-interaction-animation"},
  {"version",2},
  {"rotation_space","absolute_local"},
  {"target_character","chr_0004_pelica"},
  {"id","legacy_clip_1"},
  {"name","Legacy Clip"},
  {"duration",1.0f},
  {"actors",Presets::Json::array({{
   {"role","partner"},
   {"tracks",Presets::Json::array({{
    {"bone","Bip001_Pelvis"},
    {"keys",Presets::Json::array({
     {{"time",0.0f},{"rotation",{0,0,0,1}},{"position",{0,0.92f,0}}},
     {{"time",1.0f},{"rotation",{0,0,0,1}},{"position",{0,0.82f,0}}}
    })}
   }})}
  }})}
 };
 ImportedAnimation::Clip clip;
 Require(clip.Read(legacyClip),"Legacy clip without bind_snapshot must load");
 Require(!clip.bindSnapshot.has_value(),"Legacy clip must have empty bindSnapshot");

 // Clip with bind_snapshot + Slice preservation
 legacyClip["bind_snapshot"]=encoded;
 Require(clip.Read(legacyClip),"Clip with bind_snapshot must load");
 Require(clip.bindSnapshot.has_value()&&clip.bindSnapshot->Valid(),"Clip bindSnapshot must be loaded");
 const auto slicedJson=ImportedAnimation::Slice(clip,0.2f,0.8f,"sliced_1","Sliced");
 ImportedAnimation::Clip sliced;
 Require(sliced.Read(slicedJson),"Sliced clip must read");
 Require(sliced.bindSnapshot.has_value(),"Slice must preserve bind_snapshot");
 Require(std::abs(sliced.bindSnapshot->legHeight-0.86f)<1e-5f,"Sliced bind_snapshot legHeight mismatch");
}

// Test 2: Multi-bone chain retargeting cancellation with wildly different bone local axes & high-heel pitch.
void TestChainRetargetExactGlobalDelta(){
 using namespace RuntimeRetarget;
 // Character A bind orientations in model space
 BindSnapshot bindA;
 bindA.legHeight=0.92f;
 bindA.pelvisBindLocal={0.f,0.94f,0.f};
 bindA.modelRotations["Bip001"]=Handshake::XYZ(0.f,0.f,0.f);
 bindA.modelRotations["Bip001_Pelvis"]=Handshake::XYZ(5.f,0.f,0.f);
 bindA.parents["Bip001_Pelvis"]="Bip001";
 bindA.modelRotations["Bip001_L_Thigh"]=Handshake::XYZ(0.f,0.f,180.f);
 bindA.parents["Bip001_L_Thigh"]="Bip001_Pelvis";
 bindA.modelRotations["Bip001_L_Calf"]=Handshake::XYZ(-5.f,0.f,180.f);
 bindA.parents["Bip001_L_Calf"]="Bip001_L_Thigh";
 bindA.modelRotations["Bip001_L_Foot"]=Handshake::XYZ(0.f,90.f,0.f); // flat foot
 bindA.parents["Bip001_L_Foot"]="Bip001_L_Calf";
 bindA.modelRotations["Bip001_L_Toe0"]=Handshake::XYZ(0.f,90.f,0.f);
 bindA.parents["Bip001_L_Toe0"]="Bip001_L_Foot";

 // Character B: rotated Bip001 (-90 X), rotated thigh/calf local axes, 35-deg high-heel foot!
 BindSnapshot bindB;
 bindB.legHeight=0.74f;
 bindB.pelvisBindLocal={0.f,0.f,0.76f}; // because Bip001 is rotated -90 X!
 bindB.modelRotations["Bip001"]=Handshake::XYZ(-90.f,0.f,0.f);
 bindB.modelRotations["Bip001_Pelvis"]=Handshake::XYZ(-8.f,180.f,10.f);
 bindB.parents["Bip001_Pelvis"]="Bip001";
 bindB.modelRotations["Bip001_L_Thigh"]=Handshake::XYZ(12.f,90.f,-45.f);
 bindB.parents["Bip001_L_Thigh"]="Bip001_Pelvis";
 bindB.modelRotations["Bip001_L_Calf"]=Handshake::XYZ(3.f,-90.f,30.f);
 bindB.parents["Bip001_L_Calf"]="Bip001_L_Thigh";
 bindB.modelRotations["Bip001_L_Foot"]=Handshake::XYZ(35.f,-30.f,15.f); // high heel!
 bindB.parents["Bip001_L_Foot"]="Bip001_L_Calf";
 bindB.modelRotations["Bip001_L_Toe0"]=Handshake::XYZ(5.f,-30.f,15.f);
 bindB.parents["Bip001_L_Toe0"]="Bip001_L_Foot";

 // Identity case: A -> A produces inactive corrections and bit-exact local rotations.
 const std::vector<std::string> chain{"Bip001_Pelvis","Bip001_L_Thigh","Bip001_L_Calf","Bip001_L_Foot","Bip001_L_Toe0"};
 for(const auto& b:chain){
  auto same=ComputeBoneCorrection(bindA,bindA,b);
  Require(!same.active,"Identity retarget must be inactive");
 }

 // Apply arbitrary animated model-space deltas to Character A's chain:
 // W_A[k] = delta_k * R_A[k], then compute local q_A[k] = inv(W_A[p]) * W_A[k].
 std::map<std::string,PoseMath::Quaternion> worldA,localA;
 worldA["Bip001"]=bindA.modelRotations.at("Bip001");
 const std::map<std::string,PoseMath::Quaternion> worldDeltas{
  {"Bip001_Pelvis",Handshake::XYZ(15.f,-22.f,8.f)},
  {"Bip001_L_Thigh",Handshake::XYZ(-65.f,18.f,-12.f)},
  {"Bip001_L_Calf",Handshake::XYZ(40.f,5.f,-7.f)},
  {"Bip001_L_Foot",Handshake::XYZ(12.f,-8.f,4.f)},
  {"Bip001_L_Toe0",Handshake::XYZ(-10.f,2.f,0.f)}
 };
 for(const auto& b:chain){
  auto w=PoseMath::Multiply(worldDeltas.at(b),bindA.modelRotations.at(b));
  PoseMath::Normalize(w);
  worldA[b]=w;
  const auto& pName=bindA.parents.at(b);
  auto l=PoseMath::Multiply(PoseMath::Inverse(worldA.at(pName)),w);
  PoseMath::Normalize(l);
  localA[b]=l;
 }

 // Retarget each local rotation independently to B and reconstruct B's world chain:
 std::map<std::string,PoseMath::Quaternion> worldB;
 worldB["Bip001"]=bindB.modelRotations.at("Bip001");
 for(const auto& b:chain){
  const auto corr=ComputeBoneCorrection(bindA,bindB,b);
  Require(corr.active,"Cross-character correction should be active");
  const auto qB=corr.Apply(localA.at(b));
  const auto& pName=bindB.parents.at(b);
  auto wB=PoseMath::Multiply(worldB.at(pName),qB);
  PoseMath::Normalize(wB);
  worldB[b]=wB;

  // Verify exact global delta preservation: W_B[b] == (W_A[b] * inv(R_A[b])) * R_B[b]
  auto expectedWB=PoseMath::Multiply(worldDeltas.at(b),bindB.modelRotations.at(b));
  PoseMath::Normalize(expectedWB);
  const float errDeg=QuatAngleDeg(wB,expectedWB);
  Require(errDeg<0.02f,"Retargeted world rotation must match exact global delta across entire chain");
 }
}

// Test 3: Pelvis position scaling with rotated parent (Bip001) frames.
void TestPelvisHeightScaling(){
 using namespace RuntimeRetarget;
 BindSnapshot bindA;
 bindA.legHeight=1.00f;
 bindA.pelvisBindLocal={0.f,1.02f,0.f};
 bindA.modelRotations["Bip001"]={0,0,0,1}; // Y-up parent
 bindA.modelRotations["Bip001_Pelvis"]={0,0,0,1};
 bindA.parents["Bip001_Pelvis"]="Bip001";

 BindSnapshot bindB;
 bindB.legHeight=0.80f;
 // Suppose B's Bip001 is rotated -90 around X, so local +Z is model +Y!
 bindB.modelRotations["Bip001"]=Handshake::XYZ(-90.f,0.f,0.f);
 bindB.modelRotations["Bip001_Pelvis"]={0,0,0,1};
 bindB.parents["Bip001_Pelvis"]="Bip001";
 bindB.pelvisBindLocal={0.f,0.f,0.82f};

 const auto pCorr=ComputePelvisCorrection(bindA,bindB);
 Require(pCorr.active,"Pelvis correction must be active");
 Require(std::abs(pCorr.heightRatio-0.80f)<1e-5f,"Height ratio must be 0.80");

 // At bind pose (no displacement): B stays exactly at bindB.pelvisBindLocal (no floating!)
 const auto atBind=pCorr.Apply(bindA.pelvisBindLocal);
 Require(VecDist(atBind,bindB.pelvisBindLocal)<1e-5f,"At bind pose, pelvis must sit at B bind height");

 // When A squats down by -0.30m in Y and shifts +0.10m in X:
 const PoseMath::Vector3 squatA{0.10f,1.02f-0.30f,0.f};
 const auto squatBLocal=pCorr.Apply(squatA);
 // Transform B's local pelvis back into model space via R_B_Bip001:
 const auto squatBModel=PoseMath::Rotate(bindB.modelRotations.at("Bip001"),squatBLocal);
 const auto bindBModel=PoseMath::Rotate(bindB.modelRotations.at("Bip001"),bindB.pelvisBindLocal);
 const PoseMath::Vector3 dispBModel{squatBModel.x-bindBModel.x,squatBModel.y-bindBModel.y,squatBModel.z-bindBModel.z};
 // Expected model-space displacement: (0.10 * 0.80, -0.30 * 0.80, 0) = (0.08, -0.24, 0)
 Require(VecDist(dispBModel,{0.08f,-0.24f,0.f})<1e-4f,"Pelvis model displacement must scale accurately by leg ratio");
}

// Test 4: Core Contact Point Auto-Alignment across rotated world yaw/pitch.
void TestCoreContactAlignment(){
 using namespace RuntimeRetarget;
 // Character A calibrated with Actor 0 facing arbitrary yaw=137 deg, pitch=5 deg
 const auto mainRotA=Handshake::XYZ(5.f,137.f,0.f);
 const PoseMath::Vector3 p0A{10.2f,1.5f,-4.8f};
 // Desired contact: Character A's mouth is 2cm right, 18cm above, 35cm in front of Actor 0's pelvis
 const PoseMath::Vector3 desiredLocal{0.02f,0.18f,0.35f};
 const PoseMath::Vector3 p1A=Handshake::Add(p0A,PoseMath::Rotate(mainRotA,desiredLocal));

 ContactAlignment ca;
 ca.site="mouth";
 ca.refVector=MeasureRelativeContactVector(p0A,p1A,mainRotA);
 ca.refPartnerTime=1.25f;
 ca.refMainTime=0.5f;
 ca.sourceControlled="chr_0002_endminm";
 ca.sourceTarget="chr_0004_pelica";
 Require(ca.Valid(),"ContactAlignment must be valid");
 Require(VecDist(ca.refVector,desiredLocal)<1e-4f,"refVector must match desired local vector");

 // JSON round-trip via Presets::Entry & PairedAnimations::Library
 Presets::Entry entry;
 entry.enabled=true;
 entry.controlled="chr_0002_endminm";
 entry.target="chr_0004_pelica";
 entry.animation="clip:test_clip";
 entry.contactAlignment=ca;
 PairedAnimations::Library lib;
 const auto pid=lib.Create(entry,"TestPair");
 const auto libJson=lib.Encode();
 PairedAnimations::Library libReload;
 Require(libReload.Read(libJson),"PairedAnimations::Library must reload with contact_alignment");
 Presets::Entry resolved;
 Require(libReload.Resolve(pid,"chr_0002_endminm","chr_0032_lizhiyan",true,resolved),"Cross-character resolve must succeed");
 Require(resolved.contactAlignment.has_value(),"Resolved cross-char entry must retain base contactAlignment");
 Require(resolved.contactAlignment->sourceTarget=="chr_0004_pelica","sourceTarget must remain calibration character A");
 Require(resolved.contactAlignment->site=="mouth","site must be preserved");
 Require(resolved.contactAlignment->version==2,"contact_alignment version must round-trip as 2");
 // Legacy v1 contact_alignment (without "v" field) still parses cleanly as version==1
 auto legacyCaJson=ca.Encode();
 legacyCaJson.erase("v");
 auto legacyCa=ContactAlignment::Read(legacyCaJson);
 Require(legacyCa.has_value()&&legacyCa->version==1,"Legacy contact_alignment without v must parse as v=1");

 // Now play on Character B at a totally different world spot & yaw (-63 deg):
 // Character B is shorter, so at base @root her mouth is off by (-4cm, -14cm, +7cm) in Actor 0's frame!
 const auto mainRotB=Handshake::XYZ(0.f,-63.f,0.f);
 const PoseMath::Vector3 p0B{-35.0f,2.1f,19.4f};
 const PoseMath::Vector3 actualLocalB{desiredLocal.x-0.04f,desiredLocal.y-0.14f,desiredLocal.z+0.07f};
 const PoseMath::Vector3 p1B=Handshake::Add(p0B,PoseMath::Rotate(mainRotB,actualLocalB));

 const auto compCm=ComputeAutoRootOffsetCm(resolved.contactAlignment->refVector,p0B,p1B,mainRotB);
 Require(std::abs(compCm[0]-4.f)<0.01f&&std::abs(compCm[1]-14.f)<0.01f&&std::abs(compCm[2]+7.f)<0.01f,
         "Compensation cm must exactly negate Character B discrepancy");

 // Applying compensation to Character B's @root shifts P1B to exact target contact point!
 const PoseMath::Vector3 shiftWorld=PoseMath::Rotate(mainRotB,{compCm[0]*0.01f,compCm[1]*0.01f,compCm[2]*0.01f});
 const PoseMath::Vector3 alignedP1B=Handshake::Add(p1B,shiftWorld);
 const PoseMath::Vector3 expectedP1B=Handshake::Add(p0B,PoseMath::Rotate(mainRotB,desiredLocal));
 Require(VecDist(alignedP1B,expectedP1B)<1e-4f,"Aligned Character B contact point must lock onto exact target");
}

// Test 5: Mat4 affine inversion, rigid extraction, and Z-up/Y-up bind correction detection.
void TestMat4AndBindCorrection(){
 using namespace RuntimeRetarget;
 const PoseMath::Vector3 pos{1.25f,-0.45f,2.80f};
 const auto rot=Handshake::XYZ(28.f,-115.f,42.f);
 const Mat4 m=MakeTransformMat4(pos,rot);
 Mat4 inv{};
 Require(InvertAffine(m,inv),"InvertAffine must succeed");
 const Mat4 prod=MulMat4(m,inv);
 for(int r=0;r<4;++r){
  for(int c=0;c<4;++c){
   const float expected=(r==c)?1.f:0.f;
   Require(std::abs(prod.At(r,c)-expected)<1e-4f,"m * inv(m) must equal identity");
  }
 }
 PoseMath::Vector3 outPos{};
 PoseMath::Quaternion outRot{};
 Require(ExtractRigidTransform(m,outPos,outRot),"ExtractRigidTransform must succeed");
 Require(VecDist(outPos,pos)<1e-4f,"Extracted position mismatch");
 Require(QuatAngleDeg(outRot,rot)<0.02f,"Extracted rotation mismatch");

 // DetectBindCorrectionFromPositions: Y-up, +Z-up, -Z-up
 std::vector<PoseMath::Vector3> yUp{{0,0.1f,0},{0,0.9f,0},{0,1.6f,0}};
 auto corrY=DetectBindCorrectionFromPositions(yUp);
 Require(corrY.has_value()&&std::abs(corrY->At(1,1)-1.f)<1e-5f,"Y-up must return identity");

 std::vector<PoseMath::Vector3> zUp{{0,0,0.1f},{0,0,0.9f},{0,0,1.6f}};
 auto corrZ=DetectBindCorrectionFromPositions(zUp);
 Require(corrZ.has_value(),"Z-up must detect RotX90 correction");
 // Verify corrZ maps (0, 0, 1.6) to (0, +1.6, 0)
 const Mat4 pZ=MakeTransformMat4({0,0,1.6f},{0,0,0,1});
 const auto fixedPos=Mat4Position(MulMat4(*corrZ,pZ));
 Require(VecDist(fixedPos,{0,1.6f,0})<1e-4f,"Z-up correction must rotate +Z to +Y");
}

// Test 6: Foot sole bind-pose metrics & cross-character outsole compensation (high heel -> flat boot).
void TestFootSoleBindAndCompensation(){
 using namespace RuntimeRetarget;
 // Endfield Biped foot bind rotation: -X = (0,-1,0) [sole down], +Y = (0,0,1) [heel->toe], +Z = (-1,0,0) [right]
 // Build exact rotation matrix -> quaternion via MakeRot: col0=(0,1,0), col1=(0,0,1), col2=(1,0,0)
 // Rotate(-X) = (0,-1,0), Rotate(+Y) = (0,0,1):
 // q = rotX(90) * rotZ(-90) -> verify with ExtractRigidTransform!
 Mat4 footM=IdentityMat4();
 footM.At(0,0)=0.f; footM.At(1,0)=1.f; footM.At(2,0)=0.f; // +X = (0,1,0) => -X = (0,-1,0)
 footM.At(0,1)=0.f; footM.At(1,1)=0.f; footM.At(2,1)=1.f; // +Y = (0,0,1)
 footM.At(0,2)=1.f; footM.At(1,2)=0.f; footM.At(2,2)=0.f; // +Z = (1,0,0)
 PoseMath::Vector3 dummyP{};
 PoseMath::Quaternion footQ{};
 Require(ExtractRigidTransform(footM,dummyP,footQ),"Foot frame rotation must be rigid");

 // High heel character (Pelica-like): footY=15.52cm, toeY=3.85cm -> soleBindY=3.85cm, pitch=0deg
 float heelY=0.f,heelPitch=0.f;
 Require(ComputeSingleFootBindSole({-0.0758f,0.1552f,-0.0111f},{-0.0757f,0.0385f,0.0349f},footQ,heelY,heelPitch),
         "High-heel ComputeSingleFootBindSole must succeed");
 Require(std::abs(heelY-0.0385f)<1e-3f,"High-heel soleBindY must match toe outsole height ~3.85cm");
 Require(std::abs(heelPitch)<0.5f,"Level foot frame pitch must be ~0 deg");

 // Flat boot character (Typhoea-like): footY=10.85cm, toeY=2.04cm -> soleBindY=2.04cm, pitch=0deg
 float flatY=0.f,flatPitch=0.f;
 Require(ComputeSingleFootBindSole({-0.0591f,0.1085f,-0.0192f},{-0.0588f,0.0204f,0.0483f},footQ,flatY,flatPitch),
         "Flat-boot ComputeSingleFootBindSole must succeed");
 Require(std::abs(flatY-0.0204f)<1e-3f,"Flat-boot soleBindY must match toe outsole height ~2.04cm");

 BindSnapshot src;
 src.legHeight=0.80f;
 src.pelvisBindLocal={0.f,0.95f,0.f};
 src.modelRotations["Bip001_Pelvis"]={0,0,0,1};
 src.hasFootSole=true;
 src.footSoleBindY=heelY;
 src.footSoleBindPitchDeg=heelPitch;

 BindSnapshot dst=src;
 dst.legHeight=0.71f;
 dst.footSoleBindY=flatY;
 dst.footSoleBindPitchDeg=flatPitch;

 // JSON round-trip preserves foot_sole_bind_y & foot_sole_bind_pitch_deg
 auto reloaded=BindSnapshot::Read(src.Encode());
 Require(reloaded.has_value()&&reloaded->hasFootSole&&std::abs(reloaded->footSoleBindY-heelY)<1e-4f,
         "BindSnapshot JSON round-trip must preserve foot_sole_bind_y");

 float dClearCm=0.f,dPitchDeg=0.f;
 Require(ComputeFootSoleCompensation(*reloaded,dst,dClearCm,dPitchDeg),"Compensation must activate for heel->flat switch");
 Require(std::abs(dClearCm-(-1.81f))<0.15f,"Heel->flat clearance delta must be ~-1.81cm");
 Require(std::abs(dPitchDeg)<0.5f,"Pitch delta must be ~0 deg");

 // Missing parent guard: if dst snapshot is missing Bip001_Spine2 (e.g. legacy truncated cache),
 // ComputeBoneCorrection must fail closed (inactive) instead of substituting Identity (bogus 90 deg jump).
 BindSnapshot srcFull,dstMissingParent;
 srcFull.legHeight=dstMissingParent.legHeight=0.794f;
 srcFull.modelRotations["Bip001_Pelvis"]={0,0,0,1};
 srcFull.modelRotations["Bip001_Spine2"]=Handshake::XYZ(0.f,0.f,-90.f);
 srcFull.modelRotations["Bip001_Neck"]=Handshake::XYZ(0.f,0.f,-90.f);
 srcFull.parents["Bip001_Neck"]="Bip001_Spine2";
 dstMissingParent.modelRotations["Bip001_Pelvis"]={0,0,0,1};
 dstMissingParent.modelRotations["Bip001_Neck"]=Handshake::XYZ(0.f,0.f,-90.f);
 dstMissingParent.parents["Bip001_Neck"]="Bip001_Spine2";
 const auto guarded=ComputeBoneCorrection(srcFull,dstMissingParent,"Bip001_Neck","Bip001_Spine2");
 Require(!guarded.active,"Missing target parent must never inject bogus Identity rotation jump");
}

// Test 7: Phase 2 Layer 1 SourceScenePose serialization, Clip::Slice retention,
// arbitrary room-offset invariance, height-difference compensation, and safety guards.
void TestSourceScenePairAlignment(){
 using namespace RuntimeRetarget;
 // Simulate real VMD cowgirl pair (62 cgl pos):
 // Guy:  center=(0, -4.90, +6.45) raw MMD -> after Reflect & conversion: (0, 5.10, -6.45)
 // Girl: center=(0, -2.35, +3.00) raw MMD -> after Reflect & conversion: (0, 7.65, -3.00)
 // Delta (Girl - Guy) in Endfield axes: (0, +2.55, +3.45) MMD units.
 SourceScenePose guy;
 guy.sourceKind="vmd";
 guy.pelvisOrigin={0.f,5.10f,-6.45f};
 guy.sourceLegHeight=9.0f;
 guy.targetPelvisBind={0.f,0.964f,0.029f};
 guy.targetLegHeight=0.852f;

 SourceScenePose girl;
 girl.sourceKind="vmd";
 girl.pelvisOrigin={0.f,7.65f,-3.00f};
 girl.sourceLegHeight=9.0f;
 girl.targetPelvisBind={0.f,0.850f,0.015f};
 girl.targetLegHeight=0.760f;

 // Round-trip JSON + Clip::Slice retention
 const auto encG=girl.Encode();
 auto decG=SourceScenePose::Read(encG);
 Require(decG.has_value()&&decG->Valid(),"SourceScenePose round-trip must succeed");
 Require(VecDist(decG->pelvisOrigin,girl.pelvisOrigin)<1e-5f,"pelvisOrigin round-trip mismatch");

 Presets::Json clipJson{
  {"format","endfield-interaction-animation"},{"version",2},{"rotation_space","absolute_local"},
  {"target_character","chr_0004_pelica"},{"id","src_scene_test"},{"name","SrcScene"},
  {"duration",2.0f},{"distance",1.2f},{"partner_yaw",0.f},
  {"source_scene",encG},
  {"actors",Presets::Json::array({{{"role","partner"},{"tracks",Presets::Json::array({
   {{"bone","Bip001_Pelvis"},{"keys",Presets::Json::array({
    {{"time",0.0f},{"rotation",{0.f,0.f,0.f,1.f}},{"position",{0.f,0.85f,0.f}}},
    {{"time",2.0f},{"rotation",{0.f,0.f,0.f,1.f}},{"position",{0.f,0.85f,0.f}}}
   })}}
  })}}})}
 };
 ImportedAnimation::Clip parsed;
 Require(parsed.Read(clipJson)&&parsed.sourceScene.has_value(),"Clip::Read must load source_scene");
 const auto slicedJson=ImportedAnimation::Slice(parsed,0.5f,1.5f,"src_scene_slice","SrcSlice");
 ImportedAnimation::Clip sliced;
 Require(sliced.Read(slicedJson)&&sliced.sourceScene.has_value(),"Clip::Slice must preserve source_scene");
 Require(VecDist(sliced.sourceScene->pelvisOrigin,girl.pelvisOrigin)<1e-5f,"Sliced source_scene mismatch");

 // Pair placement calculation
 const auto placed=ComputeSourceSceneRootDelta(guy,*decG);
 Require(placed.active,"Valid same-scene VMD pair must activate SourceScenePlacement");
 // pairScale = 0.5 * (0.852/9 + 0.760/9) = 0.0895556 m/unit
 // dPelvis = (0, +2.55*0.089556, +3.45*0.089556) = (0, +0.2284, +0.3090) m
 // rootDelta = dPelvis - (girlBind - guyBind) = (0, 0.2284 - (-0.114), 0.3090 - (-0.014)) = (0, +0.3424, +0.3230)
 Require(std::abs(placed.pelvisDeltaMeters.y-0.2284f)<0.002f,"Cowgirl pelvis Y delta mismatch");
 Require(std::abs(placed.pelvisDeltaMeters.z-0.3090f)<0.002f,"Cowgirl pelvis Z delta mismatch");
 Require(std::abs(placed.rootDelta.y-0.3424f)<0.002f,"Cowgirl root Y delta must compensate shorter female bind height");
 Require(std::abs(placed.rootDelta.z-0.3230f)<0.002f,"Cowgirl root Z delta mismatch");

 // Arbitrary room-offset invariance: shifting BOTH actors by (+42.5, -18.3, +91.0) cancels to exact 0!
 auto guyShifted=guy,girlShifted=girl;
 guyShifted.pelvisOrigin={guy.pelvisOrigin.x+42.5f,guy.pelvisOrigin.y-18.3f,guy.pelvisOrigin.z+91.0f};
 girlShifted.pelvisOrigin={girl.pelvisOrigin.x+42.5f,girl.pelvisOrigin.y-18.3f,girl.pelvisOrigin.z+91.0f};
 const auto placedShifted=ComputeSourceSceneRootDelta(guyShifted,girlShifted);
 Require(placedShifted.active&&VecDist(placedShifted.rootDelta,placed.rootDelta)<1e-4f,
         "Arbitrary scene/room offset must cancel out identically");

 // Live cross-character bind height compensation (switching to shorter character B with pelvisBindModel.y=0.72)
 BindSnapshot liveB;
 liveB.legHeight=0.68f;
 liveB.pelvisBindLocal={0.f,0.f,0.f};
 liveB.pelvisBindModel={0.f,0.72f,0.015f};
 liveB.hasPelvisBindModel=true;
 liveB.modelRotations["Bip001_Pelvis"]={0,0,0,1};
 const auto placedB=ComputeSourceSceneRootDelta(guy,girl,nullptr,&liveB);
 Require(placedB.active&&placedB.rootDelta.y>placed.rootDelta.y+0.10f,
         "Shorter live female character must lift rootDelta.y so pelvis stays locked onto male");

 // Safety guards: mixed vmd/fbx, identical origin (<1cm), too far (>4.5m)
 auto fbxGirl=girl; fbxGirl.sourceKind="fbx";
 Require(!ComputeSourceSceneRootDelta(guy,fbxGirl).active,"Mixed vmd/fbx must fail closed");
 auto sameOrigin=guy;
 Require(!ComputeSourceSceneRootDelta(guy,sameOrigin).active,"Identical origin (<1cm) must fall back to legacy distance");
 auto farGirl=girl; farGirl.pelvisOrigin.z+=100.f;
 Require(!ComputeSourceSceneRootDelta(guy,farGirl).active,"Unrelated distant scenes (>4.5m) must fail closed");
}

}

int main(){
 try{
  TestBindSnapshotSerializationAndClipSlice();
  TestChainRetargetExactGlobalDelta();
  TestPelvisHeightScaling();
  TestCoreContactAlignment();
  TestMat4AndBindCorrection();
  TestFootSoleBindAndCompensation();
  TestSourceScenePairAlignment();
  std::cout<<"runtime_retarget_tests: ALL PASSED\n";
  return 0;
 }catch(const std::exception& e){
  std::cerr<<"runtime_retarget_tests FAILED: "<<e.what()<<"\n";
  return 1;
 }
}
