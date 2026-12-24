// Runtime Cross-Character Retargeting & Core Contact Point Auto-Alignment (Phase 1).
// Included by diagnostic.cpp after mouth_contact_runtime.inc under the gameplay-thread gate.

Presets::Json EncodeCharacterBindSnapshots(){
 auto data=Presets::Json::object();
 for(const auto& [character,snap]:characterBindSnapshots){
  if(Presets::ValidCharacter(character)&&snap.Valid())data[character]=snap.Encode();
 }
 return data;
}

void ReadCharacterBindSnapshots(const Presets::Json& data){
 if(!data.is_object()||data.size()>512)return;
 for(const auto& [character,val]:data.items()){
  if(!Presets::ValidCharacter(character))continue;
  if(auto snap=RuntimeRetarget::BindSnapshot::Read(val))characterBindSnapshots[character]=std::move(*snap);
 }
}

bool CaptureLiveBindSnapshot(void* modelGo,void* rootTransform,const std::string& character,
                             int actor,const std::vector<Pose::FullBone>& catalog,Pins& pins,
                             const std::map<void*,PoseMath::Quaternion>& heldRotations,
                             const std::map<void*,PoseMath::Vector3>& heldPositions,
                             RuntimeRetarget::BindSnapshot& out,bool& cacheUpdated){
 using namespace RuntimeRetarget;
 out={};
 if(!Living(modelGo)||!Living(rootTransform)||catalog.empty())return false;
 if(!skinnedRenderer.type_object)return false;
 for(auto key:{SharedMesh,MeshBones,BindPoses,LocalToWorld,WorldToLocal}){
  if(!methods[key].resolved.method_info)return false;
 }
 ReferenceMatrix rootInvRef{};
 if(!Value(WorldToLocal,rootTransform,rootInvRef))return false;
 Mat4 rootInverse{};
 std::memcpy(rootInverse.m,rootInvRef.m,sizeof(rootInverse.m));
 if(std::abs(Det3x3(rootInverse))<1e-12)return false;

 // Map every bone in catalog to index and parent index.
 std::map<void*,size_t> ptrToIdx;
 std::vector<int> parentIdx(catalog.size(),-1);
 std::vector<std::string> boneNames(catalog.size());
 for(size_t i=0;i<catalog.size();++i){
  ptrToIdx[catalog[i].bone]=i;
  boneNames[i]=catalog[i].info.name;
 }
 for(size_t i=0;i<catalog.size();++i){
  if(catalog[i].bone==rootTransform)continue;
  void* parent=Call(Parent,catalog[i].bone);
  if(auto it=ptrToIdx.find(parent);it!=ptrToIdx.end())parentIdx[i]=int(it->second);
 }

 // Identify primary Bip001 skeleton branch when multiple skeletons exist.
 std::vector<size_t> bipRoots;
 for(size_t i=0;i<catalog.size();++i){
  if(boneNames[i]=="Bip001")bipRoots.push_back(i);
 }
 std::string primaryBipKey;
 if(bipRoots.size()==1){
  primaryBipKey=catalog[bipRoots.front()].info.key;
 }else if(bipRoots.size()>1){
  for(size_t idx:bipRoots){
   if(IsPrimarySkeletonPath(catalog[idx].info.key,actor)){
    if(!primaryBipKey.empty()){primaryBipKey.clear();break;}
    primaryBipKey=catalog[idx].info.key;
   }
  }
 }
 auto inSecondaryBranch=[&](const std::string& key)->bool{
  if(primaryBipKey.empty()||bipRoots.size()<=1)return false;
  for(size_t idx:bipRoots){
   const auto& branch=catalog[idx].info.key;
   if(branch!=primaryBipKey&&(key==branch||key.starts_with(branch+"/")))return true;
  }
  return false;
 };

 // Collect and rank SkinnedMeshRenderer palettes (non-shadow, most required bones, _body_/lod0 first).
 bool inactive=true;
 void* compArgs[]{skinnedRenderer.type_object,&inactive};
 auto renderers=pins.Keep(Call(Components,modelGo,compArgs));
 int dim=0,rendererCount=0;
 void* lenArgs[]{&dim};
 if(!renderers||!Value(Length,renderers,rendererCount,lenArgs)||rendererCount<1||rendererCount>256)return false;

 auto isRequired=[](const std::string& n)->bool{
  if(n=="Bip001_Pelvis"||n=="Bip001_Spine"||n=="Bip001_Neck"||n=="Bip001_Head")return true;
  for(const char* side:{"Bip001_L_","Bip001_R_"}){
   for(const char* part:{"UpperArm","Forearm","Hand","Thigh","Calf","Foot"}){
    if(n==std::string(side)+part)return true;
   }
  }
  return false;
 };

 struct PaletteEntry {
  void* palette=nullptr;
  void* bind=nullptr;
  int count=0;
  Mat4 rawToModel{};
  Mat4 toModel{};
  std::optional<Mat4> correction;
  std::tuple<int,int,int,int,int> rank;
 };
 std::vector<PaletteEntry> palettes;
 palettes.reserve(size_t(rendererCount));

 for(int i=0;i<rendererCount;++i){
  void* iArgs[]{&i};
  auto renderer=pins.Keep(Call(Item,renderers,iArgs));
  auto mesh=renderer?pins.Keep(Call(SharedMesh,renderer)):nullptr;
  auto palette=renderer?pins.Keep(Call(MeshBones,renderer)):nullptr;
  auto bind=mesh?pins.Keep(Call(BindPoses,mesh)):nullptr;
  if(!palette||!bind)continue;
  int n=0,m=0;
  if(!Value(Length,palette,n,lenArgs)||!Value(Length,bind,m,lenArgs)||n!=m||n<1||n>1200)continue;
  auto transform=pins.Keep(Call(ComponentTransform,renderer));
  ReferenceMatrix rendererWorldRef{};
  if(!transform||!Value(LocalToWorld,transform,rendererWorldRef))continue;
  Mat4 rendererWorld{};
  std::memcpy(rendererWorld.m,rendererWorldRef.m,sizeof(rendererWorld.m));
  if(Det3x3(rendererWorld)<=1e-9)continue;
  const Mat4 rawToModel=MulMat4(rootInverse,rendererWorld);
  if(Det3x3(rawToModel)<=1e-9)continue;

  const auto rendererName=ObjectName(renderer);
  std::string lower=EfmiBridge::Lower(rendererName);
  const bool shadow=IsShadowProxyRendererName(rendererName);
  const bool body=lower.find("_body_")!=std::string::npos||lower.starts_with("body");
  const bool lod0=lower.find("lod0")!=std::string::npos;
  int reqCount=0;
  std::vector<PoseMath::Vector3> samplePositions;
  samplePositions.reserve(size_t(n));
  for(int j=0;j<n;++j){
   void* jArgs[]{&j};
   auto bone=pins.Keep(Call(Item,palette,jArgs));
   auto it=ptrToIdx.find(bone);
   if(it==ptrToIdx.end())continue;
   if(isRequired(boneNames[it->second]))++reqCount;
   ReferenceMatrix invRef{};
   if(!Value(Item,bind,invRef,jArgs))continue;
   Mat4 invBind{},invOfInv{};
   std::memcpy(invBind.m,invRef.m,sizeof(invBind.m));
   if(!InvertAffine(invBind,invOfInv))continue;
   const Mat4 resolved=MulMat4(rawToModel,invOfInv);
   PoseMath::Vector3 p{};PoseMath::Quaternion q{};
   if(ExtractRigidTransform(resolved,p,q))samplePositions.push_back(p);
  }
  if(samplePositions.empty())continue;
  auto corr=DetectBindCorrectionFromPositions(samplePositions);
  PaletteEntry entry;
  entry.palette=palette;
  entry.bind=bind;
  entry.count=n;
  entry.rawToModel=rawToModel;
  entry.correction=corr;
  entry.toModel=corr?MulMat4(*corr,rawToModel):rawToModel;
  entry.rank={shadow?0:1,reqCount,body&&lod0?2:body?1:0,lod0?1:0,n};
  palettes.push_back(entry);
 }
 if(palettes.empty())return false;

 std::stable_sort(palettes.begin(),palettes.end(),[](const PaletteEntry& a,const PaletteEntry& b){return a.rank>b.rank;});

 std::optional<Mat4> primaryRawToModel,primaryCorrection;
 for(const auto& entry:palettes){
  if(entry.correction){primaryRawToModel=entry.rawToModel;primaryCorrection=entry.correction;break;}
 }
 if(primaryCorrection&&primaryRawToModel){
  for(auto& entry:palettes){
   if(!entry.correction&&RelativeRotationDegrees(entry.rawToModel,*primaryRawToModel)<5.0){
    entry.toModel=MulMat4(*primaryCorrection,entry.rawToModel);
   }
  }
 }

 std::vector<Mat4> bindMats(catalog.size(),IdentityMat4());
 std::vector<bool> weighted(catalog.size(),false);
 std::vector<bool> resolved(catalog.size(),false);

 for(const auto& entry:palettes){
  for(int j=0;j<entry.count;++j){
   void* jArgs[]{&j};
   auto bone=pins.Keep(Call(Item,entry.palette,jArgs));
   auto it=ptrToIdx.find(bone);
   if(it==ptrToIdx.end())continue;
   const size_t idx=it->second;
   if(weighted[idx])continue;
   ReferenceMatrix invRef{};
   if(!Value(Item,entry.bind,invRef,jArgs))continue;
   Mat4 invBind{},invOfInv{};
   std::memcpy(invBind.m,invRef.m,sizeof(invBind.m));
   if(!InvertAffine(invBind,invOfInv))continue;
   const Mat4 cand=MulMat4(entry.toModel,invOfInv);
   PoseMath::Vector3 p{};PoseMath::Quaternion q{};
   if(!ExtractRigidTransform(cand,p,q))continue;
   bindMats[idx]=cand;
   weighted[idx]=true;
   resolved[idx]=true;
  }
 }

 // Reconstruct unweighted humanoid drivers from verified rest links or coincident helper children.
 struct VerifiedLink {const char* character;const char* parent;const char* child;PoseMath::Vector3 pos;PoseMath::Quaternion rot;};
 static const VerifiedLink verifiedLinks[]{
  {"chr_0011_seraph","Bip001_Pelvis","Bip001_L_Thigh",{5.2154046e-08f,1.5127063e-07f,.07579997f},{.0010514258f,.99999774f,-.0018385173f,-1.5388357e-06f}},
  {"chr_0011_seraph","Bip001_Pelvis","Bip001_R_Thigh",{-5.2154057e-08f,-6.931424e-08f,-.07579997f},{.0010514258f,.99999774f,.0018385671f,2.2779566e-06f}},
  {"chr_0011_seraph","Bip001_Pelvis","Bip001_Spine",{-.08594471f,.026120916f,-3.5390258e-08f},{-1.404249e-06f,-2.814625e-07f,-.00039866276f,1.f}},
  {"chr_0036_jsspsi","Bip001_L_Thigh","Bip001_L_Thigh_bend_jnt",{0,0,0},{0,0,0,1}},
  {"chr_0036_jsspsi","Bip001_R_Thigh","Bip001_R_Thigh_bend_jnt",{0,0,0},{0,0,0,1}},
  {"chr_0036_jsspsi","Bip001_L_Calf","Bip001_L_Calf_bend_jnt",{0,0,0},{0,0,0,1}},
  {"chr_0036_jsspsi","Bip001_R_Calf","Bip001_R_Calf_bend_jnt",{0,0,0},{0,0,0,1}},
  {"chr_0039_mimino","Bip001_L_UpperArm","Bip001_L_UpperArm_SP_twist_0",{0,0,0},{0,0,0,1}},
  {"chr_0039_mimino","Bip001_R_UpperArm","Bip001_R_UpperArm_SP_twist_0",{0,0,0},{0,0,0,1}},
  {"chr_0040_sweetpie","Bip001_L_UpperArm","Bip001_L_UpperArm_SP_twist_0",{0,0,0},{0,0,0,1}},
  {"chr_0040_sweetpie","Bip001_R_UpperArm","Bip001_R_UpperArm_SP_twist_0",{0,0,0},{0,0,0,1}},
  {"chr_0040_sweetpie","Bip001_L_Thigh","Bip001_L_Thigh_SP_twist_0",{0,0,0},{0,0,0,1}},
  {"chr_0040_sweetpie","Bip001_R_Thigh","Bip001_R_Thigh_SP_twist_0",{0,0,0},{0,0,0,1}},
  {"chr_0040_sweetpie","Bip001_L_Calf","Bip001_L_Calf_SP_twist_0",{0,0,0},{0,0,0,1}},
  {"chr_0040_sweetpie","Bip001_R_Calf","Bip001_R_Calf_SP_twist_0",{0,0,0},{0,0,0,1}}
 };

 for(size_t i=0;i<catalog.size();++i){
  if(weighted[i]||!boneNames[i].starts_with("Bip001")||inSecondaryBranch(catalog[i].info.key))continue;
  std::optional<Mat4> reconstructed;
  bool agrees=true;
  int contributing=0;
  for(size_t c=0;c<catalog.size();++c){
   if(parentIdx[c]!=int(i)||!weighted[c])continue;
   const std::string& childName=boneNames[c];
   Mat4 invLink=IdentityMat4();
   bool matchedVerified=false;
   for(const auto& link:verifiedLinks){
    if(character==link.character&&boneNames[i]==link.parent&&childName==link.child){
     Mat4 linkMat=MakeTransformMat4(link.pos,link.rot);
     InvertAffine(linkMat,invLink);
     matchedVerified=true;
     break;
    }
   }
   if(!matchedVerified){
    if(childName!=boneNames[i]+"_SP_twist_0"&&childName!=boneNames[i]+"_bend_jnt")continue;
    PoseMath::Vector3 lp{};
    if(!Value(LocalPosition,catalog[c].bone,lp)||
       std::abs(lp.x)>5e-4f||std::abs(lp.y)>5e-4f||std::abs(lp.z)>5e-4f)continue;
    ReferenceMatrix dwRef{},cwRef{};
    if(!Value(LocalToWorld,catalog[i].bone,dwRef)||!Value(LocalToWorld,catalog[c].bone,cwRef))continue;
    Mat4 dw{},cw{};
    std::memcpy(dw.m,dwRef.m,sizeof(dw.m));
    std::memcpy(cw.m,cwRef.m,sizeof(cw.m));
    if(RelativeRotationDegrees(dw,cw)>15.0)continue;
   }
   const Mat4 cand=MulMat4(bindMats[c],invLink);
   PoseMath::Vector3 p{};PoseMath::Quaternion q{};
   if(!ExtractRigidTransform(cand,p,q))continue;
   if(!reconstructed)reconstructed=cand;
   else{
    for(int col=0;col<4;++col)
     for(int row=0;row<3;++row)
      agrees&=std::abs(reconstructed->At(row,col)-cand.At(row,col))<=1e-3f;
   }
   ++contributing;
  }
  if(reconstructed&&agrees&&contributing>=(boneNames[i]=="Bip001_Pelvis"?3:1)){
   bindMats[i]=*reconstructed;
   weighted[i]=true;
   resolved[i]=true;
  }
 }

 // Fill unweighted ancestors (e.g. @root, Root, Bip001) top-down using held transforms so
 // they match the exact local orientation ApplyPose holds during playback.
 for(size_t i=0;i<catalog.size();++i){
  if(resolved[i])continue;
  if(catalog[i].bone==rootTransform){
   bindMats[i]=IdentityMat4();
   resolved[i]=true;
   continue;
  }
  PoseMath::Vector3 lp{};
  PoseMath::Quaternion lq{};
  bool hasLocal=false;
  if(auto pit=heldPositions.find(catalog[i].bone);pit!=heldPositions.end()){
   lp=pit->second;
   if(auto rit=heldRotations.find(catalog[i].bone);rit!=heldRotations.end()){lq=rit->second;hasLocal=true;}
   else if(Rotation(catalog[i].bone,lq))hasLocal=true;
  }else if(boneNames[i]=="Bip001"){
   // Unheld Bip001 is animated directly by the clip track (never idle pose).
   // Reading live LocalPosition/Rotation from an idle frame poisons pelvisBindLocal
   // and targetParentRot with 4-8 cm sideways drift and random tilt.
   int pelvisChild=-1;
   for(size_t c=0;c<catalog.size();++c){
    if(parentIdx[c]==int(i)&&weighted[c]&&boneNames[c]=="Bip001_Pelvis"){pelvisChild=int(c);break;}
   }
   PoseMath::Vector3 pelLp{};
   if(pelvisChild>=0&&Value(LocalPosition,catalog[size_t(pelvisChild)].bone,pelLp)&&
      std::sqrt(pelLp.x*pelLp.x+pelLp.y*pelLp.y+pelLp.z*pelLp.z)<0.01f){
    Mat4 pRotMat=IdentityMat4();
    if(parentIdx[i]>=0&&resolved[size_t(parentIdx[i])]){
     pRotMat=bindMats[size_t(parentIdx[i])];
     pRotMat.At(0,3)=0.f;pRotMat.At(1,3)=0.f;pRotMat.At(2,3)=0.f;
    }
    const Mat4 bipRot=MulMat4(pRotMat,MakeTransformMat4({0,0,0},{-0.5f,0.5f,0.5f,0.5f}));
    Mat4 clean=bipRot;
    const auto pelPos=Mat4Position(bindMats[size_t(pelvisChild)]);
    clean.At(0,3)=pelPos.x;clean.At(1,3)=pelPos.y;clean.At(2,3)=pelPos.z;
    bindMats[i]=clean;
    resolved[i]=true;
    continue;
   }
   if(Value(LocalPosition,catalog[i].bone,lp)&&Rotation(catalog[i].bone,lq))hasLocal=true;
  }else if(Value(LocalPosition,catalog[i].bone,lp)&&Rotation(catalog[i].bone,lq)){
   hasLocal=true;
  }
  if(hasLocal&&parentIdx[i]>=0&&resolved[size_t(parentIdx[i])]){
   bindMats[i]=MulMat4(bindMats[size_t(parentIdx[i])],MakeTransformMat4(lp,lq));
   resolved[i]=true;
  }else{
   ReferenceMatrix wRef{};
   if(Value(LocalToWorld,catalog[i].bone,wRef)){
    Mat4 wm{};
    std::memcpy(wm.m,wRef.m,sizeof(wm.m));
    const Mat4 cand=MulMat4(rootInverse,wm);
    PoseMath::Vector3 p{};PoseMath::Quaternion q{};
    if(ExtractRigidTransform(cand,p,q)){
     bindMats[i]=cand;
     resolved[i]=true;
    }
   }
  }
 }

 // Gather unique primary core humanoid bone indices (skip twist/corrective/bend/nub helpers
 // so characters with >120 helper joints like chr_0040_sweetpie never truncate Bip001_Spine*).
 auto isHelperBipBone=[](const std::string& name)->bool{
  const std::string lo=EfmiBridge::Lower(name);
  if(lo.ends_with("nub"))return true;
  if(lo.find("twist")!=std::string::npos)return true;
  if(lo.find("corrective")!=std::string::npos)return true;
  if(lo.find("bend_jnt")!=std::string::npos)return true;
  if(lo.find("_ty_")!=std::string::npos||lo.find("_tz_")!=std::string::npos||lo.find("_tx_")!=std::string::npos)return true;
  return false;
 };
 std::map<std::string,size_t> byName;
 for(size_t i=0;i<catalog.size();++i){
  if(!resolved[i]||boneNames[i]=="@root")continue;
  if(!boneNames[i].starts_with("Bip001")&&boneNames[i]!="Root")continue;
  if(isHelperBipBone(boneNames[i]))continue;
  if(inSecondaryBranch(catalog[i].info.key))continue;
  if(!byName.contains(boneNames[i]))byName[boneNames[i]]=i;
 }

 auto findReq=[&](const std::string& name,PoseMath::Vector3& pos)->bool{
  auto it=byName.find(name);
  if(it==byName.end()||!weighted[it->second])return false;
  pos=Mat4Position(bindMats[it->second]);
  return PoseMath::Finite(pos);
 };

 PoseMath::Vector3 pelvisPos{},lFootPos{},rFootPos{};
 if(!findReq("Bip001_Pelvis",pelvisPos)||!findReq("Bip001_L_Foot",lFootPos)||!findReq("Bip001_R_Foot",rFootPos))
  return false;

 const float lLen=Handshake::Length(Handshake::Sub(pelvisPos,lFootPos));
 const float rLen=Handshake::Length(Handshake::Sub(pelvisPos,rFootPos));
 out.legHeight=0.5f*(lLen+rLen);
 if(!std::isfinite(out.legHeight)||out.legHeight<0.1f||out.legHeight>3.0f)return false;
 out.pelvisBindModel=pelvisPos;
 out.hasPelvisBindModel=true;

 // Pelvis bind local position relative to its immediate parent (e.g. Bip001).
 const size_t pelvisIdx=byName.at("Bip001_Pelvis");
 if(parentIdx[pelvisIdx]>=0&&resolved[size_t(parentIdx[pelvisIdx])]&&boneNames[size_t(parentIdx[pelvisIdx])]!="@root"){
  Mat4 invParent{};
  if(InvertAffine(bindMats[size_t(parentIdx[pelvisIdx])],invParent)){
   out.pelvisBindLocal=Mat4Position(MulMat4(invParent,bindMats[pelvisIdx]));
  }else{
   out.pelvisBindLocal=pelvisPos;
  }
 }else{
  out.pelvisBindLocal=pelvisPos;
 }

 // Capture bind-pose foot outsole height & sagittal pitch so cross-character footjob
 // automatically compensates high-heel vs flat-boot sole plane clearance/pitch.
 float soleYSum=0.f,solePitchSum=0.f;
 int soleCount=0;
 for(const auto& [fName,tName]:std::array<std::pair<const char*,const char*>,2>{
      {{"Bip001_L_Foot","Bip001_L_Toe0"},{"Bip001_R_Foot","Bip001_R_Toe0"}}}){
  auto fIt=byName.find(fName),tIt=byName.find(tName);
  if(fIt==byName.end()||tIt==byName.end())continue;
  PoseMath::Vector3 fp{},tp{};
  PoseMath::Quaternion fq{},tq{};
  if(!ExtractRigidTransform(bindMats[fIt->second],fp,fq)||!ExtractRigidTransform(bindMats[tIt->second],tp,tq))continue;
  float sy=0.f,sp=0.f;
  if(ComputeSingleFootBindSole(fp,tp,fq,sy,sp)){
   soleYSum+=sy;
   solePitchSum+=sp;
   ++soleCount;
  }
 }
 if(soleCount>0){
  out.hasFootSole=true;
  out.footSoleBindY=soleYSum/float(soleCount);
  out.footSoleBindPitchDeg=solePitchSum/float(soleCount);
 }

 // Store compact bind rotations + parent names (cap 240 core bones).
 for(const auto& [name,idx]:byName){
  if(out.modelRotations.size()>=240)break;
  PoseMath::Vector3 p{};PoseMath::Quaternion q{};
  if(!ExtractRigidTransform(bindMats[idx],p,q))continue;
  out.modelRotations[name]=q;
  if(parentIdx[idx]>=0){
   const std::string& pName=boneNames[size_t(parentIdx[idx])];
   if(!pName.empty()&&pName!="@root")out.parents[name]=pName;
  }
 }
 if(!out.Valid())return false;

 if(Presets::ValidCharacter(character)){
  auto existing=characterBindSnapshots.find(character);
  const bool missingCore=existing!=characterBindSnapshots.end()&&
   (!existing->second.modelRotations.contains("Bip001_Spine")||
    !existing->second.modelRotations.contains("Bip001_Spine1")||
    !existing->second.modelRotations.contains("Bip001_Spine2"));
  const bool hasCore=out.modelRotations.contains("Bip001_Spine2");
  const bool poisonedPelvis=existing!=characterBindSnapshots.end()&&
   Handshake::Length(existing->second.pelvisBindLocal)>0.005f&&
   Handshake::Length(out.pelvisBindLocal)<=0.005f;
  if(existing==characterBindSnapshots.end()||
     poisonedPelvis||
     (missingCore&&hasCore)||
     (!existing->second.hasFootSole&&out.hasFootSole)||
     existing->second.modelRotations.size()>115){
   characterBindSnapshots[character]=out;
   cacheUpdated=true;
  }
 }
 return true;
}

