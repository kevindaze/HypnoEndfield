#include "cloth_pull.h"
#include "bone_gizmo.h"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace {

void Check(bool ok, const char* msg) {
 if (!ok) {
  std::cerr << "FAIL: " << msg << "\n";
  std::exit(1);
 }
}

bool Near(float a, float b, float eps = 1e-3f) {
 return std::abs(a - b) <= eps;
}

} // namespace

int main(int argc, char** argv) {
 using namespace ClothPull;

 // 1. InvertAffine + UnprojectAtDepth <-> ProjectPoint roundtrip.
 {
  EaiVr::UnityMatrix4x4 view{};
  // Camera at (0.3, 1.2, -2.5), looking along +Z (right-handed view space: vz = -(z - camZ))
  const float vm[16]{
   1, 0, 0, 0,
   0, 1, 0, 0,
   0, 0, -1, 0,
   -0.3f, -1.2f, -2.5f, 1
  };
  std::memcpy(view.m, vm, sizeof(vm));
  EaiVr::UnityMatrix4x4 proj{};
  const float aspect = 16.f / 9.f;
  const float fov = 60.f * 3.14159265f / 180.f;
  const float fy = 1.f / std::tan(fov * 0.5f);
  const float fx = fy / aspect;
  const float zNear = 0.05f, zFar = 100.f;
  const float pm[16]{
   fx, 0, 0, 0,
   0, fy, 0, 0,
   0, 0, -(zFar + zNear) / (zFar - zNear), -1,
   0, 0, -(2.f * zFar * zNear) / (zFar - zNear), 0
  };
  std::memcpy(proj.m, pm, sizeof(pm));
  const Vec3 origWorld{0.65f, 1.35f, 0.25f};
  float sx = 0, sy = 0, depth = 0;
  Check(BoneGizmo::ProjectPoint(view, proj, origWorld, sx, sy, depth), "ProjectPoint valid");
  Vec3 unproj{};
  Check(UnprojectAtDepth(view.m, proj.m, sx, sy, depth, unproj), "UnprojectAtDepth valid");
  Check(Near(origWorld.x, unproj.x, 1e-3f) && Near(origWorld.y, unproj.y, 1e-3f) && Near(origWorld.z, unproj.z, 1e-3f),
        "UnprojectAtDepth matches original world point");
 }

 // 2. ExtractModGarments across all 3 real EFMI INI toggle styles.
 {
  const std::string ini = R"ini(
[Constants]
global persist $swapvar_toggle_0 = 0
global persist $jacket = 1
global persist $collar = 0
global persist $breasts = 2
global $draw_component_0_002 = 1
global $draw_component_4_jacket = 1

[CommandListProcessToggles]
$draw_component_0_002 = ($swapvar_toggle_0 == 0)
$draw_component_4_jacket = 0
if $jacket == 1
    $draw_component_4_jacket = 1
endif

[Key0]
$swapvar_toggle_0 = -1, 0
$jacket = 0, 1
$collar = 0, 1
$breasts = 0, 1, 2

[CommandList_Draw_Component0]
ib = ref Resource_IB
vb0 = ref Resource_VB0
if $draw_component_0_002
    ; Draw object "Component 0 SkirtTrim":
    drawindexed = 60, 0, 0
endif
if $draw_component_4_jacket
    ; Draw object "Component 4 Jacket":
    drawindexed = 90, 60, 0
endif
if $collar == 0
    ; Draw object "Component 5 Collar":
    drawindexed = 30, 150, 0
endif
if $breasts == 2
    ; Draw object "Component 2 Chest":
    drawindexed = 30, 180, 0
endif

[Resource_IB]
format = DXGI_FORMAT_R16_UINT
filename = Meshes/IB.buf

[Resource_VB0]
stride = 16
filename = Meshes/VB0.buf
)ini";
  auto mod = EfmiBridge::Parse(L"ChenQianYu/ChenQianYu.ini", ini, L"");
  for (auto& m : mod.meshes) m.supported = true;
  auto groups = ExtractModGarments(0, mod, ini);
  // $breasts must be filtered out; $swapvar_toggle_0, $jacket, $collar must be extracted (3 groups).
  Check(groups.size() == 3, "extracted 3 clothing groups and filtered $breasts");
  bool foundSwap = false, foundJacket = false, foundCollar = false;
  for (const auto& g : groups) {
   if (g.controlBinding == "$swapvar_toggle_0") {
    foundSwap = true;
    Check(GarmentIsVisible(g), "swapvar initially visible");
    Check(Near(g.hideValue, -1.f), "swapvar hideValue is -1");
   } else if (g.controlBinding == "$jacket") {
    foundJacket = true;
    Check(GarmentIsVisible(g), "jacket initially visible");
    Check(Near(g.hideValue, 0.f), "jacket hideValue is 0");
   } else if (g.controlBinding == "$collar") {
    foundCollar = true;
    Check(GarmentIsVisible(g), "collar initially visible");
    Check(Near(g.hideValue, 1.f), "collar hideValue is 1");
   }
  }
  Check(foundSwap && foundJacket && foundCollar, "all 3 EFMI toggle patterns parsed");
 }

 // 3. Character-to-mod automatic matching (including Rossi.ini vs Si.ini disambiguation).
 {
  EfmiBridge::Mod mChen; mChen.name = "ChenQianYu"; mChen.file = L"ChenQianYu/ChenQianYu.ini";
  EfmiBridge::Mod mPerlica; mPerlica.name = "PerlicaToplessMod"; mPerlica.file = L"PerlicaToplessMod/mod1.ini";
  EfmiBridge::Mod mRossi; mRossi.name = "RossiMod"; mRossi.file = L"RossiMod/Rossi.ini";
  EfmiBridge::Mod mSi; mSi.name = "SiMod"; mSi.file = L"SiMod/Si.ini";
  EfmiBridge::Mod mArcane; mArcane.name = "ArcaneFinal"; mArcane.file = L"ArcaneFinal/Arcane.ini";
  Check(MatchModToCharacter("chr_0005_chen", mChen), "match Chen");
  Check(!MatchModToCharacter("chr_0004_pelica", mChen), "no false match Perlica->Chen");
  Check(MatchModToCharacter("chr_0004_pelica", mPerlica), "match Perlica");
  Check(MatchModToCharacter("chr_0028_wulfa", mRossi), "match Rossi/Wulfa");
  Check(!MatchModToCharacter("chr_0028_wulfa", mSi), "no false match Rossi/Wulfa->SiMod");
  Check(MatchModToCharacter("chr_0036_jsspsi", mSi), "match Si/jsspsi");
  Check(!MatchModToCharacter("chr_0036_jsspsi", mRossi), "no false match Si/jsspsi->RossiMod (rossi.ini must not match si.ini)");
  Check(MatchModToCharacter("chr_0032_lizhiyan", mArcane), "match Lizhiyan (Jue) -> ArcaneFinal");
  Check(!MatchModToCharacter("chr_0007_ikut", mArcane), "Arclight must not steal ArcaneFinal from Lizhiyan");
 }

 // 4. Tension resistance curve: monotonic, saturating, threshold detection (including 1/3 9cm threshold).
 {
  float t1 = 0, t2 = 0, t3 = 0;
  const auto d1 = ApplyTensionResistance({0.03f, 0, 0}, 0.09f, t1);
  const auto d2 = ApplyTensionResistance({0.09f, 0, 0}, 0.09f, t2);
  const auto d3 = ApplyTensionResistance({0.18f, 0, 0}, 0.09f, t3);
  Check(t1 < 0.5f && Near(t2, 1.0f, 1e-3f) && t3 > 1.25f, "tension ratio tracks 1/3 threshold (9 cm)");
  Check(d1.x > 0 && d2.x > d1.x && d3.x > d2.x, "resistance curve strictly increasing");
  Check(d3.x < 0.09f * 0.63f, "resistance saturates smoothly below max stretch");
 }

 // 5. Elastic spring rebound converges cleanly with oscillation.
 {
  Vec3 off{0.12f, 0.f, 0.f}, vel{0.f, 0.f, 0.f};
  bool sawOvershoot = false, settled = false;
  for (int i = 0; i < 60; ++i) {
   if (StepElasticRebound(off, vel, 0.016f)) { settled = true; break; }
   if (off.x < -0.005f) sawOvershoot = true;
  }
  Check(sawOvershoot, "under-damped spring exhibits natural elastic overshoot");
  Check(settled && Near(off.x, 0.f, 1e-4f), "spring settles back to rest within 1s");
 }

 // 6. Soft-selection cloth deformation & untouched vertex isolation.
 {
  constexpr int stride = 16;
  ExternalMesh::Bytes base(stride * 4, 0);
  auto setV = [&](size_t i, float x, float y, float z) {
   ExternalMesh::Put<float>(base, i * stride, x);
   ExternalMesh::Put<float>(base, i * stride + 4, y);
   ExternalMesh::Put<float>(base, i * stride + 8, z);
  };
  setV(0, 0.00f, 0.0f, 1.0f); // exact grab center
  setV(1, 0.10f, 0.0f, 1.0f); // mid falloff
  setV(2, 0.50f, 0.0f, 1.0f); // outside soft radius -> baseFollow only
  setV(3, 0.00f, 0.0f, 1.0f); // NOT in vertexIndices -> must stay untouched

  ExternalMesh::Bytes out = base;
  DeformClothVertices(base, out, stride, {0, 1, 2}, {0.f, 0.f, 1.f}, {0.f, 0.10f, 0.f}, 0.20f, 0.6f, 0.0f);
  const float y0 = ExternalMesh::Get<float>(out, 0 * stride + 4);
  const float y1 = ExternalMesh::Get<float>(out, 1 * stride + 4);
  const float y2 = ExternalMesh::Get<float>(out, 2 * stride + 4);
  const float y3 = ExternalMesh::Get<float>(out, 3 * stride + 4);
  Check(Near(y0, 0.10f, 1e-4f), "grab center moves full pull delta");
  Check(y1 > y2 && y1 < y0, "soft selection falls off smoothly with distance");
  Check(y2 > 0.01f && y2 < 0.06f, "far garment vertex gets subtle base tension follow");
  Check(Near(y3, 0.0f, 1e-6f), "non-garment vertex remains completely untouched");

  // Detach slip-off moves vertices further outward.
  ExternalMesh::Bytes outDetach = base;
  DeformClothVertices(base, outDetach, stride, {0, 1, 2}, {0.f, 0.f, 1.f}, {0.f, 0.10f, 0.f}, 0.20f, 1.0f, 1.0f);
  Check(ExternalMesh::Get<float>(outDetach, 0 * stride + 4) > 0.30f, "detach animation accelerates garment away");

  // NaN fallback hide collapses only targeted garment vertices.
  ExternalMesh::Bytes outHidden = base;
  HideClothVerticesNaN(outHidden, stride, {0, 2});
  Check(std::isnan(ExternalMesh::Get<float>(outHidden, 0 * stride)), "NaN fallback hides vertex 0");
  Check(std::isfinite(ExternalMesh::Get<float>(outHidden, 1 * stride)), "NaN fallback preserves vertex 1");
  Check(std::isnan(ExternalMesh::Get<float>(outHidden, 2 * stride)), "NaN fallback hides vertex 2");
  Check(std::isfinite(ExternalMesh::Get<float>(outHidden, 3 * stride)), "NaN fallback preserves non-garment vertex 3");
 }

 // 7. Screen pick: legacy sample fallback + surface-triangle depth ordering & non-strippable occlusion.
 {
  OverlayFrame f{};
  f.valid = true; f.active = true;
  f.samples = {
   {0, 0, 0.50f, 0.50f, 3.0f},
   {1, 2, 0.505f, 0.50f, 1.8f}
  };
  auto hit = PickGarmentAtScreenPoint(f, 0.50f, 0.50f, 0.03f, 0.03f);
  Check(hit.valid && hit.garmentIndex == 1 && hit.sampleIndex == 2, "prefers nearer garment in front (legacy samples)");
  auto miss = PickGarmentAtScreenPoint(f, 0.10f, 0.10f, 0.03f, 0.03f);
  Check(!miss.valid, "misses outside radius");

  // Surface-triangle mesh picking:
  // - Garment 0 (rear tail accessory) at z = 1.80 covering [0.30..0.75] x [0.30..0.70]
  // - Occluder (-1, nude torso in front) at z = 1.40 covering [0.30..0.60] x [0.30..0.70]
  // - Garment 1 (front tight bra on chest) at z = 1.395 covering [0.35..0.55] x [0.35..0.50]
  // - Garment 2 (outer jacket over bra) at z = 1.37 covering [0.35..0.46] x [0.35..0.50]
  OverlayFrame tf{};
  tf.valid = true; tf.active = true;
  auto addQuad = [&](int garmentIdx, int sampleBase, float x0, float y0, float x1, float y1, float z) {
   const uint32_t b = static_cast<uint32_t>(tf.verts.size());
   tf.verts.push_back({x0, y0, z});
   tf.verts.push_back({x1, y0, z});
   tf.verts.push_back({x1, y1, z});
   tf.verts.push_back({x0, y1, z});
   tf.tris.push_back({garmentIdx, b + 0, b + 1, b + 2, sampleBase + 0, sampleBase + 1, sampleBase + 2});
   tf.tris.push_back({garmentIdx, b + 0, b + 2, b + 3, sampleBase + 0, sampleBase + 2, sampleBase + 3});
  };
  addQuad(0, 10, 0.30f, 0.30f, 0.75f, 0.70f, 1.80f);  // rear tail garment
  addQuad(-1, -1, 0.30f, 0.30f, 0.60f, 0.70f, 1.40f); // front nude torso occluder
  addQuad(1, 20, 0.35f, 0.35f, 0.55f, 0.50f, 1.395f); // tight bra on chest (5 mm in front of skin)
  addQuad(2, 30, 0.35f, 0.35f, 0.46f, 0.50f, 1.37f);  // outer jacket in front of bra

  // Hovering over nude belly (0.50, 0.60) MUST NOT pierce through nude torso to grab rear tail (garment 0)!
  auto blockedTail = PickGarmentAtScreenPoint(tf, 0.50f, 0.60f, 0.005f, 0.005f);
  Check(!blockedTail.valid, "nude body occluder blocks grabbing rear tail behind torso");

  // Hovering over visible part of rear tail sticking out past body (0.68, 0.50) hits garment 0 right at cursor!
  auto visibleTail = PickGarmentAtScreenPoint(tf, 0.68f, 0.50f, 0.005f, 0.005f);
  Check(visibleTail.valid && visibleTail.garmentIndex == 0 && Near(visibleTail.screenX, 0.68f) && Near(visibleTail.screenY, 0.50f),
        "visible tail outside occluder silhouette is picked at cursor");

  // Hovering over tight bra on chest (0.50, 0.42) is NOT falsely occluded by nude skin 5 mm behind it!
  auto tightBra = PickGarmentAtScreenPoint(tf, 0.50f, 0.42f, 0.005f, 0.005f);
  Check(tightBra.valid && tightBra.garmentIndex == 1, "tight garment worn over nude skin beats skin occluder");

  // Hovering over outer jacket covering bra (0.40, 0.42) picks front-most jacket (garment 2) over bra (1) & tail (0)!
  auto outerJacket = PickGarmentAtScreenPoint(tf, 0.40f, 0.42f, 0.005f, 0.005f);
  Check(outerJacket.valid && outerJacket.garmentIndex == 2, "front-to-back garment ordering picks outer jacket over inner bra");

  // Hovering over empty background (0.10, 0.10) returns no hit.
  auto emptyHit = PickGarmentAtScreenPoint(tf, 0.10f, 0.10f, 0.005f, 0.005f);
  Check(!emptyHit.valid, "empty space returns no hit");
 }

 // 8. Comment-before-if layout (SiMod style), multi-value OR chains, and negated exclusion clauses.
 {
  const std::string ini = R"ini(
[Constants]
global persist $collar = 0
global persist $headaccessories = 0
global persist $dress = 0
global persist $bodysize = 0

[KeyCollar]
$collar = 0, 1
[KeyHead]
$headaccessories = 0, 1, 2
[KeyDress]
$dress = 0, 1, 2, 3
[KeyBody]
$bodysize = 0, 1, 2

[CommandList_Draw_Component5]
ib = ref Resource_IB
vb0 = ref Resource_VB0
; Draw object "Component 5 Collar":
if $collar == 0
    drawindexed = 60, 0, 0
endif
; Draw object "Component 5 HeadAcc":
if ($headaccessories == 0 || $headaccessories == 1)
    drawindexed = 60, 60, 0
endif
; Draw object "Component 5 DressBase":
if $bodysize >= 0 && $bodysize <= 2
    if (($dress == 0 || $dress == 1 || $dress == 2 || $dress == 3) && !($dress == 3 || $dress == 2))
        drawindexed = 90, 120, 0
    endif
endif

[Resource_IB]
format = DXGI_FORMAT_R16_UINT
filename = Meshes/IB.buf

[Resource_VB0]
stride = 16
filename = Meshes/VB0.buf
)ini";
  auto mod = EfmiBridge::Parse(L"SiMod/Si.ini", ini, L"");
  Check(mod.meshes.size() == 3, "parsed all 3 meshes with comment-before-if layout");
  for (auto& m : mod.meshes) {
   Check(!m.condition.empty(), "comment-before-if mesh captured drawindexed condition");
   m.supported = true;
  }
  auto groups = ExtractModGarments(0, mod, ini);
  Check(groups.size() == 3, "extracted collar, headaccessories, and dress groups");
  bool sawCollar = false, sawHead = false, sawDress = false;
  for (const auto& g : groups) {
   if (g.controlBinding == "$collar") {
    sawCollar = true;
    Check(g.showValues == std::set<int>{0}, "collar showValues == {0}");
    Check(Near(g.hideValue, 1.f), "collar hideValue == 1");
   } else if (g.controlBinding == "$headaccessories") {
    sawHead = true;
    Check(g.showValues == (std::set<int>{0, 1}), "headaccessories captured both OR showValues {0, 1}");
    Check(Near(g.hideValue, 2.f), "headaccessories hideValue skips 1 and picks 2");
   } else if (g.controlBinding == "$dress") {
    sawDress = true;
    Check(g.showValues == (std::set<int>{0, 1}), "dress subtracts negated !($dress == 3 || $dress == 2)");
    Check(Near(g.hideValue, 3.f), "dress hideValue prefers highest non-showing cycle index (3)");
   }
  }
  Check(sawCollar && sawHead && sawDress, "all SiMod-style garment groups matched");
 }

 // 9. Full-coverage skin/body-swap VB0 exclusion (RossiMod Component6 / SiMod Component5) & multi-var specificity.
 {
  const std::string ini = R"ini(
[Constants]
global persist $panties = 0
global persist $piercings = 0
global persist $dress = 0

[KeyPanties]
$panties = 0, 1, 2
[KeyPiercings]
$piercings = 0, 1
[KeyDress]
$dress = 0, 1, 2, 3

[CommandList_Draw_Component2]
ib = ref Resource_IB
vb0 = ref Resource_ClothVB0
; Draw object "Component 2 VanillaPanties":
if $panties == 0
    drawindexed = 60, 0, 0
endif
; Draw object "Component 2 AltPanties":
if $panties == 1
    drawindexed = 60, 60, 0
endif
; Draw object "Component 2 Piercings":
if $piercings == 1 && ($dress == 2 || $dress == 3)
    drawindexed = 30, 120, 0
endif

[CommandList_Draw_Component6]
ib = ref Resource_IB
vb0 = ref Resource_BodySkinVB0
; Draw object "Component 6 NudeVanillaPanties":
if $panties == 0
    drawindexed = 60, 0, 0
endif
; Draw object "Component 6 NudeAltPanties":
if $panties == 1
    drawindexed = 60, 60, 0
endif
; Draw object "Component 6 NudeBare":
if $panties == 2
    drawindexed = 60, 120, 0
endif

[Resource_IB]
format = DXGI_FORMAT_R16_UINT
filename = Meshes/IB.buf
[Resource_ClothVB0]
stride = 16
filename = Meshes/ClothVB0.buf
[Resource_BodySkinVB0]
stride = 16
filename = Meshes/BodySkinVB0.buf
)ini";
  auto mod = EfmiBridge::Parse(L"RossiMod/Rossi.ini", ini, L"");
  for (auto& m : mod.meshes) m.supported = true;
  auto groups = ExtractModGarments(0, mod, ini);
  int pantiesGroups = 0;
  bool sawPiercings = false;
  for (const auto& g : groups) {
   if (g.controlBinding == "$panties") {
    ++pantiesGroups;
    // Must never include state 2 (body-swap Component6 excluded), and hideValue must be 2!
    Check(!g.showValues.contains(2), "body-swap state 2 is not treated as a garment");
    Check(Near(g.hideValue, 2.f), "panties hideValue is 2 (fully stripped)");
    for (int mi : g.meshIndices) {
     Check(mod.meshes[static_cast<size_t>(mi)].resource == "Resource_ClothVB0",
           "only clothing VB0 included, never body-swap VB0");
    }
   } else if (g.controlBinding == "$piercings") {
    sawPiercings = true;
    Check(g.showValues == std::set<int>{1}, "piercings chosen over broader $dress var");
   }
  }
  Check(pantiesGroups == 2 && sawPiercings, "extracted 2 cloth panties states + piercings and excluded body skin");
 }

 // 10. LOD0 VB0 preservation over LOD1 (ChenQianYu Component6) & Zhuang else-if + nude-body stripping + KeyGate.
 {
  const std::string ini = R"ini(
[Constants]
global persist $pants = 0
global persist $corset = 0
global persist $body_corset = 4
global $draw_pants_top = 0
global $draw_pants_bot = 0
global $draw_leotard = 0
global $draw_nude = 0

[KeySwapPants]
$pants = 0,1,2
[KeySwapCorset]
$corset = 0,1,2
[KeySwapBodyCorset]
condition = $object_detected == 1 && $corset == 2
$body_corset = 4,5,6,7,8

[CommandListUpdateToggles]
if $pants == 0
    $draw_pants_top = 1
    $draw_pants_bot = 1
else if $pants == 1
    $draw_pants_top = 1
endif

[CommandListSelectCorsetBody]
if $body_corset == 5
    $draw_leotard = 1
else if $body_corset == 6
    $draw_leotard = 1
else if $body_corset == 7
    $draw_leotard = 1
else if $body_corset == 8
    $draw_nude = 1
else
    $draw_leotard = 1
endif

[CommandList_Draw_Component6]
ib = ref Resource_IB
if $lod_level == 0
    vb0 = ref Resource_Component6_VB0
elif $lod_level == 1
    vb0 = ref Resource_Component6_VB0_LOD1
endif
; Draw Component 6 PantsTop
if $draw_pants_top == 1
    drawindexed = 60, 0, 0
endif
; Draw Component 6 PantsBot
if $draw_pants_bot == 1
    drawindexed = 60, 60, 0
endif
; Draw Component 6 BODYLEOTARD
if $draw_leotard == 1
    drawindexed = 60, 120, 0
endif
; Draw Component 6 NUDEBODY
if $draw_nude == 1
    drawindexed = 60, 180, 0
endif

[Resource_IB]
format = DXGI_FORMAT_R16_UINT
filename = Meshes/IB.buf
[Resource_Component6_VB0]
stride = 24
filename = Meshes/Component6_VB0.buf
[Resource_Component6_VB0_LOD1]
stride = 16
filename = Meshes/Component6_VB0_LOD1.buf
)ini";
  auto mod = EfmiBridge::Parse(L"ZhuangModFINAL/Zhuang.ini", ini, L"");
  Check(mod.meshes.size() == 4, "parsed all 4 Zhuang/Chen test meshes");
  for (auto& m : mod.meshes) {
   Check(m.resource == "Resource_Component6_VB0", "LOD0 VB0 preserved over elif $lod_level == 1 LOD1");
   m.supported = true;
  }
  auto groups = ExtractModGarments(0, mod, ini);
  bool sawPants = false, sawLeotard = false;
  for (const auto& g : groups) {
   if (g.controlBinding == "$pants" && g.showValues.contains(0)) {
    sawPants = true;
    Check(Near(g.hideValue, 2.f), "else-if pants strips all the way to 2 (not 1)");
   }
   if (g.controlBinding == "$body_corset") {
    sawLeotard = true;
    Check(g.showValues.contains(4) && !g.showValues.contains(8), "else branch mapped state 4 leotard and excluded state 8 NUDEBODY");
    Check(Near(g.hideValue, 8.f), "body_corset strips straight to pure-nude state 8");
    Check(g.gateVar == "$corset" && g.gateValue == 2 && !g.gateNotEq, "body_corset gated on $corset == 2");
    // Not visible while $corset == 0, visible once $corset == 2
    Check(!GarmentIsVisible(g, &mod), "body_corset hidden while $corset == 0");
    auto modAfter = mod;
    for (auto& c : modAfter.controls) if (c.binding == "$corset") c.value = 2.f;
    Check(GarmentIsVisible(g, &modAfter), "body_corset becomes visible once $corset == 2");
   }
  }
  Check(sawPants && sawLeotard, "verified else-if pants + nude-body leotard stripping + KeyGate");
 }

 // 11. Universal EfmiIniEval: arbitrary unknown mod, stride=32, nested run=, live multi-layer strip -> nude.
 {
  const std::string unknownIni = R"ini(
[Constants]
global $mod_enabled = 0
global $object_detected = 0
global $lod_level = 0
global persist $outer_coat = 0
global persist $inner_suit = 4
global persist $paint_color = 0
global $flag_coat = 0
global $flag_suit = 0
global $flag_nude = 0

[KeyCoat]
$outer_coat = 0, 1, 2
[KeySuit]
$inner_suit = 4, 5, 6
[KeyColor]
$paint_color = 0, 1, 2

[Present]
if $mod_enabled
    run = CommandListEvalState
endif
if $object_detected
    post $object_detected = 0
endif

[CommandListEvalState]
$flag_coat = 0
$flag_suit = 0
$flag_nude = 0
if $outer_coat == 0 || $outer_coat == 1
    $flag_coat = 1
else
    run = CommandListInnerLayer
endif

[CommandListInnerLayer]
if $inner_suit == 5
    $flag_suit = 1
else if $inner_suit == 6
    $flag_nude = 1
else
    $flag_suit = 1
endif

[CommandList_Draw_Component0]
ib = ref Resource_IB
if $lod_level == 0
    vb0 = ref Resource_VB0_High
elif $lod_level == 1
    vb0 = ref Resource_VB0_Low
endif
; Draw object "Component 0 OuterCoat":
if $flag_coat == 1
    drawindexed = 60, 0, 0
endif
; Draw object "Component 0 InnerSuit":
if $flag_suit == 1
    drawindexed = 60, 60, 0
endif
; Draw object "Component 0 NudeSkin":
if $flag_nude == 1
    drawindexed = 60, 120, 0
endif

[Resource_IB]
format = DXGI_FORMAT_R32_UINT
filename = Meshes/IB.buf
[Resource_VB0_High]
stride = 32
filename = Meshes/High.buf
[Resource_VB0_Low]
stride = 16
filename = Meshes/Low.buf
)ini";
  auto mod = EfmiBridge::Parse(L"CompletelyUnknownFolder_999/random_name.ini", unknownIni, L"");
  auto prog = EfmiIniEval::Compile(unknownIni, mod);
  std::map<std::string, float> live{{"$outer_coat", 0.f}, {"$inner_suit", 4.f}, {"$paint_color", 0.f}};

  // Step 1: initially only $outer_coat is drawn ($paint_color has 0 mesh diff -> auto-ignored; $inner_suit not active yet).
  auto g0 = EfmiIniEval::ExtractLiveGarments(0, mod, prog, live);
  Check(g0.size() == 1 && g0[0].controlBinding == "$outer_coat", "step 1 exposes only active outer_coat (ignores color & inactive inner_suit)");
  Check(Near(g0[0].hideValue, 2.f), "outer_coat skips partial state 1 and strips straight to 2");
  Check(g0[0].draws.size() == 1 && g0[0].draws[0].vb0 == "Resource_VB0_High", "uses LOD0 stride=32 VB0");

  // Step 2: strip $outer_coat -> 2 -> live re-eval immediately reveals $inner_suit (else branch = 4) -> hide=6 (NudeSkin).
  live["$outer_coat"] = g0[0].hideValue;
  auto g1 = EfmiIniEval::ExtractLiveGarments(0, mod, prog, live);
  Check(g1.size() == 1 && g1[0].controlBinding == "$inner_suit", "step 2 live re-eval reveals inner_suit after outer_coat stripped");
  Check(Near(g1[0].hideValue, 6.f), "inner_suit strips straight to pure-nude state 6");

  // Step 3: strip $inner_suit -> 6 -> pure nude, 0 remaining garments!
  live["$inner_suit"] = g1[0].hideValue;
  auto g2 = EfmiIniEval::ExtractLiveGarments(0, mod, prog, live);
  Check(g2.empty(), "step 3 reaches pure nude with 0 remaining draggable garments");
 }

 // 12. Outfit-swap guard (TyphoeusMod style): multi-state $vest where state 4/5 swaps into a SHIRT/sweater
 // while hiding small accessories, whereas state 7 strips the vest to pure nude.
 {
  const std::string swapIni = R"ini(
[Constants]
global persist $vest = 0

[KeyVest]
$vest = 0, 1, 2, 3, 4, 5, 6, 7

[CommandList_Draw_Component2]
ib = ref Resource_IB
vb0 = ref Resource_VB0_C2
; Draw object "Component 2 Belt":
if $vest != 4 && $vest != 5 && $vest != 7
    drawindexed = 30, 0, 0
endif
; Draw object "Component 2 Strap":
if $vest != 4 && $vest != 5 && $vest != 7
    drawindexed = 30, 30, 0
endif

[CommandList_Draw_Component4]
ib = ref Resource_IB
vb0 = ref Resource_VB0_C4
; Draw object "Component 4 BodyTopBase":
if $vest != 4 && $vest != 5
    drawindexed = 120, 0, 0
endif
; Draw object "Component 4 BODYTOP_SHIRT":
if $vest == 4 || $vest == 5
    drawindexed = 120, 120, 0
endif

[CommandList_Draw_Component8]
ib = ref Resource_IB
vb0 = ref Resource_VB0_C8
; Draw object "Component 8 VEST":
if $vest == 0 || $vest == 1 || $vest == 2 || $vest == 3 || $vest == 6
    drawindexed = 90, 0, 0
endif
; Draw object "Component 8 VEST_SHIRT":
if $vest == 4 || $vest == 5
    drawindexed = 90, 90, 0
endif

[Resource_IB]
format = DXGI_FORMAT_R32_UINT
filename = Meshes/IB.buf
[Resource_VB0_C2]
stride = 16
filename = Meshes/C2.buf
[Resource_VB0_C4]
stride = 16
filename = Meshes/C4.buf
[Resource_VB0_C8]
stride = 16
filename = Meshes/C8.buf
)ini";
  auto mod = EfmiBridge::Parse(L"OutfitSwapTest/test.ini", swapIni, L"");
  auto prog = EfmiIniEval::Compile(swapIni, mod);
  std::map<std::string, float> live{{"$vest", 0.f}};
  auto g0 = EfmiIniEval::ExtractLiveGarments(0, mod, prog, live);
  Check(g0.size() == 1 && g0[0].controlBinding == "$vest", "detects $vest as single active garment");
  Check(Near(g0[0].hideValue, 7.f), "$vest must skip sweater/shirt swap states 4/5 and strip directly to vest-off state 7");
  live["$vest"] = g0[0].hideValue;
  auto g1 = EfmiIniEval::ExtractLiveGarments(0, mod, prog, live);
  Check(g1.empty(), "state 7 leaves 0 remaining garments");
 }

 // Optional ZERO-HARDCODING blind test over EVERY INI in a real mod folder!
 if (argc > 1) {
  const auto root = std::filesystem::path(std::u8string(argv[1], argv[1] + std::strlen(argv[1])));
  const auto t0 = std::chrono::steady_clock::now();
  auto scan = EfmiBridge::Discover(root, [](const auto& file, const auto& efmiRoot) {
   auto m = EfmiBridge::Parse(file, EfmiBridge::ReadFile(file), efmiRoot);
   ExternalMesh::ProbeAll(m);
   return m;
  });
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  std::cout << "Universal ZERO-HARDCODING blind scan (" << scan.mods.size() << " INIs) elapsed_ms=" << ms << "\n";
  for (int mi = 0; mi < static_cast<int>(scan.mods.size()); ++mi) {
   const auto& m = scan.mods[static_cast<size_t>(mi)];
   const auto ini = EfmiBridge::ReadFile(m.file);
   const auto prog = EfmiIniEval::Compile(ini, m);
   std::map<std::string, float> live;
   for (const auto& c : m.controls) live[EfmiBridge::Lower(c.binding)] = c.value;
   auto garments = EfmiIniEval::ExtractLiveGarments(mi, m, prog, live);
   std::cout << "  [" << mi << "] " << m.name << " (" << EfmiBridge::Utf8(m.file.filename()) << "): "
             << garments.size() << " live garments\n";
   for (const auto& g : garments) {
    std::set<std::string> res;
    for (const auto& d : g.draws) res.insert(d.vb0);
    std::cout << "      " << g.controlBinding << " (" << g.currentValue << " -> " << g.hideValue
              << ") draws=" << g.draws.size() << " vb0=";
    for (const auto& r : res) std::cout << r << " ";
    std::cout << "\n";
   }
   // Verify ArcaneFinal $vest includes main vest mesh on Component9 both initially AND after $legs=7,
   // and goes straight 0->3 (never dropping Component9 or stopping at VestAMMO state 2).
   if (EfmiBridge::Lower(m.name) == "arcanefinal") {
    bool sawVestComp9 = false;
    for (const auto& g : garments) {
     if (EfmiBridge::Lower(g.controlBinding) == "$vest") {
      Check(Near(g.hideValue, 3.f), "ArcaneFinal initial $vest strips directly to 3");
      for (const auto& d : g.draws) if (d.vb0 == "Resource_Component9_VB0") sawVestComp9 = true;
     }
    }
    Check(sawVestComp9, "ArcaneFinal initial $vest includes Component9 main vest draws");
    auto afterLegs = live;
    afterLegs["$legs"] = 7.f;
    auto gAfterLegs = EfmiIniEval::ExtractLiveGarments(mi, m, prog, afterLegs);
    bool sawVestAfterLegsComp9 = false;
    for (const auto& g : gAfterLegs) {
     if (EfmiBridge::Lower(g.controlBinding) == "$vest") {
      Check(Near(g.hideValue, 3.f), "ArcaneFinal $vest after $legs=7 still strips directly to 3");
      for (const auto& d : g.draws) if (d.vb0 == "Resource_Component9_VB0") sawVestAfterLegsComp9 = true;
     }
    }
    Check(sawVestAfterLegsComp9, "ArcaneFinal $vest after $legs=7 still includes Component9 main vest draws");
   }
   if (EfmiBridge::Lower(m.name) == "typhoeusmod") {
    for (const auto& g : garments) {
     if (EfmiBridge::Lower(g.controlBinding) == "$vest") {
      Check(Near(g.hideValue, 7.f), "TyphoeusMod $vest strips cleanly to 7 (never sweater state 5)");
     }
    }
   }
   // Multi-order strip simulation: verify BOTH forward (front), reverse (back), and middle-first
   // strip orders converge to 0 remaining garments with zero order-dependent deadlocks!
   if (!garments.empty()) {
    for (int orderMode = 0; orderMode < 3; ++orderMode) {
     std::map<std::string, float> simLive;
     for (const auto& c : m.controls) simLive[EfmiBridge::Lower(c.binding)] = c.value;
     int steps = 0;
     std::vector<std::string> trace;
     while (steps < 20) {
      auto cur = EfmiIniEval::ExtractLiveGarments(mi, m, prog, simLive);
      if (cur.empty()) break;
      const size_t idx = (orderMode == 0) ? 0 : (orderMode == 1 ? cur.size() - 1 : cur.size() / 2);
      const auto& pick = cur[idx];
      trace.push_back(pick.controlBinding + ":" + std::to_string(int(std::lround(pick.currentValue))) +
                      "->" + std::to_string(int(std::lround(pick.hideValue))));
      simLive[EfmiBridge::Lower(pick.controlBinding)] = pick.hideValue;
      ++steps;
     }
     auto rem = EfmiIniEval::ExtractLiveGarments(mi, m, prog, simLive);
     if (orderMode == 0) {
      std::cout << "      strip-all convergence: steps=" << steps << " remaining=" << rem.size() << " [";
      for (size_t k = 0; k < trace.size(); ++k) std::cout << (k ? ", " : "") << trace[k];
      std::cout << "]\n";
     }
     Check(rem.empty(), "universal multi-order strip-all converges cleanly to 0 remaining garments with zero bounce/deadlock");
    }
   }
  }
 }

 std::cout << "ClothPull parser, projection, resistance, rebound & soft-selection tests passed.\n";
 return 0;
}
