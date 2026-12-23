#pragma once
#include "pose_math.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace RuntimeRetarget {
using Json = nlohmann::json;

// Column-major 4x4 matrix matching Unity Matrix4x4 memory layout (m[col*4 + row]).
struct Mat4 {
 float m[16]{
  1,0,0,0,
  0,1,0,0,
  0,0,1,0,
  0,0,0,1
 };
 float& At(int row,int col){return m[col*4+row];}
 float At(int row,int col)const{return m[col*4+row];}
};

inline Mat4 IdentityMat4(){return Mat4{};}

inline Mat4 MulMat4(const Mat4& a,const Mat4& b){
 Mat4 r{};
 for(int c=0;c<4;++c){
  for(int row=0;row<4;++row){
   double sum=0.0;
   for(int k=0;k<4;++k)sum+=double(a.At(row,k))*double(b.At(k,c));
   r.At(row,c)=float(sum);
  }
 }
 return r;
}

inline double Det3x3(const Mat4& m){
 const auto a=[&](int r,int c){return double(m.At(r,c));};
 return a(0,0)*(a(1,1)*a(2,2)-a(1,2)*a(2,1))
      - a(0,1)*(a(1,0)*a(2,2)-a(1,2)*a(2,0))
      + a(0,2)*(a(1,0)*a(2,1)-a(1,1)*a(2,0));
}

inline bool InvertAffine(const Mat4& m,Mat4& out){
 const double det=Det3x3(m);
 if(!std::isfinite(det)||std::abs(det)<1e-12)return false;
 const double invDet=1.0/det;
 const auto a=[&](int r,int c){return double(m.At(r,c));};
 double r00=(a(1,1)*a(2,2)-a(1,2)*a(2,1))*invDet;
 double r01=(a(0,2)*a(2,1)-a(0,1)*a(2,2))*invDet;
 double r02=(a(0,1)*a(1,2)-a(0,2)*a(1,1))*invDet;
 double r10=(a(1,2)*a(2,0)-a(1,0)*a(2,2))*invDet;
 double r11=(a(0,0)*a(2,2)-a(0,2)*a(2,0))*invDet;
 double r12=(a(0,2)*a(1,0)-a(0,0)*a(1,2))*invDet;
 double r20=(a(1,0)*a(2,1)-a(1,1)*a(2,0))*invDet;
 double r21=(a(0,1)*a(2,0)-a(0,0)*a(2,1))*invDet;
 double r22=(a(0,0)*a(1,1)-a(0,1)*a(1,0))*invDet;
 const double tx=a(0,3),ty=a(1,3),tz=a(2,3);
 out=Mat4{};
 out.At(0,0)=float(r00); out.At(0,1)=float(r01); out.At(0,2)=float(r02);
 out.At(1,0)=float(r10); out.At(1,1)=float(r11); out.At(1,2)=float(r12);
 out.At(2,0)=float(r20); out.At(2,1)=float(r21); out.At(2,2)=float(r22);
 out.At(0,3)=float(-(r00*tx+r01*ty+r02*tz));
 out.At(1,3)=float(-(r10*tx+r11*ty+r12*tz));
 out.At(2,3)=float(-(r20*tx+r21*ty+r22*tz));
 out.At(3,0)=0.f; out.At(3,1)=0.f; out.At(3,2)=0.f; out.At(3,3)=1.f;
 for(float v:out.m)if(!std::isfinite(v))return false;
 return true;
}

inline Mat4 MakeTransformMat4(PoseMath::Vector3 pos,PoseMath::Quaternion q){
 PoseMath::Normalize(q);
 const double xx=double(q.x)*q.x,yy=double(q.y)*q.y,zz=double(q.z)*q.z;
 const double xy=double(q.x)*q.y,xz=double(q.x)*q.z,yz=double(q.y)*q.z;
 const double wx=double(q.w)*q.x,wy=double(q.w)*q.y,wz=double(q.w)*q.z;
 Mat4 out{};
 out.At(0,0)=float(1.0-2.0*(yy+zz)); out.At(0,1)=float(2.0*(xy-wz));     out.At(0,2)=float(2.0*(xz+wy));     out.At(0,3)=pos.x;
 out.At(1,0)=float(2.0*(xy+wz));     out.At(1,1)=float(1.0-2.0*(xx+zz)); out.At(1,2)=float(2.0*(yz-wx));     out.At(1,3)=pos.y;
 out.At(2,0)=float(2.0*(xz-wy));     out.At(2,1)=float(2.0*(yz+wx));     out.At(2,2)=float(1.0-2.0*(xx+yy)); out.At(2,3)=pos.z;
 out.At(3,0)=0.f; out.At(3,1)=0.f; out.At(3,2)=0.f; out.At(3,3)=1.f;
 return out;
}