std::string ContactSiteForAttachment(MouthContact::Attachment target){
 using enum MouthContact::Attachment;
 switch(target){
 case Mouth:return "mouth";
 case Chest:return "chest";
 case Foot:return "foot";
 case Armpit:return "armpit";
 case LeftHand:return "left_hand";
 case RightHand:return "right_hand";
 case Pelvis:
 case Off:
 default:return "pelvis";
 }
}

bool ReadActorCoreContactPoint(int actor,const std::string& site,int& ioSide,
                               const PoseMath::Vector3* probeHint,
                               const Presets::Attachments& settings,
                               PoseMath::Vector3& outPoint){
 using namespace MouthContact;
 if(!pose.pins)return false;
 void* root=actor==0?pose.root:pose.reverse.root;
 void* model=actor==0?pose.model:pose.targetModel;
 if(!Living(root)||!Living(model))return false;

 Pins pins;
 std::vector<Pose::FullBone> localBones;
 const std::vector<Pose::FullBone>* boneSource=nullptr;
 if(!pose.fullBones.empty()){
  localBones.reserve(pose.fullBones.size());
  for(const auto& b:pose.fullBones)if(b.info.actor==actor&&Living(b.bone))localBones.push_back(b);
  if(!localBones.empty())boneSource=&localBones;
 }
 if(!boneSource){
  if(!WalkBones(root,actor,pins,localBones))return false;
  boneSource=&localBones;
 }
 const auto& bones=*boneSource;

 const auto findLower=[&](std::string_view lowerName)->void*{
  void* found=nullptr;
  for(const auto& b:bones){
   if(EfmiBridge::Lower(b.info.name)==lowerName){
    if(found&&found!=b.bone)return nullptr;
    found=b.bone;
   }
  }
  return found;
 };
 const auto findFirstLower=[&](std::string_view lowerName)->void*{
  for(const auto& b:bones){
   if(EfmiBridge::Lower(b.info.name)==lowerName)return b.bone;
  }
  return nullptr;
 };

 PoseMath::Quaternion bodyRot{};
 if(!Value(WorldRotation,root,bodyRot)||!PoseMath::Normalize(bodyRot))return false;
 const Vector3 bodyForward=PoseMath::Rotate(bodyRot,{0,0,1});

 auto readPelvisAnchor=[&]()->bool{
  void* lThigh=findLower("bip001_l_thigh");
  void* rThigh=findLower("bip001_r_thigh");
  void* spine=findLower("bip001_spine");
  Vector3 lp{},rp{},sp{};
  if(lThigh&&rThigh&&spine&&Value(Position,lThigh,lp)&&Value(Position,rThigh,rp)&&Value(Position,spine,sp)){
   if(PelvicAnchor(lp,rp,sp,bodyForward,outPoint)&&Finite(outPoint))return true;
  }
  void* pelvis=findLower("bip001_pelvis");
  if(pelvis&&Value(Position,pelvis,outPoint)&&Finite(outPoint))return true;
  return false;
 };

 if(actor==0||site=="pelvis")return readPelvisAnchor();

 if(site=="mouth"){
  void* head=findLower("bip001_head");
  void* neck=findLower("bip001_neck");
  void* lipUp=findFirstLower("lipmupjoint");
  void* lipDn=findFirstLower("lipmdnjoint");
  Vector3 headPos{},neckPos{};
  if(!head||!Value(Position,head,headPos)||!Finite(headPos))return false;
  Vector3 upPos{},dnPos{};
  if(lipUp&&lipDn&&Value(Position,lipUp,upPos)&&Value(Position,lipDn,dnPos)&&Finite(upPos)&&Finite(dnPos)){
   const Vector3 mid=PoseMath::Lerp(upPos,dnPos,0.5f);
   if(MouthContact::Length(Subtract(mid,headPos))<=0.25f){outPoint=mid;return true;}
  }
  if(neck&&Value(Position,neck,neckPos)&&Finite(neckPos)){
   Vector3 up=Subtract(headPos,neckPos);
   if(Normalize(up)){
    Vector3 fwd=Subtract(bodyForward,Scale(up,Dot(bodyForward,up)));
    if(Normalize(fwd)){
     outPoint=Add(headPos,Subtract(Scale(fwd,0.09f),Scale(up,0.045f)));
     return Finite(outPoint);
    }
   }
  }
  outPoint=headPos;
  return Finite(outPoint);
 }

 if(site=="chest"){
  const std::string targetId=Presets::Identity(ObjectName(model));
  void* cL=nullptr,*cR=nullptr,*cP=nullptr,*cH=nullptr;
  if(FindChestAnchorBones(targetId,bones,pins,cL,cR,cP,cH)){
   Vector3 pL{},pR{},pP{},pH{};
   if(Value(Position,cL,pL)&&Value(Position,cR,pR)&&Value(Position,cP,pP)&&Value(Position,cH,pH)&&
      ComputeChestCleavageAnchor(cL,cR,cP,pL,pR,pP,pH,bodyForward,outPoint)&&Finite(outPoint))
    return true;
  }
  void* sp=findLower("bip001_spine2");
  if(!sp)sp=findLower("bip001_spine1");
  Vector3 spPos{};
  if(sp&&Value(Position,sp,spPos)&&Finite(spPos)){
   outPoint=Add(spPos,Scale(bodyForward,0.11f));
   return Finite(outPoint);
  }
  return readPelvisAnchor();
 }

 if(site=="foot"){
  void* fL=findFirstLower("bip001_l_foot");
  void* tL=findFirstLower("bip001_l_toe0");
  void* cL=findFirstLower("bip001_l_calf");
  void* fR=findFirstLower("bip001_r_foot");
  void* tR=findFirstLower("bip001_r_toe0");
  void* cR=findFirstLower("bip001_r_calf");
  Vector3 fl{},tl{},cl{},fr{},tr{},cr{};
  PoseMath::Quaternion rl{},rr{};
  const bool hasL=fL&&tL&&Value(Position,fL,fl)&&Value(Position,tL,tl);
  const bool hasCL=hasL&&cL&&Value(Position,cL,cl);
  const bool hasRL=hasL&&Value(WorldRotation,fL,rl)&&PoseMath::Normalize(rl);
  const bool hasR=fR&&tR&&Value(Position,fR,fr)&&Value(Position,tR,tr);
  const bool hasCR=hasR&&cR&&Value(Position,cR,cr);
  const bool hasRR=hasR&&Value(WorldRotation,fR,rr)&&PoseMath::Normalize(rr);
  FootGeometry geom{};
  if(BuildFootGeometry(hasL,fl,tl,hasCL,cl,hasR,fr,tr,hasCR,cr,
                       probeHint!=nullptr,probeHint?*probeHint:Vector3{},
                       ioSide,settings.footMode,{},settings.footClearanceCm*0.01f,
                       geom,settings.footRotDeg,hasRL,rl,hasRR,rr,{})){
   outPoint=geom.anchor;
   return Finite(outPoint);
  }
  return readPelvisAnchor();
 }

 if(site=="armpit"){
  void* uL=findFirstLower("bip001_l_upperarm");
  void* uR=findFirstLower("bip001_r_upperarm");
  void* sp=findFirstLower("bip001_spine2");
  if(!sp)sp=findFirstLower("bip001_spine1");
  void* head=findFirstLower("bip001_head");
  Vector3 pUL{},pUR{},pSp{},pH{};
  if(uL&&uR&&sp&&head&&Value(Position,uL,pUL)&&Value(Position,uR,pUR)&&
     Value(Position,sp,pSp)&&Value(Position,head,pH)&&
     ArmpitAnchor(pUL,pUR,pSp,pH,bodyForward,probeHint!=nullptr,probeHint?*probeHint:Vector3{},
                  ioSide,outPoint)&&Finite(outPoint))
   return true;
  return readPelvisAnchor();
 }

 if(site=="left_hand"||site=="right_hand"){
  const bool left=site=="left_hand";
  const std::string pfx=left?"bip001_l_":"bip001_r_";
  void* hand=findLower(pfx+"hand");
  void* mid=findLower(pfx+"finger2");
  Vector3 hp{},mp{};
  if(hand&&mid&&Value(Position,hand,hp)&&Value(Position,mid,mp)){
   outPoint=PalmAnchor(hp,mp);
   return Finite(outPoint);
  }
  if(hand&&Value(Position,hand,hp)){outPoint=hp;return Finite(outPoint);}
  return readPelvisAnchor();
 }

 return readPelvisAnchor();
}