inline Mat4 MakeRotX90Mat4(bool negative){
 Mat4 m{};
 m.At(0,0)=1.f; m.At(0,1)=0.f;                m.At(0,2)=0.f;
 m.At(1,0)=0.f; m.At(1,1)=0.f;                m.At(1,2)=negative?1.f:-1.f;
 m.At(2,0)=0.f; m.At(2,1)=negative?-1.f:1.f;  m.At(2,2)=0.f;
 return m;
}

inline PoseMath::Vector3 Mat4Position(const Mat4& m){
 return {m.At(0,3),m.At(1,3),m.At(2,3)};
}

// Extract rigid rotation quaternion from an affine similarity matrix (positive det, uniform scale).
inline bool ExtractRigidTransform(const Mat4& m,PoseMath::Vector3& pos,PoseMath::Quaternion& rot,float* outScale=nullptr){
 const double det=Det3x3(m);
 if(!std::isfinite(det)||det<=1e-9)return false;
 const auto colLen=[&](int c){
  const double x=m.At(0,c),y=m.At(1,c),z=m.At(2,c);
  return std::sqrt(x*x+y*y+z*z);
 };
 const double sx=colLen(0),sy=colLen(1),sz=colLen(2);
 const auto [low,high]=std::minmax({sx,sy,sz});
 if(!std::isfinite(high)||high<=1e-7||high-low>0.05*high)return false;
 pos=Mat4Position(m);
 if(!PoseMath::Finite(pos))return false;
 const double r00=double(m.At(0,0))/sx,r01=double(m.At(0,1))/sy,r02=double(m.At(0,2))/sz;
 const double r10=double(m.At(1,0))/sx,r11=double(m.At(1,1))/sy,r12=double(m.At(1,2))/sz;
 const double r20=double(m.At(2,0))/sx,r21=double(m.At(2,1))/sy,r22=double(m.At(2,2))/sz;
 const double trace=r00+r11+r22;
 double qx=0,qy=0,qz=0,qw=1;
 if(trace>0.0){
  const double s=std::sqrt(trace+1.0)*2.0;
  qw=0.25*s;
  qx=(r21-r12)/s;
  qy=(r02-r20)/s;
  qz=(r10-r01)/s;
 }else if(r00>r11&&r00>r22){
  const double s=std::sqrt(1.0+r00-r11-r22)*2.0;
  qw=(r21-r12)/s;
  qx=0.25*s;
  qy=(r01+r10)/s;
  qz=(r02+r20)/s;
 }else if(r11>r22){
  const double s=std::sqrt(1.0+r11-r00-r22)*2.0;
  qw=(r02-r20)/s;
  qx=(r01+r10)/s;
  qy=0.25*s;
  qz=(r12+r21)/s;
 }else{
  const double s=std::sqrt(1.0+r22-r00-r11)*2.0;
  qw=(r10-r01)/s;
  qx=(r02+r20)/s;
  qy=(r12+r21)/s;
  qz=0.25*s;
 }
 rot={float(qx),float(qy),float(qz),float(qw)};
 if(!PoseMath::Normalize(rot))return false;
 if(outScale)*outScale=float((sx+sy+sz)/3.0);
 return true;
}

inline double RelativeRotationDegrees(const Mat4& a,const Mat4& b){
 PoseMath::Vector3 pa{},pb{};
 PoseMath::Quaternion qa{},qb{};
 if(!ExtractRigidTransform(a,pa,qa)||!ExtractRigidTransform(b,pb,qb))return 180.0;
 const double dot=std::clamp(std::abs(double(qa.x)*qb.x+double(qa.y)*qb.y+double(qa.z)*qb.z+double(qa.w)*qb.w),0.0,1.0);
 return 2.0*std::acos(dot)*57.29577951308232;
}