bool CaptureCurrentContactAlignmentDirect(const Presets::Entry& entry,RuntimeRetarget::ContactAlignment& out){
 out={};
 if(!pose.pins||pose.mode!=Mode::Custom||!pose.clip)return false;
 if(!Living(pose.root)||!Living(pose.reverse.root)||!Living(pose.model)||!Living(pose.targetModel))return false;
 auto settings=AttachmentSettings(entry);
 settings.footClearanceCm=EffectiveFootClearanceCm(settings.footClearanceCm);
 settings.footRotDeg=EffectiveFootRotDeg(settings.footRotDeg);
 const std::string site=ContactSiteForAttachment(settings.target);
 PoseMath::Quaternion mainRot{};
 if(!Value(WorldRotation,pose.root,mainRot)||!PoseMath::Normalize(mainRot))return false;
 PoseMath::Vector3 p0{},p1{};
 int dummySide=0;
 if(!ReadActorCoreContactPoint(0,"pelvis",dummySide,nullptr,settings,p0))return false;
 int side=0;
 if(site=="foot")side=mouthContact.footActiveSide;
 else if(site=="armpit")side=mouthContact.armpitActiveSide;
 if(!ReadActorCoreContactPoint(1,site,side,&p0,settings,p1))return false;

 out.version=(site=="chest")?3:2;
 out.site=site;
 out.refVector=RuntimeRetarget::MeasureRelativeContactVector(p0,p1,mainRot);
 out.refPartnerTime=std::clamp(pose.clipTime,0.f,pose.clip->duration);
 out.refMainTime=pose.controlledClip?std::clamp(pose.mainTime,0.f,pose.controlledClip->duration):0.f;
 out.side=std::clamp(side,-1,1);
 out.sourceControlled=Presets::Identity(ObjectName(pose.model));
 out.sourceTarget=Presets::Identity(ObjectName(pose.targetModel));
 return out.Valid();
}