// Detect Z-up vs Y-up mesh bind-pose orientation from bone positions in raw model space.
inline std::optional<Mat4> DetectBindCorrectionFromPositions(const std::vector<PoseMath::Vector3>& positions){
 if(positions.empty())return std::nullopt;
 double sumY=0,sumZ=0;
 double minY=std::numeric_limits<double>::infinity(),maxY=-minY;
 double minZ=minY,maxZ=maxY;
 size_t count=0;
 for(const auto& p:positions){
  if(!PoseMath::Finite(p))continue;
  sumY+=p.y; sumZ+=p.z;
  minY=std::min(minY,double(p.y)); maxY=std::max(maxY,double(p.y));
  minZ=std::min(minZ,double(p.z)); maxZ=std::max(maxZ,double(p.z));
  ++count;
 }
 if(!count)return std::nullopt;
 const double avgY=sumY/double(count),avgZ=sumZ/double(count);
 const double spanY=maxY-minY,spanZ=maxZ-minZ;
 if((avgY>0.35&&std::abs(avgZ)<0.35&&avgY>std::abs(avgZ)*2.0)||
    (spanY>0.35&&spanY>spanZ*2.0&&avgY>0.2))
  return IdentityMat4();
 if((avgZ>0.35&&std::abs(avgY)<0.35&&avgZ>std::abs(avgY)*2.0)||
    (spanZ>0.35&&spanZ>spanY*2.0&&avgZ>0.2))
  return MakeRotX90Mat4(true);
 if((avgZ<-0.35&&std::abs(avgY)<0.35&&-avgZ>std::abs(avgY)*2.0)||
    (spanZ>0.35&&spanZ>spanY*2.0&&avgZ<-0.2))
  return MakeRotX90Mat4(false);
 return std::nullopt;
}

// Compact source skeleton bind snapshot stored inside imported animation clips
// and cached per character for runtime cross-character retargeting.
struct BindSnapshot {
 float legHeight=0.f;
 PoseMath::Vector3 pelvisBindLocal{};
 bool hasPelvisBindModel=false;
 PoseMath::Vector3 pelvisBindModel{};
 bool hasFootSole=false;
 float footSoleBindY=0.f;        // Bind-pose height (m) of ComputeFootSoleFrame().center above ground y=0
 float footSoleBindPitchDeg=0.f; // Bind-pose pitch (deg) to align soleOut to ground normal (0,-1,0)
 std::map<std::string,PoseMath::Quaternion> modelRotations;
 std::map<std::string,std::string> parents;

 bool Valid()const{
  return std::isfinite(legHeight)&&legHeight>=0.1f&&legHeight<=3.0f&&
         PoseMath::Finite(pelvisBindLocal)&&
         modelRotations.contains("Bip001_Pelvis");
 }

 Json Encode()const{
  Json bones=Json::object();
  for(const auto& [name,q]:modelRotations){
   Json entry{{"q",{q.x,q.y,q.z,q.w}}};
   if(auto pit=parents.find(name);pit!=parents.end()&&!pit->second.empty())
    entry["p"]=pit->second;
   bones[name]=std::move(entry);
  }
  Json out{
   {"leg_height",legHeight},
   {"pelvis_bind_local",{pelvisBindLocal.x,pelvisBindLocal.y,pelvisBindLocal.z}},
   {"bones",std::move(bones)}
  };
  if(hasPelvisBindModel&&PoseMath::Finite(pelvisBindModel)){
   out["pelvis_bind_model"]={pelvisBindModel.x,pelvisBindModel.y,pelvisBindModel.z};
  }
  if(hasFootSole&&std::isfinite(footSoleBindY)&&std::isfinite(footSoleBindPitchDeg)){
   out["foot_sole_bind_y"]=footSoleBindY;
   out["foot_sole_bind_pitch_deg"]=footSoleBindPitchDeg;
  }
  return out;
 }