// Runs on Unity main thread inside PumpPose immediately after ApplyPose + ApplyBoneLayer +
// ApplySupport + ApplyManagerMotion, guaranteeing the snapshot reflects the true animated pose
// (never Unity Animator's mid-frame standing idle pose).
void UpdateLiveContactSnapshot(){
 if(!pose.pins||pose.mode!=Mode::Custom||!pose.clip||groupMainModel){
  pose.liveContactValid=false;
  return;
 }
 RuntimeRetarget::ContactAlignment snap{};
 if(CaptureCurrentContactAlignmentDirect(workflow.draft,snap)){
  pose.liveContact=std::move(snap);
  pose.liveContactValid=true;
 }
}

bool CaptureCurrentContactAlignment(const Presets::Entry& entry,RuntimeRetarget::ContactAlignment& out){
 out={};
 if(!pose.pins||pose.mode!=Mode::Custom||!pose.clip)return false;
 if(GetCurrentThreadId()==unityThread)return CaptureCurrentContactAlignmentDirect(entry,out);
 // Overlay / Web UI thread: never read Unity transforms mid-frame (Animator may have reset
 // bones to idle pose before TailLateTick). Use the main-thread post-pose snapshot instead.
 if(pose.liveContactValid&&pose.liveContact.Valid()){
  const std::string wantSite=ContactSiteForAttachment(AttachmentSettings(entry).target);
  if(pose.liveContact.site==wantSite){
   out=pose.liveContact;
   return true;
  }
 }
 return false;
}