 static std::optional<BindSnapshot> Read(const Json& j){
  try{
   if(!j.is_object())return std::nullopt;
   BindSnapshot s;
   s.legHeight=j.at("leg_height").get<float>();
   if(!std::isfinite(s.legHeight)||s.legHeight<0.1f||s.legHeight>3.0f)return std::nullopt;
   const auto& pl=j.at("pelvis_bind_local");
   if(!pl.is_array()||pl.size()!=3)return std::nullopt;
   s.pelvisBindLocal={pl[0].get<float>(),pl[1].get<float>(),pl[2].get<float>()};
   if(!PoseMath::Finite(s.pelvisBindLocal)||
      std::abs(s.pelvisBindLocal.x)>100.f||std::abs(s.pelvisBindLocal.y)>100.f||std::abs(s.pelvisBindLocal.z)>100.f)
    return std::nullopt;
   if(j.contains("pelvis_bind_model")&&j["pelvis_bind_model"].is_array()&&j["pelvis_bind_model"].size()==3){
    const auto& pm=j["pelvis_bind_model"];
    PoseMath::Vector3 v{pm[0].get<float>(),pm[1].get<float>(),pm[2].get<float>()};
    if(PoseMath::Finite(v)&&std::abs(v.x)<10.f&&std::abs(v.y)<10.f&&std::abs(v.z)<10.f){
     s.hasPelvisBindModel=true;
     s.pelvisBindModel=v;
    }
   }
   if(j.contains("foot_sole_bind_y")&&j["foot_sole_bind_y"].is_number()){
    const float sy=j["foot_sole_bind_y"].get<float>();
    const float sp=j.value("foot_sole_bind_pitch_deg",0.f);
    if(std::isfinite(sy)&&sy>=-0.2f&&sy<=0.5f&&std::isfinite(sp)&&std::abs(sp)<=90.f){
     s.hasFootSole=true;
     s.footSoleBindY=sy;
     s.footSoleBindPitchDeg=sp;
    }
   }
   const auto& bones=j.at("bones");
   if(!bones.is_object()||bones.empty()||bones.size()>256)return std::nullopt;
   for(const auto& [name,val]:bones.items()){
    if(name.empty()||name.size()>100||!val.is_object())return std::nullopt;
    const auto& qv=val.at("q");
    if(!qv.is_array()||qv.size()!=4)return std::nullopt;
    PoseMath::Quaternion q{qv[0].get<float>(),qv[1].get<float>(),qv[2].get<float>(),qv[3].get<float>()};
    if(!PoseMath::Normalize(q))return std::nullopt;
    s.modelRotations[name]=q;
    if(val.contains("p")){
     if(!val["p"].is_string())return std::nullopt;
     auto p=val["p"].get<std::string>();
     if(p.size()>100)return std::nullopt;
     if(!p.empty())s.parents[name]=std::move(p);
    }
   }
   if(!s.Valid())return std::nullopt;
   return s;
  }catch(...){
   return std::nullopt;
  }
 }
};

// Compute bind-pose outsole height (m above y=0) and sagittal pitch (deg to align soleOut to (0,-1,0))
// matching MouthContact::ComputeFootSoleFrame's Endfield Biped foot frame (-X = soleOut, +Y = heel->toe).
inline bool ComputeSingleFootBindSole(PoseMath::Vector3 footPos,PoseMath::Vector3 toePos,
                                      PoseMath::Quaternion footRot,
                                      float& outSoleY,float& outPitchDeg){
 if(!PoseMath::Finite(footPos)||!PoseMath::Finite(toePos)||!PoseMath::Normalize(footRot))return false;
 auto norm3=[](PoseMath::Vector3& v)->bool{
  const float len=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
  if(!std::isfinite(len)||len<1e-5f)return false;
  v={v.x/len,v.y/len,v.z/len};
  return true;
 };
 auto cross3=[](PoseMath::Vector3 a,PoseMath::Vector3 b)->PoseMath::Vector3{
  return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
 };
 auto dot3=[](PoseMath::Vector3 a,PoseMath::Vector3 b)->float{
  return a.x*b.x+a.y*b.y+a.z*b.z;
 };
 PoseMath::Vector3 soleOut=PoseMath::Rotate(footRot,{-1.f,0.f,0.f});
 PoseMath::Vector3 up=PoseMath::Rotate(footRot,{0.f,1.f,0.f});
 if(!norm3(soleOut)||!norm3(up))return false;
 const PoseMath::Vector3 rel{toePos.x-footPos.x,toePos.y-footPos.y,toePos.z-footPos.z};
 const float dSole=dot3(rel,soleOut);
 const float dFwd=dot3(rel,up);
 if(dSole<=0.01f||dFwd<=0.005f)return false;
 PoseMath::Vector3 right=cross3(up,soleOut);
 if(!norm3(right))return false;
 soleOut=cross3(right,up);
 if(!norm3(soleOut))return false;
 const PoseMath::Vector3 soleOrigin{
  footPos.x+soleOut.x*dSole,
  footPos.y+soleOut.y*dSole,
  footPos.z+soleOut.z*dSole
 };
 const float midFwd=0.5f*(dFwd+0.030f); // midpoint of [-0.035, dFwd+0.065]
 const float centerY=soleOrigin.y+up.y*midFwd;
 // Pitch around right rotating soleOut -> (0,-1,0): cos = -soleOut.y, -sin = -up.y => sin = up.y
 const float pitchRad=std::atan2(up.y,-soleOut.y);
 const float pitchDeg=pitchRad*57.29577951f;
 if(!std::isfinite(centerY)||!std::isfinite(pitchDeg))return false;
 outSoleY=centerY;
 outPitchDeg=std::clamp(pitchDeg,-60.f,60.f);
 return true;
}

inline bool ComputeFootSoleCompensation(const BindSnapshot& src,const BindSnapshot& dst,
                                        float& outClearanceDeltaCm,float& outPitchDeltaDeg){
 outClearanceDeltaCm=0.f;
 outPitchDeltaDeg=0.f;
 if(!src.hasFootSole||!dst.hasFootSole)return false;
 const float dClearCm=std::clamp((dst.footSoleBindY-src.footSoleBindY)*100.f,-12.f,12.f);
 const float dPitchDeg=std::clamp(dst.footSoleBindPitchDeg-src.footSoleBindPitchDeg,-45.f,45.f);
 if(!std::isfinite(dClearCm)||!std::isfinite(dPitchDeg))return false;
 outClearanceDeltaCm=dClearCm;
 outPitchDeltaDeg=dPitchDeg;
 return std::abs(dClearCm)>0.05f||std::abs(dPitchDeg)>0.25f;
}

inline bool IsNearIdentity(const PoseMath::Quaternion& q){
 return std::abs(q.w)>0.9999995f&&
        std::abs(q.x)<1e-3f&&std::abs(q.y)<1e-3f&&std::abs(q.z)<1e-3f;
}

// Per-bone runtime retargeting sandwich:
//   q_B(t) = L * q_A(t) * R
// where L = inv(R_B_parent) * R_A_parent, R = inv(R_A_bone) * R_B_bone.
// Across any hierarchy chain, adjacent R_i and L_{i+1} cancel exactly:
//   W_B_k(t) = W_A_k(t) * inv(R_A_k) * R_B_k
struct BoneCorrection {
 bool active=false;
 PoseMath::Quaternion left{};
 PoseMath::Quaternion right{};

 PoseMath::Quaternion Apply(const PoseMath::Quaternion& qA)const{
  if(!active)return qA;
  auto r=PoseMath::Multiply(PoseMath::Multiply(left,qA),right);
  PoseMath::Normalize(r);
  return r;
 }
};

inline BoneCorrection ComputeBoneCorrection(const BindSnapshot& src,const BindSnapshot& dst,
                                            const std::string& boneName,
                                            const std::string& dstParentName={}){
 BoneCorrection c{};
 const auto srcIt=src.modelRotations.find(boneName);
 const auto dstIt=dst.modelRotations.find(boneName);
 if(srcIt==src.modelRotations.end()||dstIt==dst.modelRotations.end())return c;
 PoseMath::Quaternion rAp{},rBp{};
 bool hasSrcParent=false,hasDstParent=false;
 if(auto pit=src.parents.find(boneName);pit!=src.parents.end()&&!pit->second.empty()){
  if(auto pRot=src.modelRotations.find(pit->second);pRot!=src.modelRotations.end()){
   rAp=pRot->second;
   hasSrcParent=true;
  }
 }
 std::string effDstParent=dstParentName;
 if(effDstParent.empty()){
  if(auto pit=dst.parents.find(boneName);pit!=dst.parents.end())effDstParent=pit->second;
 }
 if(!effDstParent.empty()){
  if(auto pRot=dst.modelRotations.find(effDstParent);pRot!=dst.modelRotations.end()){
   rBp=pRot->second;
   hasDstParent=true;
  }else if(hasSrcParent){
   // Never substitute Identity when the target snapshot is missing a known parent bone;
   // doing so would inject a bogus ~90 deg parent-frame jump on the child chain.
   return BoneCorrection{};
  }
 }
 if(hasDstParent&&!hasSrcParent&&src.parents.contains(boneName))return BoneCorrection{};
 c.left=PoseMath::Multiply(PoseMath::Inverse(rBp),rAp);
 c.right=PoseMath::Multiply(PoseMath::Inverse(srcIt->second),dstIt->second);
 if(!PoseMath::Normalize(c.left)||!PoseMath::Normalize(c.right))return BoneCorrection{};
 c.active=!(IsNearIdentity(c.left)&&IsNearIdentity(c.right));
 return c;
}

// Pelvis position retargeting with leg-height ratio and parent-frame conversion:
//   pos_B(t) = bind_B + inv(R_B_parent) * ( (leg_B / leg_A) * R_A_parent * (pos_A(t) - bind_A) )
struct PelvisCorrection {
 bool active=false;
 PoseMath::Vector3 sourceBindLocal{};
 PoseMath::Vector3 targetBindLocal{};
 PoseMath::Quaternion sourceParentRot{};
 PoseMath::Quaternion targetParentRot{};
 float heightRatio=1.f;