void ComputeAutoContactOffset(){
 pose.autoContactOffsetCm={0.f,0.f,0.f};
 pose.autoContactActive=false;
 pose.autoFootClearanceDeltaCm=0.f;
 pose.autoFootPitchDeltaDeg=0.f;
 pose.autoFootSoleActive=false;
 pose.liveContactValid=false;
 if(!pose.pins||pose.mode!=Mode::Custom||!pose.clip)return;
 if(!Living(pose.root)||!Living(pose.reverse.root)||!Living(pose.model)||!Living(pose.targetModel))return;

 const std::string curControlled=Presets::Identity(ObjectName(pose.model));
 const std::string curTarget=Presets::Identity(ObjectName(pose.targetModel));

 const auto minVersion=[](const std::string& site)->int{return site=="chest"?3:2;};
 const bool needsUpgrade=!pose.contactAlignment||pose.contactAlignment->version<minVersion(pose.contactAlignment->site);

 // Auto-backfill legacy paired animations when played on their original calibrated pair.
 if(needsUpgrade){
  if(!groupMainModel&&!pose.contactPairId.empty()){
   if(auto* pair=pairedAnimations.Find(pose.contactPairId)){
    const bool matchesBase=(pair->base.controlled==curControlled&&pair->original==curTarget);
    const bool untouchedBase=(!calibrationMode||boneTarget.Encode()==pair->base.bones.Encode());
    const bool baseNeedsUpgrade=!pair->base.contactAlignment||
     pair->base.contactAlignment->version<minVersion(pair->base.contactAlignment->site);
    if(matchesBase&&untouchedBase&&baseNeedsUpgrade){
     const float savedClipTime=pose.clipTime,savedMainTime=pose.mainTime;
     const bool savedScrub=pose.scrubbing,savedMainScrub=pose.mainScrubbing;
     const unsigned savedLoop=pose.loopCount;
     pose.clipTime=0.f;pose.mainTime=0.f;pose.scrubbing=true;pose.mainScrubbing=true;
     ApplyPose(0.f);
     if(pose.pins){
      ApplyBoneLayer();
      if(pose.support.mode!="none")ApplySupport();
      if(pose.mainSupport.mode!="none")ApplySupport(0);
      RuntimeRetarget::ContactAlignment ca{};
      if(CaptureCurrentContactAlignmentDirect(pair->base,ca)){
       pair->base.contactAlignment=ca;
       if(auto vit=pair->variants.find(pair->original);vit!=pair->variants.end())vit->second.contactAlignment=ca;
       if(workflow.draft.pairId==pair->id&&workflow.draft.target==pair->original)workflow.draft.contactAlignment=ca;
       SavePanelSettings();
       Log("AutoContactAlign: backfilled v"+std::to_string(ca.version)+" pair="+pair->id+" site="+ca.site+" role="+curTarget);
      }
      RemoveBoneLayer(true);
      pose.managerContactReady[0]=pose.managerContactReady[1]=false;
     }
     if(pose.pins){
      pose.clipTime=savedClipTime;pose.mainTime=savedMainTime;
      pose.scrubbing=savedScrub;pose.mainScrubbing=savedMainScrub;pose.loopCount=savedLoop;
     }
    }
   }
  }
  return;
 }

 const auto& ca=*pose.contactAlignment;
 if(!ca.Valid()||ca.version<minVersion(ca.site))return;
 const bool sameTarget=(ca.sourceTarget==curTarget);
 const bool sameControlled=(ca.sourceControlled.empty()||ca.sourceControlled==curControlled);
 if(sameTarget&&sameControlled)return;

 // Compute cross-character foot outsole clearance & pitch compensation from bind snapshots
 // (e.g. switching from high heels to flat boots snaps the sole plane flush to the new outsole).
 if(!sameTarget&&ca.site=="foot"){
  const RuntimeRetarget::BindSnapshot* srcBind=nullptr;
  if(auto sit=characterBindSnapshots.find(ca.sourceTarget);sit!=characterBindSnapshots.end()&&sit->second.hasFootSole)
   srcBind=&sit->second;
  else if(pose.clip->bindSnapshot&&pose.clip->bindSnapshot->hasFootSole&&pose.clip->targetCharacter==ca.sourceTarget)
   srcBind=&*pose.clip->bindSnapshot;
  const RuntimeRetarget::BindSnapshot* dstBind=nullptr;
  if(auto dit=characterBindSnapshots.find(curTarget);dit!=characterBindSnapshots.end()&&dit->second.hasFootSole)
   dstBind=&dit->second;
  if(srcBind&&dstBind){
   float dClearCm=0.f,dPitchDeg=0.f;
   if(RuntimeRetarget::ComputeFootSoleCompensation(*srcBind,*dstBind,dClearCm,dPitchDeg)){
    pose.autoFootClearanceDeltaCm=dClearCm;
    pose.autoFootPitchDeltaDeg=dPitchDeg;
    pose.autoFootSoleActive=true;
    char fBuf[256]{};
    std::snprintf(fBuf,sizeof(fBuf),
     "AutoFootSole: src=%s (y=%.2fcm) -> dst=%s (y=%.2fcm) clear_delta_cm=%.2f pitch_delta_deg=%.2f",
     ca.sourceTarget.c_str(),double(srcBind->footSoleBindY*100.f),
     curTarget.c_str(),double(dstBind->footSoleBindY*100.f),
     double(dClearCm),double(dPitchDeg));
    Log(fBuf);
   }
  }else{
   char fBuf[256]{};
   std::snprintf(fBuf,sizeof(fBuf),
    "AutoFootSole: skipped src=%s(has=%d) -> dst=%s(has=%d)",
    ca.sourceTarget.c_str(),srcBind?1:0,curTarget.c_str(),dstBind?1:0);
   Log(fBuf);
  }
 }

 // Evaluate the animation at the recorded reference timestamp (dt=0, blend=1) with base layout
 // to measure the exact contact discrepancy between Character A and live Character B.
 const float savedClipTime=pose.clipTime,savedMainTime=pose.mainTime;
 const bool savedScrub=pose.scrubbing,savedMainScrub=pose.mainScrubbing;
 const unsigned savedLoop=pose.loopCount;
 pose.clipTime=std::clamp(ca.refPartnerTime,0.f,pose.clip->duration);
 if(pose.controlledClip)pose.mainTime=std::clamp(ca.refMainTime,0.f,pose.controlledClip->duration);
 pose.scrubbing=true;
 pose.mainScrubbing=true;

 ApplyPose(0.f);
 if(pose.pins){
  ApplyBoneLayer();
  if(pose.support.mode!="none")ApplySupport();
  if(pose.mainSupport.mode!="none")ApplySupport(0);
  PoseMath::Quaternion mainRot{};
  PoseMath::Vector3 p0{},p1{};
  Presets::Attachments evalSettings;
  evalSettings.footMode=mouthContact.footMode;
  evalSettings.footClearanceCm=EffectiveFootClearanceCm(mouthContact.footClearanceCm);
  evalSettings.footRotDeg=EffectiveFootRotDeg(mouthContact.footRotDeg);
  int dummySide=0;
  int evalSide=ca.side;
  if(Value(WorldRotation,pose.root,mainRot)&&PoseMath::Normalize(mainRot)&&
     ReadActorCoreContactPoint(0,"pelvis",dummySide,nullptr,evalSettings,p0)&&
     ReadActorCoreContactPoint(1,ca.site,evalSide,&p0,evalSettings,p1)){
   pose.autoContactOffsetCm=RuntimeRetarget::ComputeAutoRootOffsetCm(ca.refVector,p0,p1,mainRot,120.f);
   pose.autoContactActive=true;
   char buf[256]{};
   std::snprintf(buf,sizeof(buf),
    "AutoContactAlign: site=%s src=%s -> dst=%s t=%.2f delta_cm=(%.2f, %.2f, %.2f)",
    ca.site.c_str(),ca.sourceTarget.c_str(),curTarget.c_str(),double(ca.refPartnerTime),
    double(pose.autoContactOffsetCm[0]),double(pose.autoContactOffsetCm[1]),double(pose.autoContactOffsetCm[2]));
   Log(buf);
  }
  RemoveBoneLayer(true);
  pose.managerContactReady[0]=pose.managerContactReady[1]=false;
 }
 if(pose.pins){
  pose.clipTime=savedClipTime;
  pose.mainTime=savedMainTime;
  pose.scrubbing=savedScrub;
  pose.mainScrubbing=savedMainScrub;
  pose.loopCount=savedLoop;
 }
}