 PoseMath::Vector3 Apply(const PoseMath::Vector3& posA)const{
  if(!active)return posA;
  const PoseMath::Vector3 deltaLocalA{
   posA.x-sourceBindLocal.x,
   posA.y-sourceBindLocal.y,
   posA.z-sourceBindLocal.z
  };
  const auto deltaModel=PoseMath::Rotate(sourceParentRot,deltaLocalA);
  const PoseMath::Vector3 scaledModel{
   deltaModel.x*heightRatio,
   deltaModel.y*heightRatio,
   deltaModel.z*heightRatio
  };
  const auto deltaLocalB=PoseMath::Rotate(PoseMath::Inverse(targetParentRot),scaledModel);
  return {
   targetBindLocal.x+deltaLocalB.x,
   targetBindLocal.y+deltaLocalB.y,
   targetBindLocal.z+deltaLocalB.z
  };
 }
};

inline PelvisCorrection ComputePelvisCorrection(const BindSnapshot& src,const BindSnapshot& dst,
                                                const std::string& dstParentName={}){
 PelvisCorrection c{};
 if(!src.Valid()||!dst.Valid())return c;
 c.sourceBindLocal=src.pelvisBindLocal;
 c.targetBindLocal=dst.pelvisBindLocal;
 c.heightRatio=std::clamp(dst.legHeight/src.legHeight,0.5f,1.8f);
 if(auto pit=src.parents.find("Bip001_Pelvis");pit!=src.parents.end()&&!pit->second.empty()){
  if(auto pRot=src.modelRotations.find(pit->second);pRot!=src.modelRotations.end())c.sourceParentRot=pRot->second;
 }
 std::string effDstParent=dstParentName;
 if(effDstParent.empty()){
  if(auto pit=dst.parents.find("Bip001_Pelvis");pit!=dst.parents.end())effDstParent=pit->second;
 }
 if(!effDstParent.empty()){
  if(auto pRot=dst.modelRotations.find(effDstParent);pRot!=dst.modelRotations.end())c.targetParentRot=pRot->second;
 }
 const bool sameBind=PoseMath::SamePosition(c.sourceBindLocal,c.targetBindLocal);
 const bool sameRatio=std::abs(c.heightRatio-1.f)<1e-4f;
 const bool sameParent=PoseMath::SameRotation(c.sourceParentRot,c.targetParentRot);
 c.active=!(sameBind&&sameRatio&&sameParent);
 return c;
}

// Core Contact Point Auto-Alignment (Koikatsu-style pelvic/mouth/chest/foot/armpit lock).
// Captures the relative vector from Actor 0's pelvic anchor to Actor 1's active contact anchor
// in Actor 0's @root rotation frame, so switching to an uncalibrated Character B automatically
// compensates Character B's @root XYZ displacement.
inline bool ValidContactSite(std::string_view site){
 return site=="pelvis"||site=="mouth"||site=="chest"||site=="foot"||
        site=="armpit"||site=="left_hand"||site=="right_hand";
}

struct ContactAlignment {
 int version=2;
 std::string site="pelvis";
 PoseMath::Vector3 refVector{}; // meters, in Actor 0's @root rotation frame: inv(mainRot) * (P1 - P0)
 float refPartnerTime=0.f;
 float refMainTime=0.f;
 int side=0; // -1 = left, +1 = right, 0 = auto/both
 std::string sourceControlled;
 std::string sourceTarget;

 bool Valid()const{
  return ValidContactSite(site)&&
         PoseMath::Finite(refVector)&&
         std::abs(refVector.x)<=10.f&&std::abs(refVector.y)<=10.f&&std::abs(refVector.z)<=10.f&&
         std::isfinite(refPartnerTime)&&refPartnerTime>=0.f&&
         std::isfinite(refMainTime)&&refMainTime>=0.f&&
         side>=-1&&side<=1&&
         !sourceTarget.empty();
 }

 Json Encode()const{
  return {
   {"v",version},
   {"site",site},
   {"ref_vector",{refVector.x,refVector.y,refVector.z}},
   {"ref_partner_time",refPartnerTime},
   {"ref_main_time",refMainTime},
   {"side",side},
   {"source_controlled",sourceControlled},
   {"source_target",sourceTarget}
  };
 }

 static std::optional<ContactAlignment> Read(const Json& j){
  try{
   if(!j.is_object())return std::nullopt;
   ContactAlignment ca;
   ca.version=j.value("v",1);
   ca.site=j.at("site").get<std::string>();
   const auto& rv=j.at("ref_vector");
   if(!rv.is_array()||rv.size()!=3)return std::nullopt;
   ca.refVector={rv[0].get<float>(),rv[1].get<float>(),rv[2].get<float>()};
   ca.refPartnerTime=j.value("ref_partner_time",0.f);
   ca.refMainTime=j.value("ref_main_time",0.f);
   ca.side=j.value("side",0);
   ca.sourceControlled=j.value("source_controlled",std::string{});
   ca.sourceTarget=j.at("source_target").get<std::string>();
   if(ca.sourceControlled.size()>120||ca.sourceTarget.size()>120)return std::nullopt;
   if(!ca.Valid())return std::nullopt;
   return ca;
  }catch(...){
   return std::nullopt;
  }
 }
};

inline PoseMath::Vector3 MeasureRelativeContactVector(PoseMath::Vector3 p0,PoseMath::Vector3 p1,PoseMath::Quaternion mainWorldRot){
 PoseMath::Normalize(mainWorldRot);
 return PoseMath::Rotate(PoseMath::Inverse(mainWorldRot),{p1.x-p0.x,p1.y-p0.y,p1.z-p0.z});
}

// Compute additive partner @root XYZ compensation (in centimeters, in Actor 0's @root frame)
// so that shifting partner @root moves P1 onto P0 + Rotate(mainWorldRot, refVector).
inline std::array<float,3> ComputeAutoRootOffsetCm(PoseMath::Vector3 refVector,
                                                   PoseMath::Vector3 actualP0,
                                                   PoseMath::Vector3 actualP1,
                                                   PoseMath::Quaternion mainWorldRot,
                                                   float maxClampCm=120.f){
 if(!PoseMath::Finite(refVector)||!PoseMath::Finite(actualP0)||!PoseMath::Finite(actualP1)||
    !PoseMath::Normalize(mainWorldRot))
  return {0.f,0.f,0.f};
 const auto actualVec=MeasureRelativeContactVector(actualP0,actualP1,mainWorldRot);
 const float dx=std::clamp((refVector.x-actualVec.x)*100.f,-maxClampCm,maxClampCm);
 const float dy=std::clamp((refVector.y-actualVec.y)*100.f,-maxClampCm,maxClampCm);
 const float dz=std::clamp((refVector.z-actualVec.z)*100.f,-maxClampCm,maxClampCm);
 if(!std::isfinite(dx)||!std::isfinite(dy)||!std::isfinite(dz))return {0.f,0.f,0.f};
 return {dx,dy,dz};
}

// Phase 2 Layer 1: Source-scene frame-0 spatial metadata captured at VMD/FBX import time.
// Preserves the author's 3D relative spacing and height across standing, kneeling, cowgirl,
// doggy, missionary, blowjob, paizuri, footjob, and lying poses without hardcoding distance=1.2m.
struct SourceScenePose {
 std::string sourceKind;               // "vmd" or "fbx"
 PoseMath::Vector3 pelvisOrigin{};     // Frame-0 pelvis in source world units, converted to Endfield axes (+X right, +Y up, +Z forward)
 float sourceLegHeight=0.f;            // Source skeleton leg length in source units
 PoseMath::Vector3 targetPelvisBind{}; // Target character's model-space bind Bip001_Pelvis (m) at import time
 float targetLegHeight=0.f;            // Target character's bind leg length (m) at import time

 bool Valid()const{
  return (sourceKind=="vmd"||sourceKind=="fbx")&&
         PoseMath::Finite(pelvisOrigin)&&
         std::abs(pelvisOrigin.x)<1e6f&&std::abs(pelvisOrigin.y)<1e6f&&std::abs(pelvisOrigin.z)<1e6f&&
         std::isfinite(sourceLegHeight)&&sourceLegHeight>1e-4f&&sourceLegHeight<1e5f&&
         PoseMath::Finite(targetPelvisBind)&&
         std::abs(targetPelvisBind.x)<10.f&&std::abs(targetPelvisBind.y)<10.f&&std::abs(targetPelvisBind.z)<10.f&&
         std::isfinite(targetLegHeight)&&targetLegHeight>=0.1f&&targetLegHeight<=3.0f;
 }

 Json Encode()const{
  return Json{
   {"source_kind",sourceKind},
   {"pelvis_origin",{pelvisOrigin.x,pelvisOrigin.y,pelvisOrigin.z}},
   {"source_leg_height",sourceLegHeight},
   {"target_pelvis_bind",{targetPelvisBind.x,targetPelvisBind.y,targetPelvisBind.z}},
   {"target_leg_height",targetLegHeight}
  };
 }

 static std::optional<SourceScenePose> Read(const Json& j){
  try{
   if(!j.is_object())return std::nullopt;
   SourceScenePose s;
   s.sourceKind=j.at("source_kind").get<std::string>();
   const auto& po=j.at("pelvis_origin");
   if(!po.is_array()||po.size()!=3)return std::nullopt;
   s.pelvisOrigin={po[0].get<float>(),po[1].get<float>(),po[2].get<float>()};
   s.sourceLegHeight=j.at("source_leg_height").get<float>();
   const auto& tb=j.at("target_pelvis_bind");
   if(!tb.is_array()||tb.size()!=3)return std::nullopt;
   s.targetPelvisBind={tb[0].get<float>(),tb[1].get<float>(),tb[2].get<float>()};
   s.targetLegHeight=j.at("target_leg_height").get<float>();
   if(!s.Valid())return std::nullopt;
   return s;
  }catch(...){
   return std::nullopt;
  }
 }
};

struct SourceScenePlacement {
 bool active=false;
 PoseMath::Vector3 rootDelta{};         // Actor 1 @root relative to Actor 0 @root in Actor 0's local frame (m)
 PoseMath::Vector3 pelvisDeltaMeters{}; // Desired Actor 1 pelvis - Actor 0 pelvis at frame 0 (m)
 float pairScale=0.f;                   // Source units -> Endfield meters scale used
};

inline SourceScenePlacement ComputeSourceSceneRootDelta(
    const SourceScenePose& mainScene,
    const SourceScenePose& partnerScene,
    const BindSnapshot* mainLiveBind=nullptr,
    const BindSnapshot* partnerLiveBind=nullptr){
 SourceScenePlacement res{};
 if(!mainScene.Valid()||!partnerScene.Valid())return res;
 if(mainScene.sourceKind!=partnerScene.sourceKind)return res;
 const float srcRatio=partnerScene.sourceLegHeight/mainScene.sourceLegHeight;
 if(!std::isfinite(srcRatio)||srcRatio<0.4f||srcRatio>2.5f)return res;

 // Step 1: Subtract in unscaled source world units so any arbitrary scene/room offset cancels cleanly.
 const PoseMath::Vector3 dSrc{
  partnerScene.pelvisOrigin.x-mainScene.pelvisOrigin.x,
  partnerScene.pelvisOrigin.y-mainScene.pelvisOrigin.y,
  partnerScene.pelvisOrigin.z-mainScene.pelvisOrigin.z
 };

 // Step 2: Scale into Endfield meters using pair-average leg-height ratio of the active characters.
 const float mainLeg=(mainLiveBind&&mainLiveBind->Valid())?mainLiveBind->legHeight:mainScene.targetLegHeight;
 const float partnerLeg=(partnerLiveBind&&partnerLiveBind->Valid())?partnerLiveBind->legHeight:partnerScene.targetLegHeight;
 const float pairScale=0.5f*(mainLeg/mainScene.sourceLegHeight+partnerLeg/partnerScene.sourceLegHeight);
 if(!std::isfinite(pairScale)||pairScale<=1e-6f||pairScale>100.f)return res;

 const PoseMath::Vector3 dPelvis{dSrc.x*pairScale,dSrc.y*pairScale,dSrc.z*pairScale};
 const float dist=std::sqrt(dPelvis.x*dPelvis.x+dPelvis.y*dPelvis.y+dPelvis.z*dPelvis.z);
 // Guard against unrelated single-actor clips both at identical origin (<1 cm) or distant unrelated scenes (>4.5 m).
 if(!std::isfinite(dist)||dist<0.01f||dist>4.5f)return res;

 // Step 3: Compensate for the active characters' standing bind pelvis height/depth difference.
 auto resolvePelvisBind=[](const SourceScenePose& sc,const BindSnapshot* live)->PoseMath::Vector3{
  if(live&&live->Valid()&&live->hasPelvisBindModel)return live->pelvisBindModel;
  if(live&&live->Valid()&&sc.targetLegHeight>0.1f){
   const float r=std::clamp(live->legHeight/sc.targetLegHeight,0.5f,1.8f);
   return {sc.targetPelvisBind.x*r,sc.targetPelvisBind.y*r,sc.targetPelvisBind.z*r};
  }
  return sc.targetPelvisBind;
 };
 const auto mainBind=resolvePelvisBind(mainScene,mainLiveBind);
 const auto partnerBind=resolvePelvisBind(partnerScene,partnerLiveBind);

 res.rootDelta={
  dPelvis.x-(partnerBind.x-mainBind.x),
  dPelvis.y-(partnerBind.y-mainBind.y),
  dPelvis.z-(partnerBind.z-mainBind.z)
 };
 if(!PoseMath::Finite(res.rootDelta))return {};
 res.pelvisDeltaMeters=dPelvis;
 res.pairScale=pairScale;
 res.active=true;
 return res;
}

}
