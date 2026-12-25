#include "ejaculation_liquid_d3d11.h"
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <vector>

namespace EaiLiquidD3D {
namespace {

using D3D11CreateDeviceFn = HRESULT(WINAPI*)(
 IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
 ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
using D3DCompileFn = HRESULT(WINAPI*)(
 LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR,
 UINT, UINT, ID3DBlob**, ID3DBlob**);
using DrawIndexedFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT);
using DrawIndexedInstancedFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);

struct alignas(16) LiquidCBData {
 float viewProj[16]{};
 float camPos[4]{};   // xyz = camera world pos, w = 1.0
 float lightDir[4]{}; // xyz = normalized key light dir, w = hdrBoost
};

// Stylized Anime Translucent Glossy Viscous Liquid Shader (HLSL 5.0):
// - True alpha-blended translucency (thin stretched tendrils clearer ~0.42, thick blobs creamier ~0.78)
// - Bright creamy Fresnel meniscus rim (thick luminous milky-white silhouette edge)
// - Dual-lobe glossy anime wet specular highlights (razor-sharp wet shine + soft broad glaze)
// - Soft warm-ivory to cool-milk cel-wrap shading with subsurface glow (ZERO matte gray or chrome metal!)
constexpr const char* kLiquidVsHlsl = R"(
cbuffer LiquidCB : register(b0) {
 column_major float4x4 gViewProj;
 float4 gCamPos;
 float4 gLightDir;
};

struct VSIn {
 float3 pos   : POSITION;
 float3 norm  : NORMAL;
 float2 param : TEXCOORD0;
};

struct VSOut {
 float4 svPos    : SV_POSITION;
 float3 worldPos : TEXCOORD0;
 float3 worldNrm : TEXCOORD1;
 float2 param    : TEXCOORD2;
};

VSOut VSMain(VSIn i) {
 VSOut o;
 o.svPos = mul(gViewProj, float4(i.pos, 1.0));
 o.worldPos = i.pos;
 o.worldNrm = i.norm;
 o.param = i.param;
 return o;
}
)";

constexpr const char* kLiquidPsHlsl = R"(
cbuffer LiquidCB : register(b0) {
 column_major float4x4 gViewProj;
 float4 gCamPos;
 float4 gLightDir;
};

struct VSOut {
 float4 svPos    : SV_POSITION;
 float3 worldPos : TEXCOORD0;
 float3 worldNrm : TEXCOORD1;
 float2 param    : TEXCOORD2;
};

float4 PSMain(VSOut i) : SV_TARGET {
 float3 N = normalize(i.worldNrm);
 float3 V = normalize(gCamPos.xyz - i.worldPos);
 if (dot(N, V) < 0.0) N = -N;

 float3 L = normalize(gLightDir.xyz);
 float3 H = normalize(L + V);
 // Secondary studio-fill wet reflection light slightly above & left of camera so droplets ALWAYS gleam!
 float3 L2 = normalize(V * 0.62 + float3(0.28, 0.74, 0.0));
 float3 H2 = normalize(L2 + V);

 float NdotV  = saturate(dot(N, V));
 float NdotL  = dot(N, L) * 0.5 + 0.5;
 float NdotH  = saturate(dot(N, H));
 float NdotH2 = saturate(dot(N, H2));

 float thickness = saturate(i.param.x);
 float fade      = saturate(i.param.y);

 // 1. Linear HDR anime creamy milky-white body (warm ivory highlight -> cool-milky translucent shade)
 //    Calibrated for Endfield's linear HDR Forward RT -> ACES Filmic Tonemapping + Bloom!
 float3 litCream  = float3(1.22, 1.18, 1.08);
 float3 shadeMilk = float3(0.46, 0.50, 0.58);
 float wrapTone   = smoothstep(0.18, 0.80, NdotL);
 float3 bodyColor = lerp(shadeMilk, litCream, wrapTone);

 // Subtle subsurface cream translucency in thin & mid-angle regions
 float sss = pow(saturate(1.0 - NdotV), 1.35) * (1.0 - thickness * 0.42);
 bodyColor += float3(0.26, 0.24, 0.19) * sss;

 // 2. Thick glossy Fresnel meniscus rim (signature wet gel/cum luminous white silhouette border!)
 float fresnel = pow(saturate(1.0 - NdotV), 2.0);
 float3 rimColor = float3(1.95, 1.92, 1.84);
 bodyColor = lerp(bodyColor, rimColor, fresnel * 0.78);

 // 3. Sharp glossy anime wet specular highlights (crisp paint-like shine + soft wet glaze + HDR gleam)
 float sharpSpec1 = smoothstep(0.922, 0.966, NdotH);
 float sharpSpec2 = smoothstep(0.932, 0.978, NdotH2) * 0.88;
 float broadSheen = pow(max(NdotH, NdotH2), 32.0) * 0.28;
 float spec = saturate(max(sharpSpec1, sharpSpec2) + broadSheen);
 float3 finalRgb = (bodyColor + float3(3.20, 3.18, 3.10) * spec) * gLightDir.w;

 // 4. True translucent alpha (~60% opacity): silky see-through body with glossy Fresnel rim & wet highlights
 float baseAlpha = lerp(0.36, 0.58, thickness);
 float finalAlpha = clamp(baseAlpha + fresnel * 0.16 + max(sharpSpec1, sharpSpec2) * 0.22, 0.0, 0.74) * fade;
 return float4(finalRgb, finalAlpha);
}
)";

// Universal HypnoWorker skinned female NPC body shader (HLSL 5.0):
// GPU-skins 21 Bip001 bones per vertex, samples full-mip BC1 skin texture (sRGB->linear),
// renders opaque with hardware depth write & Endfield-matched soft NPR toon skin shading.
struct alignas(16) NpcBodyCBData {
 float viewProj[16]{};
 float camPos[4]{};
 float lightDir[4]{}; // xyz = normalized key light dir, w = hdrBoost
 float skinTint[4]{}; // HWB1: tint rgb; HWB2: target linear NPC skin RGB; w = rimStrength
 float skinBase[4]{}; // HWB2: source neutral Perlica linear skin RGB; w = 1.0 (HWB2) / 0.0 (HWB1)
 float bones[EaiNpcBody::kMaxBones * 16]{};
};

constexpr const char* kNpcBodyVsHlsl = R"(
cbuffer NpcBodyCB : register(b0) {
 column_major float4x4 gViewProj;
 float4 gCamPos;
 float4 gLightDir;
 float4 gSkinTint;
 float4 gSkinBase;
 column_major float4x4 gBones[24];
};

struct VSIn {
 float3 pos  : POSITION;
 float3 norm : NORMAL;
 float2 uv   : TEXCOORD0;
 uint4  bIdx : BLENDINDICES;
 float4 wt   : BLENDWEIGHT;
};

struct VSOut {
 float4 svPos    : SV_POSITION;
 float3 worldPos : TEXCOORD0;
 float3 worldNrm : TEXCOORD1;
 float2 uv       : TEXCOORD2;
 float3 localPos : TEXCOORD3;
};

VSOut VSMain(VSIn i) {
 float4x4 skin =
  gBones[min(i.bIdx.x, 23u)] * i.wt.x +
  gBones[min(i.bIdx.y, 23u)] * i.wt.y +
  gBones[min(i.bIdx.z, 23u)] * i.wt.z +
  gBones[min(i.bIdx.w, 23u)] * i.wt.w;
 float4 wp = mul(skin, float4(i.pos, 1.0));
 float3 wn = mul((float3x3)skin, i.norm);
 VSOut o;
 o.svPos = mul(gViewProj, wp);
 o.worldPos = wp.xyz;
 o.worldNrm = wn;
 o.uv = i.uv;
 o.localPos = i.pos;
 return o;
}
)";

constexpr const char* kNpcBodyPsHlsl = R"(
cbuffer NpcBodyCB : register(b0) {
 column_major float4x4 gViewProj;
 float4 gCamPos; // w = underwearMask (1.0 = Stage 1 bra+panties, 0.0 = Stage 2 nude)
 float4 gLightDir;
 float4 gSkinTint;
 float4 gSkinBase; // w > 0.5 = HWB2 Perlica1.1 body with per-NPC melanin-aware skin adaptation
 column_major float4x4 gBones[24];
};
Texture2D gSkinTex : register(t0);
SamplerState gSkinSamp : register(s0);

struct VSOut {
 float4 svPos    : SV_POSITION;
 float3 worldPos : TEXCOORD0;
 float3 worldNrm : TEXCOORD1;
 float2 uv       : TEXCOORD2;
 float3 localPos : TEXCOORD3;
};

float4 PSMain(VSOut i) : SV_TARGET {
 float3 albedo;
 if (gSkinBase.w > 0.5) {
  // === HWB2: Perlica1.1 universal female nude body (lossless 2K BC7_UNORM_SRGB, tattoo-free) ===
  float3 raw = gSkinTex.Sample(gSkinSamp, i.uv).rgb;
  float3 baseLin = max(gSkinBase.rgb, float3(0.05, 0.05, 0.05));
  float3 targetLin = clamp(gSkinTint.rgb, float3(0.06, 0.04, 0.03), float3(0.95, 0.90, 0.88));
  float baseGR = baseLin.g / max(baseLin.r, 0.001);
  float gr = raw.g / max(raw.r, 0.001);
  // Intimate blush mask relative to Perlica's neutral skin g/r (isolates nipples, areola, vulva, inner folds)
  float blush = smoothstep(baseGR - 0.05, baseGR - 0.30, gr);
  // Multiplicative color transfer matches ANY Valley IV NPC (fair / ivory / cool / olive / wheat / deep brown)
  float3 ratio = targetLin / baseLin;
  float3 skinCol = raw * ratio;
  // Melanin-aware intimate pigment: fair -> soft rosy-pink, tan -> terracotta-rose, dark -> cocoa-berry
  float3 intimateCol = targetLin * float3(0.82, 0.42, 0.40);
  albedo = lerp(skinCol, intimateCol, blush * 0.52);

  // Stage 1 fitted Endfield sports bra & panties in Perlica A-pose rest space (tight cup/ribcage fit, zero arm/armpit spill!)
  if (gCamPos.w > 0.5) {
   float lx = i.localPos.x;
   float ly = i.localPos.y;
   float lz = i.localPos.z;
   float ax = abs(lx);
   float braMaxX = (lz > 0.015) ? 0.122 : 0.114;
   float braTopY = 1.320 - smoothstep(0.085, 0.125, ax) * 0.055;
   bool inBra = ((ly >= 1.190 && ly <= 1.262 && ax <= 0.118) ||
                 (lz > 0.005 && ly >= 1.190 && ly <= braTopY && ax <= braMaxX) ||
                 (ly >= 1.255 && ly <= 1.375 && ax >= 0.048 && ax <= 0.068));
   bool braTrim = inBra && (ly <= 1.205);
   float tHip = saturate(ax / 0.145);
   float pBot = (lz >= 0.0) ? (0.875 + 0.105 * tHip) : (0.875 + 0.088 * tHip);
   float pTop = 1.035 - ((lz >= 0.0) ? (0.024 * (1.0 - tHip)) : 0.0);
   bool inPanty = (ly >= pBot && ly <= pTop && ax <= 0.185);
   bool pantyTrim = inPanty && (ly >= pTop - 0.015);
   if (inBra || inPanty) {
    albedo = (braTrim || pantyTrim) ? float3(0.14, 0.14, 0.18) : float3(0.80, 0.81, 0.85);
   }
  }
 } else {
  // === HWB1 fallback: Kikyo legacy body ===
  float3 raw = gSkinTex.Sample(gSkinSamp, i.uv).rgb * gSkinTint.rgb;
  float gr = raw.g / max(raw.r, 0.001);
  float roseMask = smoothstep(0.405, 0.300, gr);
  float neckFix = 1.0 + 0.12 * saturate((i.localPos.y - 1.03) / 0.10);
  float3 matched = float3(
   raw.r * (0.94 + 0.06 * neckFix),
   raw.g * (0.65 / 0.40) * neckFix,
   raw.b * (0.57 / 0.28) * neckFix
  );
  matched = matched / (1.0 + 0.14 * matched);
  float lum = dot(matched, float3(0.299, 0.587, 0.114));
  float3 efSkin = lerp(matched, float3(lum * 1.05 + 0.015, lum * 0.99 + 0.012, lum * 0.93 + 0.010), 0.35);
  albedo = lerp(efSkin, float3(0.66, 0.34, 0.32), roseMask * 0.72);

  if (gCamPos.w > 0.5) {
   float lx = i.localPos.x;
   float ly = i.localPos.y;
   float lz = i.localPos.z;
   float ax = abs(lx);
   bool inBra = ((ly >= 0.882 && ly <= 0.960) ||
                 (lz > 0.005 && ly >= 0.882 && ly <= 1.018 && ax <= 0.125) ||
                 (ly >= 0.945 && ly <= 1.088 && ax >= 0.044 && ax <= 0.066));
   bool braTrim = inBra && (ly <= 0.896);
   float tHip = saturate(ax / 0.135);
   float pBot = (lz >= 0.0) ? (0.555 + 0.115 * tHip) : (0.555 + 0.095 * tHip);
   float pTop = 0.725 - ((lz >= 0.0) ? (0.025 * (1.0 - tHip)) : 0.0);
   bool inPanty = (ly >= pBot && ly <= pTop && ax <= 0.19);
   bool pantyTrim = inPanty && (ly >= pTop - 0.015);
   if (inBra || inPanty) {
    albedo = (braTrim || pantyTrim) ? float3(0.16, 0.16, 0.20) : float3(0.80, 0.81, 0.85);
   }
  }
 }

 float3 N = normalize(i.worldNrm);
 float3 V = normalize(gCamPos.xyz - i.worldPos);
 if (dot(N, V) < 0.0) N = -N;
 float3 L = normalize(gLightDir.xyz);
 float3 H = normalize(L + V);

 float halfL = dot(N, L) * 0.5 + 0.5;
 // Endfield NPR neutral skin ramp: cool-peach shadow -> true target albedo (zero red blow-out after ACES!)
 float cel = smoothstep(0.28, 0.58, halfL);
 float sss = exp(-pow((halfL - 0.45) * 4.5, 2.0)) * (gCamPos.w > 0.5 ? 0.02 : 0.04);
 float3 shadeColor = albedo * float3(0.76, 0.69, 0.67) + float3(sss * 0.18, sss * 0.09, sss * 0.07);
 float3 litColor = albedo;
 float hemi = saturate(N.y * 0.5 + 0.5);
 float3 color = lerp(shadeColor, litColor, cel) + albedo * (0.05 * hemi);

 // Subtle neutral Fresnel rim + delicate glossy anime sheen matching Endfield native faces
 float NdotV = saturate(dot(N, V));
 float rim = pow(saturate(1.0 - NdotV), 3.0) * (gSkinTint.w * 0.28);
 color += albedo * float3(1.00, 0.97, 0.95) * rim;

 float spec = pow(saturate(dot(N, H)), 36.0) * (gCamPos.w > 0.5 ? 0.015 : 0.045);
 color += float3(spec, spec * 0.97, spec * 0.94);

 return float4(color * gLightDir.w, 1.0);
}
)";

struct NpcBodyGpuResources {
 ID3D11Device* device = nullptr;
 ID3D11VertexShader* vs = nullptr;
 ID3D11PixelShader* ps = nullptr;
 ID3D11InputLayout* il = nullptr;
 ID3D11Buffer* cb = nullptr;
 ID3D11Buffer* vb = nullptr;
 ID3D11Buffer* ib = nullptr;
 ID3D11Texture2D* tex = nullptr;
 ID3D11ShaderResourceView* srv = nullptr;
 ID3D11SamplerState* samp = nullptr;
 ID3D11BlendState* blendOpaque = nullptr;
 ID3D11DepthStencilState* dssRevZWrite = nullptr;
 ID3D11DepthStencilState* dssStdZWrite = nullptr;
 ID3D11RasterizerState* rsNoCull = nullptr;
 uint32_t indexCount = 0;
 uint32_t vertCount = 0;
 DXGI_FORMAT indexFmt = DXGI_FORMAT_R16_UINT;
 uint64_t uploadedAssetGen = 0;
 bool initFailed = false;

 void ReleaseGeometry() {
  if (vb) { vb->Release(); vb = nullptr; }
  if (ib) { ib->Release(); ib = nullptr; }
  if (srv) { srv->Release(); srv = nullptr; }
  if (tex) { tex->Release(); tex = nullptr; }
  indexCount = 0;
  vertCount = 0;
  uploadedAssetGen = 0;
 }
 void Release() {
  ReleaseGeometry();
  if (vs) { vs->Release(); vs = nullptr; }
  if (ps) { ps->Release(); ps = nullptr; }
  if (il) { il->Release(); il = nullptr; }
  if (cb) { cb->Release(); cb = nullptr; }
  if (samp) { samp->Release(); samp = nullptr; }
  if (blendOpaque) { blendOpaque->Release(); blendOpaque = nullptr; }
  if (dssRevZWrite) { dssRevZWrite->Release(); dssRevZWrite = nullptr; }
  if (dssStdZWrite) { dssStdZWrite->Release(); dssStdZWrite = nullptr; }
  if (rsNoCull) { rsNoCull->Release(); rsNoCull = nullptr; }
  if (device) { device->Release(); device = nullptr; }
  initFailed = false;
 }
};

struct HookSlot {
 void* target = nullptr;
 uint64_t handle = 0;
};

struct LiquidGpuResources {
 ID3D11Device* device = nullptr;
 ID3D11VertexShader* vs = nullptr;
 ID3D11PixelShader* ps = nullptr;
 ID3D11InputLayout* il = nullptr;
 ID3D11Buffer* cb = nullptr;
 ID3D11Buffer* vb = nullptr;
 ID3D11Buffer* ib = nullptr;
 size_t vbCapacity = 0;
 size_t ibCapacity = 0;
 ID3D11BlendState* blendAlpha = nullptr;
 ID3D11DepthStencilState* dssRevZ = nullptr;
 ID3D11DepthStencilState* dssStdZ = nullptr;
 ID3D11RasterizerState* rsFrontCCW = nullptr;
 ID3D11RasterizerState* rsFrontCW = nullptr;
 bool initFailed = false;

 void Release() {
  if (vs) { vs->Release(); vs = nullptr; }
  if (ps) { ps->Release(); ps = nullptr; }
  if (il) { il->Release(); il = nullptr; }
  if (cb) { cb->Release(); cb = nullptr; }
  if (vb) { vb->Release(); vb = nullptr; }
  if (ib) { ib->Release(); ib = nullptr; }
  if (blendAlpha) { blendAlpha->Release(); blendAlpha = nullptr; }
  if (dssRevZ) { dssRevZ->Release(); dssRevZ = nullptr; }
  if (dssStdZ) { dssStdZ->Release(); dssStdZ = nullptr; }
  if (rsFrontCCW) { rsFrontCCW->Release(); rsFrontCCW = nullptr; }
  if (rsFrontCW) { rsFrontCW->Release(); rsFrontCW = nullptr; }
  if (device) { device->Release(); device = nullptr; }
  vbCapacity = 0;
  ibCapacity = 0;
  initFailed = false;
 }
};

struct State {
 const BE_ThirdPartyHostV1* host = nullptr;
 std::string moduleId;
 bool hookReady = false;

 HookSlot drawImm{};
 HookSlot drawDef{};
 HookSlot drawInstImm{};
 HookSlot drawInstDef{};
 DrawIndexedFn origDrawImm = nullptr;
 DrawIndexedFn origDrawDef = nullptr;
 DrawIndexedInstancedFn origDrawInstImm = nullptr;
 DrawIndexedInstancedFn origDrawInstDef = nullptr;

 std::atomic_bool active{false};
 std::atomic<uint32_t> markerIndexCount{0};
 std::atomic<uint32_t> eyeDrawToggle{0};

 std::mutex markerMutex;
 ID3D11ShaderResourceView* markerSrv = nullptr;
 ID3D11Resource* markerRes = nullptr;

 std::mutex frameMutex;
 EjaculationLiquid::FluidMeshData mesh;
 CameraSnapshot mainCam{};
 CameraSnapshot eyeCam[2]{};
 uint32_t vrEyeW = 0;
 uint32_t vrEyeH = 0;
 PoseMath::Vector3 lightDir{0.35f, 0.85f, 0.38f};

 std::mutex gpuMutex;
 LiquidGpuResources gpu{};
 ID3DBlob* precompiledVs = nullptr;
 ID3DBlob* precompiledPs = nullptr;
 std::atomic_bool faulted{false};

 std::atomic<uint64_t> drawsRendered{0};
 std::atomic<uint32_t> lastRtvFmt{0};
 std::atomic<uint32_t> lastDsvFmt{0};
 std::atomic<bool> lastReverseZ{true};
 std::atomic<bool> lastFlipY{true};
 std::atomic<uint32_t> lastVerts{0};
 std::atomic<uint32_t> lastIndices{0};

 std::atomic_bool drawSkipActive{false};
 std::mutex drawSkipMutex;
 std::vector<DrawSkipRule> drawSkipRules;
 std::atomic<uint64_t> drawSkippedCount{0};
 std::atomic<uint64_t> drawNearMissCount{0};
 std::atomic<uint32_t> drawLastIdxCount{0};
 std::atomic<uint32_t> drawLastStartIdx{0};
 std::atomic<int32_t> drawLastBaseVert{0};
 std::atomic<uint32_t> drawLastIbWidth{0};

 // Universal skinned NPC body state
 std::atomic_bool npcBodyActive{false};
 std::atomic_bool npcBodyAssetReady{false};
 std::atomic_bool npcBodyFaulted{false};
 std::atomic<uint64_t> npcBodyDraws{0};
 std::atomic<uint32_t> npcBodyLastVerts{0};
 std::atomic<uint32_t> npcBodyLastIndices{0};
 std::atomic<uint64_t> npcBodyAssetGen{0};
 std::mutex npcBodyAssetMutex;
 EaiNpcBody::HwbAsset npcBodyAsset;
 std::mutex npcBodyFrameMutex;
 EaiNpcBody::NpcBodyFrame npcBodyFrame;
 CameraSnapshot npcBodyCam{};
 PoseMath::Vector3 npcBodyLight{0.35f, 0.85f, 0.38f};
 NpcBodyGpuResources npcBodyGpu{};
 ID3DBlob* precompiledBodyVs = nullptr;
 ID3DBlob* precompiledBodyPs = nullptr;
} g;

D3DCompileFn LoadD3DCompile() {
 HMODULE mod = GetModuleHandleW(L"d3dcompiler_47.dll");
 if (!mod) mod = LoadLibraryW(L"d3dcompiler_47.dll");
 if (!mod) {
  wchar_t sysDir[MAX_PATH]{};
  if (GetSystemDirectoryW(sysDir, MAX_PATH)) {
   const auto p = std::filesystem::path(sysDir) / L"d3dcompiler_47.dll";
   mod = LoadLibraryW(p.c_str());
  }
 }
 return mod ? reinterpret_cast<D3DCompileFn>(GetProcAddress(mod, "D3DCompile")) : nullptr;
}

bool CompileShaderPair(ID3DBlob** outVs, ID3DBlob** outPs, std::string& outErr) {
 *outVs = nullptr;
 *outPs = nullptr;
 auto compileFn = LoadD3DCompile();
 if (!compileFn) {
  outErr = "d3dcompiler_47.dll unavailable";
  return false;
 }
 ID3DBlob* errBlob = nullptr;
 HRESULT hr = compileFn(kLiquidVsHlsl, std::strlen(kLiquidVsHlsl), "EaiLiquidVS",
                        nullptr, nullptr, "VSMain", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, outVs, &errBlob);
 if (FAILED(hr) || !*outVs) {
  outErr = "VS compile failed";
  if (errBlob) {
   outErr += ": ";
   outErr.append(static_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize());
   errBlob->Release();
  }
  return false;
 }
 if (errBlob) { errBlob->Release(); errBlob = nullptr; }

 hr = compileFn(kLiquidPsHlsl, std::strlen(kLiquidPsHlsl), "EaiLiquidPS",
                nullptr, nullptr, "PSMain", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, outPs, &errBlob);
 if (FAILED(hr) || !*outPs) {
  outErr = "PS compile failed";
  if (errBlob) {
   outErr += ": ";
   outErr.append(static_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize());
   errBlob->Release();
  }
  (*outVs)->Release();
  *outVs = nullptr;
  return false;
 }
 if (errBlob) errBlob->Release();
 return true;
}

bool CompileNpcBodyShaderPair(ID3DBlob** outVs, ID3DBlob** outPs, std::string& outErr) {
 *outVs = nullptr;
 *outPs = nullptr;
 auto compileFn = LoadD3DCompile();
 if (!compileFn) { outErr = "d3dcompiler_47.dll unavailable"; return false; }
 ID3DBlob* errBlob = nullptr;
 HRESULT hr = compileFn(kNpcBodyVsHlsl, std::strlen(kNpcBodyVsHlsl), "EaiNpcBodyVS",
                        nullptr, nullptr, "VSMain", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, outVs, &errBlob);
 if (FAILED(hr) || !*outVs) {
  outErr = "NpcBody VS failed";
  if (errBlob) { outErr += ": "; outErr.append(static_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize()); errBlob->Release(); }
  return false;
 }
 if (errBlob) { errBlob->Release(); errBlob = nullptr; }
 hr = compileFn(kNpcBodyPsHlsl, std::strlen(kNpcBodyPsHlsl), "EaiNpcBodyPS",
                nullptr, nullptr, "PSMain", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, outPs, &errBlob);
 if (FAILED(hr) || !*outPs) {
  outErr = "NpcBody PS failed";
  if (errBlob) { outErr += ": "; outErr.append(static_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize()); errBlob->Release(); }
  (*outVs)->Release(); *outVs = nullptr;
  return false;
 }
 if (errBlob) errBlob->Release();
 return true;
}

bool EnsureNpcBodyGpu(ID3D11Device* dev) {
 if (!dev || !g.precompiledBodyVs || !g.precompiledBodyPs) return false;
 if (g.npcBodyGpu.device != dev) g.npcBodyGpu.Release();
 if (g.npcBodyGpu.initFailed) return false;
 if (!g.npcBodyGpu.device) {
  g.npcBodyGpu.device = dev;
  g.npcBodyGpu.device->AddRef();
  bool ok = SUCCEEDED(dev->CreateVertexShader(g.precompiledBodyVs->GetBufferPointer(), g.precompiledBodyVs->GetBufferSize(), nullptr, &g.npcBodyGpu.vs)) &&
            SUCCEEDED(dev->CreatePixelShader(g.precompiledBodyPs->GetBufferPointer(), g.precompiledBodyPs->GetBufferSize(), nullptr, &g.npcBodyGpu.ps));
  if (ok) {
   const D3D11_INPUT_ELEMENT_DESC layout[]{
    {"POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"NORMAL",       0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT,   0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"BLENDWEIGHT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
   };
   ok = SUCCEEDED(dev->CreateInputLayout(layout, 5, g.precompiledBodyVs->GetBufferPointer(), g.precompiledBodyVs->GetBufferSize(), &g.npcBodyGpu.il));
  }
  if (ok) {
   D3D11_BUFFER_DESC cbd{};
   cbd.ByteWidth = sizeof(NpcBodyCBData);
   cbd.Usage = D3D11_USAGE_DYNAMIC;
   cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
   cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
   ok = SUCCEEDED(dev->CreateBuffer(&cbd, nullptr, &g.npcBodyGpu.cb));
  }
  if (ok) {
   D3D11_SAMPLER_DESC sd{};
   sd.Filter = D3D11_FILTER_ANISOTROPIC;
   sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
   sd.MaxAnisotropy = 4;
   sd.MaxLOD = D3D11_FLOAT32_MAX;
   ok = SUCCEEDED(dev->CreateSamplerState(&sd, &g.npcBodyGpu.samp));
  }
  if (ok) {
   D3D11_BLEND_DESC bd{};
   bd.RenderTarget[0].BlendEnable = FALSE;
   bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
   ok = SUCCEEDED(dev->CreateBlendState(&bd, &g.npcBodyGpu.blendOpaque));
  }
  if (ok) {
   D3D11_DEPTH_STENCIL_DESC dsd{};
   dsd.DepthEnable = TRUE;
   dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
   dsd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
   ok = SUCCEEDED(dev->CreateDepthStencilState(&dsd, &g.npcBodyGpu.dssRevZWrite));
   if (ok) {
    dsd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    ok = SUCCEEDED(dev->CreateDepthStencilState(&dsd, &g.npcBodyGpu.dssStdZWrite));
   }
  }
  if (ok) {
   D3D11_RASTERIZER_DESC rsd{};
   rsd.FillMode = D3D11_FILL_SOLID;
   rsd.CullMode = D3D11_CULL_NONE;
   rsd.DepthClipEnable = TRUE;
   ok = SUCCEEDED(dev->CreateRasterizerState(&rsd, &g.npcBodyGpu.rsNoCull));
  }
  if (!ok) { g.npcBodyGpu.Release(); g.npcBodyGpu.initFailed = true; return false; }
 }
 const uint64_t gen = g.npcBodyAssetGen.load(std::memory_order_acquire);
 if (gen != 0 && g.npcBodyGpu.uploadedAssetGen != gen) {
  g.npcBodyGpu.ReleaseGeometry();
  std::lock_guard lock(g.npcBodyAssetMutex);
  const auto& a = g.npcBodyAsset;
  if (!a.Valid()) return false;
  D3D11_BUFFER_DESC vbd{};
  vbd.ByteWidth = UINT(a.vertices.size() * sizeof(EaiNpcBody::HwbVertex));
  vbd.Usage = D3D11_USAGE_IMMUTABLE;
  vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
  D3D11_SUBRESOURCE_DATA vinit{a.vertices.data(), 0, 0};
  D3D11_BUFFER_DESC ibd{};
  const bool useIdx32 = a.isV2;
  ibd.ByteWidth = UINT(useIdx32 ? (a.indices32.size() * sizeof(uint32_t)) : (a.indices.size() * sizeof(uint16_t)));
  ibd.Usage = D3D11_USAGE_IMMUTABLE;
  ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
  D3D11_SUBRESOURCE_DATA iinit{useIdx32 ? static_cast<const void*>(a.indices32.data()) : static_cast<const void*>(a.indices.data()), 0, 0};
  bool ok = SUCCEEDED(dev->CreateBuffer(&vbd, &vinit, &g.npcBodyGpu.vb)) &&
            SUCCEEDED(dev->CreateBuffer(&ibd, &iinit, &g.npcBodyGpu.ib));
  if (ok) {
   // Upload BC7_UNORM_SRGB (HWB2 Perlica1.1, 16B/block) or BC1_UNORM_SRGB (HWB1 Kikyo, 8B/block)
   const bool isBc7 = (a.header.texFormat == EaiNpcBody::kTexFmtBC7Srgb);
   const uint32_t blockBytes = isBc7 ? 16u : 8u;
   std::vector<D3D11_SUBRESOURCE_DATA> mips;
   size_t offset = 0;
   uint32_t mw = a.header.texWidth, mh = a.header.texHeight;
   while (mw >= 1 && mh >= 1) {
    const uint32_t bw = (mw + 3u) / 4u;
    const uint32_t bh = (mh + 3u) / 4u;
    const uint32_t pitch = bw * blockBytes;
    const uint32_t sz = pitch * bh;
    if (offset + sz > a.texBytes.size()) break;
    D3D11_SUBRESOURCE_DATA sd{};
    sd.pSysMem = a.texBytes.data() + offset;
    sd.SysMemPitch = pitch;
    mips.push_back(sd);
    offset += sz;
    if (mw == 1 && mh == 1) break;
    mw = (mw > 1) ? (mw >> 1) : 1;
    mh = (mh > 1) ? (mh >> 1) : 1;
   }
   D3D11_TEXTURE2D_DESC td{};
   td.Width = a.header.texWidth;
   td.Height = a.header.texHeight;
   td.MipLevels = UINT(mips.size());
   td.ArraySize = 1;
   td.Format = isBc7 ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC1_UNORM_SRGB;
   td.SampleDesc.Count = 1;
   td.Usage = D3D11_USAGE_IMMUTABLE;
   td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
   ok = !mips.empty() &&
        SUCCEEDED(dev->CreateTexture2D(&td, mips.data(), &g.npcBodyGpu.tex)) &&
        SUCCEEDED(dev->CreateShaderResourceView(g.npcBodyGpu.tex, nullptr, &g.npcBodyGpu.srv));
  }
  if (!ok) { g.npcBodyGpu.ReleaseGeometry(); return false; }
  g.npcBodyGpu.vertCount = UINT(a.vertices.size());
  g.npcBodyGpu.indexCount = UINT(useIdx32 ? a.indices32.size() : a.indices.size());
  g.npcBodyGpu.indexFmt = useIdx32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
  g.npcBodyGpu.uploadedAssetGen = gen;
 }
 return g.npcBodyGpu.vb && g.npcBodyGpu.ib && g.npcBodyGpu.srv && g.npcBodyGpu.indexCount >= 3;
}

void SafeExecuteNpcBodyDraw(ID3D11DeviceContext* ctx,
                            DrawIndexedFn realDrawIndexed,
                            const EaiNpcBody::NpcBodyFrame& frame,
                            const CameraSnapshot& cam,
                            const PoseMath::Vector3& lightDir,
                            bool isHdr) {
 __try {
  if (!ctx || !realDrawIndexed || !frame.active || !cam.valid) return;
  ID3D11DepthStencilState* origDss = nullptr; UINT origStencilRef = 0;
  ctx->OMGetDepthStencilState(&origDss, &origStencilRef);
  bool reverseZ = true;
  if (origDss) {
   D3D11_DEPTH_STENCIL_DESC dd{}; origDss->GetDesc(&dd);
   reverseZ = (dd.DepthFunc == D3D11_COMPARISON_GREATER || dd.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL);
  }
  ID3D11RasterizerState* origRs = nullptr;
  ctx->RSGetState(&origRs);
  bool flipY = true;
  if (origRs) {
   D3D11_RASTERIZER_DESC rd{}; origRs->GetDesc(&rd);
   flipY = (rd.CullMode != D3D11_CULL_NONE) ? (rd.FrontCounterClockwise != FALSE) : true;
  }
  ID3D11VertexShader* origVs = nullptr; ID3D11PixelShader* origPs = nullptr;
  ID3D11GeometryShader* origGs = nullptr; ID3D11HullShader* origHs = nullptr; ID3D11DomainShader* origDs = nullptr;
  ID3D11InputLayout* origIl = nullptr; D3D11_PRIMITIVE_TOPOLOGY origTopo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  ID3D11Buffer* origVb = nullptr; UINT origVbStride = 0, origVbOffset = 0;
  ID3D11Buffer* origIb = nullptr; DXGI_FORMAT origIbFmt = DXGI_FORMAT_UNKNOWN; UINT origIbOffset = 0;
  ID3D11Buffer* origVsCb = nullptr; ID3D11Buffer* origPsCb = nullptr;
  ID3D11ShaderResourceView* origSrv = nullptr; ID3D11SamplerState* origSamp = nullptr;
  ID3D11BlendState* origBlend = nullptr; float origBlendFactor[4]{}; UINT origSampleMask = 0xFFFFFFFFu;
  ctx->VSGetShader(&origVs, nullptr, nullptr); ctx->PSGetShader(&origPs, nullptr, nullptr);
  ctx->GSGetShader(&origGs, nullptr, nullptr); ctx->HSGetShader(&origHs, nullptr, nullptr); ctx->DSGetShader(&origDs, nullptr, nullptr);
  ctx->IAGetInputLayout(&origIl); ctx->IAGetPrimitiveTopology(&origTopo);
  ctx->IAGetVertexBuffers(0, 1, &origVb, &origVbStride, &origVbOffset);
  ctx->IAGetIndexBuffer(&origIb, &origIbFmt, &origIbOffset);
  ctx->VSGetConstantBuffers(0, 1, &origVsCb); ctx->PSGetConstantBuffers(0, 1, &origPsCb);
  ctx->PSGetShaderResources(0, 1, &origSrv); ctx->PSGetSamplers(0, 1, &origSamp);
  ctx->OMGetBlendState(&origBlend, origBlendFactor, &origSampleMask);

  ID3D11Device* dev = nullptr;
  ctx->GetDevice(&dev);
  if (dev) {
   if (EnsureNpcBodyGpu(dev)) {
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(ctx->Map(g.npcBodyGpu.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) && mapped.pData) {
     auto* cb = static_cast<NpcBodyCBData*>(mapped.pData);
     const auto gpuVp = BuildGpuViewProj(cam.view, cam.proj, reverseZ, flipY);
     std::memcpy(cb->viewProj, gpuVp.m, sizeof(gpuVp.m));
     cb->camPos[0] = cam.camPos.x; cb->camPos[1] = cam.camPos.y; cb->camPos[2] = cam.camPos.z; cb->camPos[3] = frame.underwearMask;
     // Compensate Endfield linear HDR Forward RT (ACES tonemap) moderately without blowing out red/peach channels.
     cb->lightDir[0] = lightDir.x; cb->lightDir[1] = lightDir.y; cb->lightDir[2] = lightDir.z; cb->lightDir[3] = isHdr ? 1.20f : 0.85f;
     cb->skinTint[0] = frame.skinTint[0]; cb->skinTint[1] = frame.skinTint[1]; cb->skinTint[2] = frame.skinTint[2]; cb->skinTint[3] = frame.rimStrength;
     cb->skinBase[0] = frame.skinBase[0]; cb->skinBase[1] = frame.skinBase[1]; cb->skinBase[2] = frame.skinBase[2]; cb->skinBase[3] = frame.bodyMode;
     std::memcpy(cb->bones, frame.skinMatrices.data(), sizeof(cb->bones));
     ctx->Unmap(g.npcBodyGpu.cb, 0);

     const UINT stride = sizeof(EaiNpcBody::HwbVertex);
     const UINT offset = 0;
     ctx->IASetInputLayout(g.npcBodyGpu.il);
     ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
     ctx->IASetVertexBuffers(0, 1, &g.npcBodyGpu.vb, &stride, &offset);
     ctx->IASetIndexBuffer(g.npcBodyGpu.ib, g.npcBodyGpu.indexFmt, 0);
     ctx->VSSetShader(g.npcBodyGpu.vs, nullptr, 0);
     ctx->PSSetShader(g.npcBodyGpu.ps, nullptr, 0);
     ctx->GSSetShader(nullptr, nullptr, 0); ctx->HSSetShader(nullptr, nullptr, 0); ctx->DSSetShader(nullptr, nullptr, 0);
     ctx->VSSetConstantBuffers(0, 1, &g.npcBodyGpu.cb);
     ctx->PSSetConstantBuffers(0, 1, &g.npcBodyGpu.cb);
     ctx->PSSetShaderResources(0, 1, &g.npcBodyGpu.srv);
     ctx->PSSetSamplers(0, 1, &g.npcBodyGpu.samp);
     const float bf[4]{0.f, 0.f, 0.f, 0.f};
     ctx->OMSetBlendState(g.npcBodyGpu.blendOpaque, bf, 0xFFFFFFFFu);
     ctx->OMSetDepthStencilState(reverseZ ? g.npcBodyGpu.dssRevZWrite : g.npcBodyGpu.dssStdZWrite, 0);
     ctx->RSSetState(g.npcBodyGpu.rsNoCull);

     realDrawIndexed(ctx, g.npcBodyGpu.indexCount, 0, 0);
     g.npcBodyDraws.fetch_add(1, std::memory_order_relaxed);
     g.npcBodyLastVerts.store(g.npcBodyGpu.vertCount, std::memory_order_relaxed);
     g.npcBodyLastIndices.store(g.npcBodyGpu.indexCount, std::memory_order_relaxed);
    }
   }
   dev->Release();
  }

  ctx->VSSetShader(origVs, nullptr, 0); ctx->PSSetShader(origPs, nullptr, 0);
  ctx->GSSetShader(origGs, nullptr, 0); ctx->HSSetShader(origHs, nullptr, 0); ctx->DSSetShader(origDs, nullptr, 0);
  ctx->IASetInputLayout(origIl); ctx->IASetPrimitiveTopology(origTopo);
  ctx->IASetVertexBuffers(0, 1, &origVb, &origVbStride, &origVbOffset);
  ctx->IASetIndexBuffer(origIb, origIbFmt, origIbOffset);
  ctx->VSSetConstantBuffers(0, 1, &origVsCb); ctx->PSSetConstantBuffers(0, 1, &origPsCb);
  ctx->PSSetShaderResources(0, 1, &origSrv); ctx->PSSetSamplers(0, 1, &origSamp);
  ctx->OMSetBlendState(origBlend, origBlendFactor, origSampleMask);
  ctx->OMSetDepthStencilState(origDss, origStencilRef);
  ctx->RSSetState(origRs);

  if (origVs) origVs->Release(); if (origPs) origPs->Release();
  if (origGs) origGs->Release(); if (origHs) origHs->Release(); if (origDs) origDs->Release();
  if (origIl) origIl->Release(); if (origVb) origVb->Release(); if (origIb) origIb->Release();
  if (origVsCb) origVsCb->Release(); if (origPsCb) origPsCb->Release();
  if (origSrv) origSrv->Release(); if (origSamp) origSamp->Release();
  if (origBlend) origBlend->Release(); if (origDss) origDss->Release(); if (origRs) origRs->Release();
 } __except (EXCEPTION_EXECUTE_HANDLER) {
  g.npcBodyFaulted.store(true, std::memory_order_release);
  g.npcBodyActive.store(false, std::memory_order_release);
 }
}

constexpr size_t kFixedVbCapacity = 32768;
constexpr size_t kFixedIbCapacity = 131072;

bool EnsureGpuResources(ID3D11Device* dev) {
 if (!dev) return false;
 if (g.gpu.device == dev && g.gpu.vs && g.gpu.ps && g.gpu.il && g.gpu.cb && g.gpu.vb && g.gpu.ib &&
     g.gpu.blendAlpha && g.gpu.dssRevZ && g.gpu.rsFrontCCW) {
  return true;
 }
 if (g.gpu.device != dev) {
  g.gpu.Release();
 }
 if (g.gpu.initFailed || !g.precompiledVs || !g.precompiledPs) return false;

 g.gpu.device = dev;
 g.gpu.device->AddRef();

 bool ok = SUCCEEDED(dev->CreateVertexShader(g.precompiledVs->GetBufferPointer(), g.precompiledVs->GetBufferSize(), nullptr, &g.gpu.vs)) &&
           SUCCEEDED(dev->CreatePixelShader(g.precompiledPs->GetBufferPointer(), g.precompiledPs->GetBufferSize(), nullptr, &g.gpu.ps));

 if (ok) {
  const D3D11_INPUT_ELEMENT_DESC layout[]{
   {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
   {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
   {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}
  };
  ok = SUCCEEDED(dev->CreateInputLayout(layout, 3, g.precompiledVs->GetBufferPointer(), g.precompiledVs->GetBufferSize(), &g.gpu.il));
 }

 if (ok) {
  D3D11_BUFFER_DESC cbd{};
  cbd.ByteWidth = sizeof(LiquidCBData);
  cbd.Usage = D3D11_USAGE_DYNAMIC;
  cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  ok = SUCCEEDED(dev->CreateBuffer(&cbd, nullptr, &g.gpu.cb));
 }

 if (ok) {
  D3D11_BUFFER_DESC vbd{};
  vbd.ByteWidth = UINT(kFixedVbCapacity * sizeof(EjaculationLiquid::FluidVertex));
  vbd.Usage = D3D11_USAGE_DYNAMIC;
  vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
  vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  ok = SUCCEEDED(dev->CreateBuffer(&vbd, nullptr, &g.gpu.vb));
  if (ok) g.gpu.vbCapacity = kFixedVbCapacity;
 }

 if (ok) {
  D3D11_BUFFER_DESC ibd{};
  ibd.ByteWidth = UINT(kFixedIbCapacity * sizeof(uint32_t));
  ibd.Usage = D3D11_USAGE_DYNAMIC;
  ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
  ibd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  ok = SUCCEEDED(dev->CreateBuffer(&ibd, nullptr, &g.gpu.ib));
  if (ok) g.gpu.ibCapacity = kFixedIbCapacity;
 }

 if (ok) {
  D3D11_BLEND_DESC bd{};
  bd.RenderTarget[0].BlendEnable = TRUE;
  bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
  bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
  bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
  bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
  bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
  bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
  // Write RGB only so we never disturb HGRP's HDR RenderTarget alpha channel (FXAA luma / masks)
  bd.RenderTarget[0].RenderTargetWriteMask =
   D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
  ok = SUCCEEDED(dev->CreateBlendState(&bd, &g.gpu.blendAlpha));
 }

 if (ok) {
  D3D11_DEPTH_STENCIL_DESC dsd{};
  dsd.DepthEnable = TRUE;
  dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
  dsd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
  ok = SUCCEEDED(dev->CreateDepthStencilState(&dsd, &g.gpu.dssRevZ));
  if (ok) {
   dsd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
   ok = SUCCEEDED(dev->CreateDepthStencilState(&dsd, &g.gpu.dssStdZ));
  }
 }

 if (ok) {
  D3D11_RASTERIZER_DESC rsd{};
  rsd.FillMode = D3D11_FILL_SOLID;
  rsd.CullMode = D3D11_CULL_BACK;
  rsd.DepthClipEnable = TRUE;
  rsd.FrontCounterClockwise = TRUE;
  ok = SUCCEEDED(dev->CreateRasterizerState(&rsd, &g.gpu.rsFrontCCW));
  if (ok) {
   rsd.FrontCounterClockwise = FALSE;
   ok = SUCCEEDED(dev->CreateRasterizerState(&rsd, &g.gpu.rsFrontCW));
  }
 }

 if (!ok) {
  g.gpu.Release();
  g.gpu.initFailed = true;
  return false;
 }
 return true;
}

bool IsColorFormat(DXGI_FORMAT fmt, bool& outIsHdr) {
 outIsHdr = false;
 switch (fmt) {
  case DXGI_FORMAT_R16G16B16A16_FLOAT:
  case DXGI_FORMAT_R11G11B10_FLOAT:
  case DXGI_FORMAT_R32G32B32A32_FLOAT:
   outIsHdr = true;
   return true;
  case DXGI_FORMAT_R8G8B8A8_UNORM:
  case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
  case DXGI_FORMAT_B8G8R8A8_UNORM:
  case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
  case DXGI_FORMAT_R10G10B10A2_UNORM:
  case DXGI_FORMAT_R16G16B16A16_UNORM:
   outIsHdr = false;
   return true;
  default:
   return false;
 }
}

bool SafeMatchesMarkerDraw(ID3D11DeviceContext* ctx,
                           ID3D11ShaderResourceView* targetSrv,
                           ID3D11Resource* targetRes) {
 __try {
  if (!ctx || ctx->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
  ID3D11ShaderResourceView* srvs[32]{};
  ctx->PSGetShaderResources(0, 32, srvs);
  bool matched = false;
  for (int i = 0; i < 32; ++i) {
   if (!srvs[i]) continue;
   if (!matched) {
    if (targetSrv && srvs[i] == targetSrv) {
     matched = true;
    } else if (targetRes) {
     ID3D11Resource* res = nullptr;
     srvs[i]->GetResource(&res);
     if (res) {
      if (res == targetRes) matched = true;
      res->Release();
     }
    }
   }
   srvs[i]->Release();
  }
  return matched;
 } __except (EXCEPTION_EXECUTE_HANDLER) {
  g.faulted.store(true, std::memory_order_release);
  g.active.store(false, std::memory_order_release);
  return false;
 }
}

bool MatchesMarkerDraw(ID3D11DeviceContext* ctx, UINT indexCount) {
 if (g.faulted.load(std::memory_order_acquire) ||
     (!g.active.load(std::memory_order_acquire) && !g.npcBodyActive.load(std::memory_order_acquire))) return false;
 const uint32_t expectedIdx = g.markerIndexCount.load(std::memory_order_relaxed);
 if (expectedIdx == 0 || indexCount != expectedIdx) return false;

 ID3D11ShaderResourceView* targetSrv = nullptr;
 ID3D11Resource* targetRes = nullptr;
 {
  std::lock_guard lock(g.markerMutex);
  targetSrv = g.markerSrv;
  targetRes = g.markerRes;
 }
 if (!targetSrv && !targetRes) return false;
 return SafeMatchesMarkerDraw(ctx, targetSrv, targetRes);
}

bool SafeInspectPassTargets(ID3D11DeviceContext* ctx,
                            D3D11_RENDER_TARGET_VIEW_DESC* outRtvDesc,
                            D3D11_DEPTH_STENCIL_VIEW_DESC* outDsvDesc,
                            D3D11_VIEWPORT* outVp,
                            UINT* outNumVp,
                            bool* outIsHdr) {
 __try {
  if (!ctx || ctx->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
  ID3D11RenderTargetView* rtv = nullptr;
  ID3D11DepthStencilView* dsv = nullptr;
  ctx->OMGetRenderTargets(1, &rtv, &dsv);
  if (!rtv || !dsv) {
   if (rtv) rtv->Release();
   if (dsv) dsv->Release();
   return false;
  }
  rtv->GetDesc(outRtvDesc);
  dsv->GetDesc(outDsvDesc);
  rtv->Release();
  dsv->Release();
  if (!IsColorFormat(outRtvDesc->Format, *outIsHdr)) return false;
  *outNumVp = 1;
  ctx->RSGetViewports(outNumVp, outVp);
  return true;
 } __except (EXCEPTION_EXECUTE_HANDLER) {
  g.faulted.store(true, std::memory_order_release);
  g.active.store(false, std::memory_order_release);
  return false;
 }
}

void SafeExecuteCustomLiquidDraw(ID3D11DeviceContext* ctx,
                                 DrawIndexedFn realDrawIndexed,
                                 const EjaculationLiquid::FluidVertex* verts,
                                 size_t vertCount,
                                 const uint32_t* indices,
                                 size_t indexCount,
                                 const CameraSnapshot& cam,
                                 const PoseMath::Vector3& lightDir,
                                 bool isHdr,
                                 uint32_t rtvFmt,
                                 uint32_t dsvFmt) {
 __try {
  if (!ctx || !realDrawIndexed || !verts || !indices || vertCount == 0 || indexCount == 0) return;

  ID3D11DepthStencilState* origDss = nullptr;
  UINT origStencilRef = 0;
  ctx->OMGetDepthStencilState(&origDss, &origStencilRef);
  bool reverseZ = true;
  if (origDss) {
   D3D11_DEPTH_STENCIL_DESC dd{};
   origDss->GetDesc(&dd);
   reverseZ = (dd.DepthFunc == D3D11_COMPARISON_GREATER || dd.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL);
  }

  ID3D11RasterizerState* origRs = nullptr;
  ctx->RSGetState(&origRs);
  bool flipY = true;
  if (origRs) {
   D3D11_RASTERIZER_DESC rd{};
   origRs->GetDesc(&rd);
   flipY = (rd.CullMode != D3D11_CULL_NONE) ? (rd.FrontCounterClockwise != FALSE) : true;
  }

  ID3D11VertexShader* origVs = nullptr;
  ID3D11PixelShader* origPs = nullptr;
  ID3D11GeometryShader* origGs = nullptr;
  ID3D11HullShader* origHs = nullptr;
  ID3D11DomainShader* origDs = nullptr;
  ID3D11InputLayout* origIl = nullptr;
  D3D11_PRIMITIVE_TOPOLOGY origTopo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  ID3D11Buffer* origVb = nullptr;
  UINT origVbStride = 0, origVbOffset = 0;
  ID3D11Buffer* origIb = nullptr;
  DXGI_FORMAT origIbFmt = DXGI_FORMAT_UNKNOWN;
  UINT origIbOffset = 0;
  ID3D11Buffer* origVsCb = nullptr;
  ID3D11Buffer* origPsCb = nullptr;
  ID3D11BlendState* origBlend = nullptr;
  float origBlendFactor[4]{};
  UINT origSampleMask = 0xFFFFFFFFu;

  ctx->VSGetShader(&origVs, nullptr, nullptr);
  ctx->PSGetShader(&origPs, nullptr, nullptr);
  ctx->GSGetShader(&origGs, nullptr, nullptr);
  ctx->HSGetShader(&origHs, nullptr, nullptr);
  ctx->DSGetShader(&origDs, nullptr, nullptr);
  ctx->IAGetInputLayout(&origIl);
  ctx->IAGetPrimitiveTopology(&origTopo);
  ctx->IAGetVertexBuffers(0, 1, &origVb, &origVbStride, &origVbOffset);
  ctx->IAGetIndexBuffer(&origIb, &origIbFmt, &origIbOffset);
  ctx->VSGetConstantBuffers(0, 1, &origVsCb);
  ctx->PSGetConstantBuffers(0, 1, &origPsCb);
  ctx->OMGetBlendState(&origBlend, origBlendFactor, &origSampleMask);

  ID3D11Device* dev = nullptr;
  ctx->GetDevice(&dev);
  if (dev) {
   if (EnsureGpuResources(dev)) {
    const size_t drawVerts = (std::min)(vertCount, g.gpu.vbCapacity);
    size_t drawIndices = (std::min)(indexCount, g.gpu.ibCapacity);
    drawIndices -= (drawIndices % 3);
    if (drawVerts > 0 && drawIndices >= 3 && drawVerts == vertCount) {
     D3D11_MAPPED_SUBRESOURCE mapped{};
     bool uploaded = false;
     if (SUCCEEDED(ctx->Map(g.gpu.vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) && mapped.pData) {
      std::memcpy(mapped.pData, verts, drawVerts * sizeof(EjaculationLiquid::FluidVertex));
      ctx->Unmap(g.gpu.vb, 0);
      if (SUCCEEDED(ctx->Map(g.gpu.ib, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) && mapped.pData) {
       std::memcpy(mapped.pData, indices, drawIndices * sizeof(uint32_t));
       ctx->Unmap(g.gpu.ib, 0);
       if (SUCCEEDED(ctx->Map(g.gpu.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) && mapped.pData) {
        auto* cb = static_cast<LiquidCBData*>(mapped.pData);
        const auto gpuVp = BuildGpuViewProj(cam.view, cam.proj, reverseZ, flipY);
        std::memcpy(cb->viewProj, gpuVp.m, sizeof(gpuVp.m));
        cb->camPos[0] = cam.camPos.x;
        cb->camPos[1] = cam.camPos.y;
        cb->camPos[2] = cam.camPos.z;
        cb->camPos[3] = 1.0f;
        cb->lightDir[0] = lightDir.x;
        cb->lightDir[1] = lightDir.y;
        cb->lightDir[2] = lightDir.z;
        cb->lightDir[3] = isHdr ? 1.00f : 0.68f;
        ctx->Unmap(g.gpu.cb, 0);
        uploaded = true;
       }
      }
     }

     if (uploaded) {
      const UINT stride = sizeof(EjaculationLiquid::FluidVertex);
      const UINT offset = 0;
      ctx->IASetInputLayout(g.gpu.il);
      ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      ctx->IASetVertexBuffers(0, 1, &g.gpu.vb, &stride, &offset);
      ctx->IASetIndexBuffer(g.gpu.ib, DXGI_FORMAT_R32_UINT, 0);
      ctx->VSSetShader(g.gpu.vs, nullptr, 0);
      ctx->PSSetShader(g.gpu.ps, nullptr, 0);
      ctx->GSSetShader(nullptr, nullptr, 0);
      ctx->HSSetShader(nullptr, nullptr, 0);
      ctx->DSSetShader(nullptr, nullptr, 0);
      ctx->VSSetConstantBuffers(0, 1, &g.gpu.cb);
      ctx->PSSetConstantBuffers(0, 1, &g.gpu.cb);
      const float bf[4]{0.f, 0.f, 0.f, 0.f};
      ctx->OMSetBlendState(g.gpu.blendAlpha, bf, 0xFFFFFFFFu);
      ctx->OMSetDepthStencilState(reverseZ ? g.gpu.dssRevZ : g.gpu.dssStdZ, 0);
      ctx->RSSetState(flipY ? g.gpu.rsFrontCCW : g.gpu.rsFrontCW);

      realDrawIndexed(ctx, UINT(drawIndices), 0, 0);

      g.drawsRendered.fetch_add(1, std::memory_order_relaxed);
      g.lastRtvFmt.store(rtvFmt, std::memory_order_relaxed);
      g.lastDsvFmt.store(dsvFmt, std::memory_order_relaxed);
      g.lastReverseZ.store(reverseZ, std::memory_order_relaxed);
      g.lastFlipY.store(flipY, std::memory_order_relaxed);
      g.lastVerts.store(uint32_t(drawVerts), std::memory_order_relaxed);
      g.lastIndices.store(uint32_t(drawIndices), std::memory_order_relaxed);
     }
    }
   }
   dev->Release();
  }

  ctx->VSSetShader(origVs, nullptr, 0);
  ctx->PSSetShader(origPs, nullptr, 0);
  ctx->GSSetShader(origGs, nullptr, 0);
  ctx->HSSetShader(origHs, nullptr, 0);
  ctx->DSSetShader(origDs, nullptr, 0);
  ctx->IASetInputLayout(origIl);
  ctx->IASetPrimitiveTopology(origTopo);
  ctx->IASetVertexBuffers(0, 1, &origVb, &origVbStride, &origVbOffset);
  ctx->IASetIndexBuffer(origIb, origIbFmt, origIbOffset);
  ctx->VSSetConstantBuffers(0, 1, &origVsCb);
  ctx->PSSetConstantBuffers(0, 1, &origPsCb);
  ctx->OMSetBlendState(origBlend, origBlendFactor, origSampleMask);
  ctx->OMSetDepthStencilState(origDss, origStencilRef);
  ctx->RSSetState(origRs);

  if (origVs) origVs->Release();
  if (origPs) origPs->Release();
  if (origGs) origGs->Release();
  if (origHs) origHs->Release();
  if (origDs) origDs->Release();
  if (origIl) origIl->Release();
  if (origVb) origVb->Release();
  if (origIb) origIb->Release();
  if (origVsCb) origVsCb->Release();
  if (origPsCb) origPsCb->Release();
  if (origBlend) origBlend->Release();
  if (origDss) origDss->Release();
  if (origRs) origRs->Release();
 } __except (EXCEPTION_EXECUTE_HANDLER) {
  g.faulted.store(true, std::memory_order_release);
  g.active.store(false, std::memory_order_release);
 }
}

void RenderCustomLiquid(ID3D11DeviceContext* ctx, DrawIndexedFn realDrawIndexed) {
 if (g.faulted.load(std::memory_order_acquire)) return;
 D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};
 D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
 D3D11_VIEWPORT vp{};
 UINT numVp = 1;
 bool isHdr = false;
 if (!SafeInspectPassTargets(ctx, &rtvDesc, &dsvDesc, &vp, &numVp, &isHdr)) return;

 // Render opaque skinned female NPC body FIRST (writes hardware depth).
 if (g.npcBodyActive.load(std::memory_order_acquire) && !g.npcBodyFaulted.load(std::memory_order_acquire)) {
  EaiNpcBody::NpcBodyFrame bFrame{};
  CameraSnapshot bCam{};
  PoseMath::Vector3 bLight{0.35f, 0.85f, 0.38f};
  {
   std::lock_guard lock(g.npcBodyFrameMutex);
   bFrame = g.npcBodyFrame;
   bCam = g.npcBodyCam;
   bLight = g.npcBodyLight;
  }
  if (bFrame.active && bCam.valid) {
   std::lock_guard gpuLock(g.gpuMutex);
   SafeExecuteNpcBodyDraw(ctx, realDrawIndexed, bFrame, bCam, bLight, isHdr);
  }
 }

 if (!g.active.load(std::memory_order_acquire)) return;
 std::vector<EjaculationLiquid::FluidVertex> localVerts;
 std::vector<uint32_t> localIndices;
 CameraSnapshot cam{};
 PoseMath::Vector3 lightDir{0.35f, 0.85f, 0.38f};
 {
  std::lock_guard lock(g.frameMutex);
  if (g.mesh.Empty()) return;
  const bool isVrEyeVp = (numVp >= 1 && g.vrEyeW > 0 && g.vrEyeH > 0 &&
                          g.eyeCam[0].valid && g.eyeCam[1].valid &&
                          uint32_t(vp.Width + 0.5f) == g.vrEyeW &&
                          uint32_t(vp.Height + 0.5f) == g.vrEyeH);
  if (isVrEyeVp) {
   const uint32_t eyeIdx = g.eyeDrawToggle.fetch_add(1, std::memory_order_relaxed) & 1u;
   cam = g.eyeCam[eyeIdx];
  } else {
   cam = g.mainCam;
  }
  if (!cam.valid) return;
  localVerts = g.mesh.verts;
  localIndices = g.mesh.indices;
  lightDir = g.lightDir;
 }

 std::lock_guard gpuLock(g.gpuMutex);
 SafeExecuteCustomLiquidDraw(ctx, realDrawIndexed, localVerts.data(), localVerts.size(),
                             localIndices.data(), localIndices.size(), cam, lightDir,
                             isHdr, uint32_t(rtvDesc.Format), uint32_t(dsvDesc.Format));
}

bool SafeGetIndexBufferByteWidth(ID3D11DeviceContext* ctx, uint32_t* outWidth) {
 *outWidth = 0;
 __try {
  ID3D11Buffer* ib = nullptr;
  DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
  UINT offset = 0;
  ctx->IAGetIndexBuffer(&ib, &fmt, &offset);
  if (ib) {
   D3D11_BUFFER_DESC desc{};
   ib->GetDesc(&desc);
   *outWidth = desc.ByteWidth;
   ib->Release();
  }
  return true;
 } __except (EXCEPTION_EXECUTE_HANDLER) {
  return false;
 }
}

bool ShouldSkipDraw(ID3D11DeviceContext* ctx, UINT indexCount, UINT startIndex, INT baseVert) {
 if (!ctx || !g.drawSkipActive.load(std::memory_order_acquire)) return false;
 DrawSkipRule matched{};
 bool found = false;
 bool countOnlyMatch = false;
 {
  std::lock_guard lock(g.drawSkipMutex);
  for (const auto& rule : g.drawSkipRules) {
   if (rule.indexCount == indexCount) {
    if (rule.startIndex == startIndex && (!rule.matchBaseVertex || rule.baseVertex == baseVert)) {
     matched = rule;
     found = true;
     break;
    }
    countOnlyMatch = true;
   }
  }
 }
 if (!found) {
  if (countOnlyMatch && g.drawNearMissCount.load(std::memory_order_relaxed) < 64) {
   g.drawNearMissCount.fetch_add(1, std::memory_order_relaxed);
   g.drawLastIdxCount.store(indexCount, std::memory_order_relaxed);
   g.drawLastStartIdx.store(startIndex, std::memory_order_relaxed);
   g.drawLastBaseVert.store(baseVert, std::memory_order_relaxed);
  }
  return false;
 }
 if (matched.ibByteWidth == 0 && matched.excludeIbByteWidth == 0) {
  g.drawSkippedCount.fetch_add(1, std::memory_order_relaxed);
  return true;
 }
 uint32_t actualWidth = 0;
 if (!SafeGetIndexBufferByteWidth(ctx, &actualWidth)) return false;
 if (matched.excludeIbByteWidth != 0 && actualWidth == matched.excludeIbByteWidth) return false;
 if (matched.ibByteWidth != 0 && actualWidth < matched.ibByteWidth) {
  g.drawNearMissCount.fetch_add(1, std::memory_order_relaxed);
  g.drawLastIdxCount.store(indexCount, std::memory_order_relaxed);
  g.drawLastStartIdx.store(startIndex, std::memory_order_relaxed);
  g.drawLastBaseVert.store(baseVert, std::memory_order_relaxed);
  g.drawLastIbWidth.store(actualWidth, std::memory_order_relaxed);
  return false;
 }
 g.drawSkippedCount.fetch_add(1, std::memory_order_relaxed);
 g.drawLastIbWidth.store(actualWidth, std::memory_order_relaxed);
 return true;
}

void STDMETHODCALLTYPE DrawIndexedImmDetour(ID3D11DeviceContext* ctx, UINT indexCount, UINT startIndex, INT baseVert) {
 if (ctx && MatchesMarkerDraw(ctx, indexCount)) {
  RenderCustomLiquid(ctx, g.origDrawImm);
  return;
 }
 if (ShouldSkipDraw(ctx, indexCount, startIndex, baseVert)) return;
 if (g.origDrawImm) g.origDrawImm(ctx, indexCount, startIndex, baseVert);
}

void STDMETHODCALLTYPE DrawIndexedDefDetour(ID3D11DeviceContext* ctx, UINT indexCount, UINT startIndex, INT baseVert) {
 // Never run custom dynamic-buffer liquid drawing on multi-threaded Deferred Contexts;
 // only allow lightweight draw-skip filtering if enabled.
 if (ShouldSkipDraw(ctx, indexCount, startIndex, baseVert)) return;
 if (g.origDrawDef) g.origDrawDef(ctx, indexCount, startIndex, baseVert);
}

void STDMETHODCALLTYPE DrawIndexedInstImmDetour(ID3D11DeviceContext* ctx, UINT indexCountPerInst, UINT instCount,
                                                UINT startIndex, INT baseVert, UINT startInst) {
 if (ctx && g.origDrawImm && MatchesMarkerDraw(ctx, indexCountPerInst)) {
  RenderCustomLiquid(ctx, g.origDrawImm);
  return;
 }
 if (ShouldSkipDraw(ctx, indexCountPerInst, startIndex, baseVert)) return;
 if (g.origDrawInstImm) g.origDrawInstImm(ctx, indexCountPerInst, instCount, startIndex, baseVert, startInst);
}

void STDMETHODCALLTYPE DrawIndexedInstDefDetour(ID3D11DeviceContext* ctx, UINT indexCountPerInst, UINT instCount,
                                                UINT startIndex, INT baseVert, UINT startInst) {
 if (ShouldSkipDraw(ctx, indexCountPerInst, startIndex, baseVert)) return;
 if (g.origDrawInstDef) g.origDrawInstDef(ctx, indexCountPerInst, instCount, startIndex, baseVert, startInst);
}

struct DrawAddrs {
 void* drawImm = nullptr;
 void* drawInstImm = nullptr;
 void* drawDef = nullptr;
 void* drawInstDef = nullptr;
};

DrawAddrs ResolveSystemD3D11DrawAddrs() {
 DrawAddrs out{};
 wchar_t sysDir[MAX_PATH]{};
 if (!GetSystemDirectoryW(sysDir, MAX_PATH)) return out;
 const auto sysD3d11 = std::filesystem::path(sysDir) / L"d3d11.dll";
 HMODULE d3dMod = LoadLibraryW(sysD3d11.c_str());
 if (!d3dMod) return out;
 auto createFn = reinterpret_cast<D3D11CreateDeviceFn>(GetProcAddress(d3dMod, "D3D11CreateDevice"));
 if (!createFn) return out;

 ID3D11Device* dev = nullptr;
 ID3D11DeviceContext* immCtx = nullptr;
 D3D_FEATURE_LEVEL fl{};
 if (SUCCEEDED(createFn(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                        D3D11_SDK_VERSION, &dev, &fl, &immCtx)) && dev && immCtx) {
  auto** immVt = *reinterpret_cast<void***>(immCtx);
  out.drawImm = immVt[12];
  out.drawInstImm = immVt[20];
  ID3D11DeviceContext* defCtx = nullptr;
  if (SUCCEEDED(dev->CreateDeferredContext(0, &defCtx)) && defCtx) {
   auto** defVt = *reinterpret_cast<void***>(defCtx);
   out.drawDef = defVt[12];
   out.drawInstDef = defVt[20];
   defCtx->Release();
  }
  immCtx->Release();
  dev->Release();
 }
 return out;
}

bool SafeQueryNativeTexture(void* nativeTexPtr,
                            ID3D11ShaderResourceView** outSrv,
                            ID3D11Resource** outRes) {
 *outSrv = nullptr;
 *outRes = nullptr;
 __try {
  if (!nativeTexPtr || reinterpret_cast<uintptr_t>(nativeTexPtr) < 0x10000u) return false;
  auto* unk = reinterpret_cast<IUnknown*>(nativeTexPtr);
  ID3D11ShaderResourceView* srv = nullptr;
  ID3D11Resource* res = nullptr;
  if (SUCCEEDED(unk->QueryInterface(__uuidof(ID3D11ShaderResourceView), reinterpret_cast<void**>(&srv))) && srv) {
   srv->GetResource(&res);
  } else if (SUCCEEDED(unk->QueryInterface(__uuidof(ID3D11Resource), reinterpret_cast<void**>(&res))) && res) {
   // Texture2D / Resource pointer directly
  }
  if (!srv && !res) return false;
  *outSrv = srv;
  *outRes = res;
  return true;
 } __except (EXCEPTION_EXECUTE_HANDLER) {
  *outSrv = nullptr;
  *outRes = nullptr;
  return false;
 }
}

} // namespace

bool Initialize(const BE_ThirdPartyHostV1* host, const char* moduleId) {
 if (g.hookReady) return true;
 if (!host || !host->hooks || !host->hooks->create) return false;
 if (!LoadD3DCompile()) return false;

 // Pre-compile HLSL shaders ONCE at startup so D3DCompile is NEVER called on the render thread inside DrawIndexed!
 if (!g.precompiledVs || !g.precompiledPs) {
  ID3DBlob* vsBlob = nullptr;
  ID3DBlob* psBlob = nullptr;
  std::string compileErr;
  if (!CompileShaderPair(&vsBlob, &psBlob, compileErr)) return false;
  if (g.precompiledVs) g.precompiledVs->Release();
  if (g.precompiledPs) g.precompiledPs->Release();
  g.precompiledVs = vsBlob;
  g.precompiledPs = psBlob;
 }
 if (!g.precompiledBodyVs || !g.precompiledBodyPs) {
  ID3DBlob* bvs = nullptr;
  ID3DBlob* bps = nullptr;
  std::string bErr;
  if (CompileNpcBodyShaderPair(&bvs, &bps, bErr)) {
   if (g.precompiledBodyVs) g.precompiledBodyVs->Release();
   if (g.precompiledBodyPs) g.precompiledBodyPs->Release();
   g.precompiledBodyVs = bvs;
   g.precompiledBodyPs = bps;
  }
 }

 const auto addrs = ResolveSystemD3D11DrawAddrs();
 if (!addrs.drawImm) return false;

 g.faulted.store(false, std::memory_order_release);
 g.host = host;
 g.moduleId = moduleId ? moduleId : "local.endfield.hypnoworker";
 auto hooks = host->hooks;

 if (hooks->create(hooks->context, g.moduleId.c_str(), addrs.drawImm,
                   reinterpret_cast<void*>(&DrawIndexedImmDetour),
                   reinterpret_cast<void**>(&g.origDrawImm), &g.drawImm.handle) != BE_Result_Ok) {
  return false;
 }
 g.drawImm.target = addrs.drawImm;

 if (addrs.drawDef && addrs.drawDef != addrs.drawImm) {
  if (hooks->create(hooks->context, g.moduleId.c_str(), addrs.drawDef,
                    reinterpret_cast<void*>(&DrawIndexedDefDetour),
                    reinterpret_cast<void**>(&g.origDrawDef), &g.drawDef.handle) == BE_Result_Ok) {
   g.drawDef.target = addrs.drawDef;
  }
 }
 if (addrs.drawInstImm && addrs.drawInstImm != addrs.drawImm) {
  if (hooks->create(hooks->context, g.moduleId.c_str(), addrs.drawInstImm,
                    reinterpret_cast<void*>(&DrawIndexedInstImmDetour),
                    reinterpret_cast<void**>(&g.origDrawInstImm), &g.drawInstImm.handle) == BE_Result_Ok) {
   g.drawInstImm.target = addrs.drawInstImm;
  }
 }
 if (addrs.drawInstDef && addrs.drawInstDef != addrs.drawInstImm && addrs.drawInstDef != addrs.drawDef) {
  if (hooks->create(hooks->context, g.moduleId.c_str(), addrs.drawInstDef,
                    reinterpret_cast<void*>(&DrawIndexedInstDefDetour),
                    reinterpret_cast<void**>(&g.origDrawInstDef), &g.drawInstDef.handle) == BE_Result_Ok) {
   g.drawInstDef.target = addrs.drawInstDef;
  }
 }

 g.hookReady = true;
 return true;
}

void Shutdown() {
 g.active.store(false, std::memory_order_release);
 ClearDrawSkipRules();
 ClearMarker();
 ClearFrame();
 if (g.host && g.host->hooks && g.host->hooks->disable) {
  auto disableSlot = [&](HookSlot& slot) {
   if (slot.handle) {
    g.host->hooks->disable(g.host->hooks->context, slot.handle);
    slot.handle = 0;
    slot.target = nullptr;
   }
  };
  disableSlot(g.drawImm);
  disableSlot(g.drawDef);
  disableSlot(g.drawInstImm);
  disableSlot(g.drawInstDef);
 }
 g.origDrawImm = nullptr;
 g.origDrawDef = nullptr;
 g.origDrawInstImm = nullptr;
 g.origDrawInstDef = nullptr;
 g.hookReady = false;
 {
  std::lock_guard gpuLock(g.gpuMutex);
  g.npcBodyGpu.Release();
  g.gpu.Release();
  if (g.precompiledVs) { g.precompiledVs->Release(); g.precompiledVs = nullptr; }
  if (g.precompiledPs) { g.precompiledPs->Release(); g.precompiledPs = nullptr; }
  if (g.precompiledBodyVs) { g.precompiledBodyVs->Release(); g.precompiledBodyVs = nullptr; }
  if (g.precompiledBodyPs) { g.precompiledBodyPs->Release(); g.precompiledBodyPs = nullptr; }
 }
 ClearNpcBodyFrame();
 ClearNpcBodyAsset();
}

bool IsHookReady() {
 return g.hookReady;
}

bool SetMarker(void* nativeTexPtr, uint32_t indexCount) {
 ClearMarker();
 if (!nativeTexPtr || indexCount == 0) return false;
 ID3D11ShaderResourceView* srv = nullptr;
 ID3D11Resource* res = nullptr;
 if (!SafeQueryNativeTexture(nativeTexPtr, &srv, &res)) return false;
 {
  std::lock_guard lock(g.markerMutex);
  g.markerSrv = srv;
  g.markerRes = res;
 }
 g.markerIndexCount.store(indexCount, std::memory_order_release);
 return true;
}

void ClearMarker() {
 g.active.store(false, std::memory_order_release);
 g.markerIndexCount.store(0, std::memory_order_release);
 std::lock_guard lock(g.markerMutex);
 if (g.markerSrv) { g.markerSrv->Release(); g.markerSrv = nullptr; }
 if (g.markerRes) { g.markerRes->Release(); g.markerRes = nullptr; }
}

void PublishFrame(const EjaculationLiquid::FluidMeshData& mesh,
                  const CameraSnapshot& mainCam,
                  const CameraSnapshot* leftEye,
                  const CameraSnapshot* rightEye,
                  uint32_t vrEyeW,
                  uint32_t vrEyeH,
                  const PoseMath::Vector3& lightDir) {
 {
  std::lock_guard lock(g.frameMutex);
  g.mesh = mesh;
  g.mainCam = mainCam;
  g.eyeCam[0] = leftEye ? *leftEye : CameraSnapshot{};
  g.eyeCam[1] = rightEye ? *rightEye : CameraSnapshot{};
  g.vrEyeW = vrEyeW;
  g.vrEyeH = vrEyeH;
  g.lightDir = lightDir;
 }
 g.eyeDrawToggle.store(0, std::memory_order_relaxed);
 g.active.store(!mesh.Empty() && mainCam.valid, std::memory_order_release);
}

void ClearFrame() {
 g.active.store(false, std::memory_order_release);
 std::lock_guard lock(g.frameMutex);
 g.mesh.Clear();
}

RenderStats GetStats() {
 RenderStats st{};
 st.hookReady = g.hookReady;
 st.faulted = g.faulted.load(std::memory_order_acquire);
 st.drawsRendered = g.drawsRendered.load(std::memory_order_relaxed);
 st.lastRtvFmt = g.lastRtvFmt.load(std::memory_order_relaxed);
 st.lastDsvFmt = g.lastDsvFmt.load(std::memory_order_relaxed);
 st.lastReverseZ = g.lastReverseZ.load(std::memory_order_relaxed);
 st.lastFlipY = g.lastFlipY.load(std::memory_order_relaxed);
 st.lastVerts = g.lastVerts.load(std::memory_order_relaxed);
 st.lastIndices = g.lastIndices.load(std::memory_order_relaxed);
 return st;
}

bool VerifyCompileShaders(std::string& outError) {
 ID3DBlob* vs = nullptr;
 ID3DBlob* ps = nullptr;
 if (!CompileShaderPair(&vs, &ps, outError)) return false;
 if (vs) vs->Release();
 if (ps) ps->Release();
 return true;
}

void SetDrawSkipRules(const std::vector<DrawSkipRule>& rules) {
 {
  std::lock_guard lock(g.drawSkipMutex);
  g.drawSkipRules = rules;
 }
 g.drawSkippedCount.store(0, std::memory_order_relaxed);
 g.drawNearMissCount.store(0, std::memory_order_relaxed);
 g.drawLastIdxCount.store(0, std::memory_order_relaxed);
 g.drawLastStartIdx.store(0, std::memory_order_relaxed);
 g.drawLastBaseVert.store(0, std::memory_order_relaxed);
 g.drawLastIbWidth.store(0, std::memory_order_relaxed);
 g.drawSkipActive.store(!rules.empty(), std::memory_order_release);
}

void ClearDrawSkipRules() {
 g.drawSkipActive.store(false, std::memory_order_release);
 std::lock_guard lock(g.drawSkipMutex);
 g.drawSkipRules.clear();
}

DrawSkipStats GetDrawSkipStats() {
 DrawSkipStats st{};
 st.skipped = g.drawSkippedCount.load(std::memory_order_relaxed);
 st.nearMiss = g.drawNearMissCount.load(std::memory_order_relaxed);
 st.lastIdxCount = g.drawLastIdxCount.load(std::memory_order_relaxed);
 st.lastStartIdx = g.drawLastStartIdx.load(std::memory_order_relaxed);
 st.lastBaseVert = g.drawLastBaseVert.load(std::memory_order_relaxed);
 st.lastIbWidth = g.drawLastIbWidth.load(std::memory_order_relaxed);
 return st;
}

void SetNpcBodyAsset(const EaiNpcBody::HwbAsset* asset) {
 {
  std::lock_guard lock(g.npcBodyAssetMutex);
  if (asset && asset->Valid()) {
   g.npcBodyAsset = *asset;
   g.npcBodyAssetReady.store(true, std::memory_order_release);
   g.npcBodyAssetGen.fetch_add(1, std::memory_order_release);
  } else {
   g.npcBodyAsset = {};
   g.npcBodyAssetReady.store(false, std::memory_order_release);
   g.npcBodyAssetGen.store(0, std::memory_order_release);
  }
 }
 g.npcBodyFaulted.store(false, std::memory_order_release);
}

void ClearNpcBodyAsset() {
 SetNpcBodyAsset(nullptr);
}

void PublishNpcBodyFrame(const EaiNpcBody::NpcBodyFrame& frame,
                         const CameraSnapshot& mainCam,
                         const PoseMath::Vector3& lightDir) {
 {
  std::lock_guard lock(g.npcBodyFrameMutex);
  g.npcBodyFrame = frame;
  g.npcBodyCam = mainCam;
  g.npcBodyLight = lightDir;
 }
 g.npcBodyActive.store(frame.active && mainCam.valid && g.npcBodyAssetReady.load(std::memory_order_acquire),
                       std::memory_order_release);
}

void ClearNpcBodyFrame() {
 g.npcBodyActive.store(false, std::memory_order_release);
 std::lock_guard lock(g.npcBodyFrameMutex);
 g.npcBodyFrame.active = false;
}

EaiNpcBody::NpcBodyStats GetNpcBodyStats() {
 EaiNpcBody::NpcBodyStats st{};
 st.assetReady = g.npcBodyAssetReady.load(std::memory_order_acquire);
 st.faulted = g.npcBodyFaulted.load(std::memory_order_acquire);
 st.drawsRendered = g.npcBodyDraws.load(std::memory_order_relaxed);
 st.lastVerts = g.npcBodyLastVerts.load(std::memory_order_relaxed);
 st.lastIndices = g.npcBodyLastIndices.load(std::memory_order_relaxed);
 return st;
}

static bool IsSrgbDxgiFormat(DXGI_FORMAT fmt) {
 switch (fmt) {
  case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
  case DXGI_FORMAT_BC1_UNORM_SRGB:
  case DXGI_FORMAT_BC2_UNORM_SRGB:
  case DXGI_FORMAT_BC3_UNORM_SRGB:
  case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
  case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
  case DXGI_FORMAT_BC7_UNORM_SRGB:
   return true;
  default:
   return false;
 }
}

static bool IsLinearFloatDxgiFormat(DXGI_FORMAT fmt) {
 switch (fmt) {
  case DXGI_FORMAT_R32G32B32A32_FLOAT:
  case DXGI_FORMAT_R16G16B16A16_FLOAT:
  case DXGI_FORMAT_R11G11B10_FLOAT:
  case DXGI_FORMAT_R32G32B32_FLOAT:
  case DXGI_FORMAT_BC6H_UF16:
  case DXGI_FORMAT_BC6H_SF16:
   return true;
  default:
   return false;
 }
}

bool SampleNativeTextureSkinColor(void* nativeTexPtr, float outLinRgb[3], bool allowDarkFace,
                                  uint32_t* outSrcFmt, bool* outIsSrgb) {
 if (!nativeTexPtr || !outLinRgb) return false;
 __try {
  auto* unk = static_cast<IUnknown*>(nativeTexPtr);
  ID3D11Texture2D* tex2d = nullptr;
  ID3D11ShaderResourceView* srv = nullptr;
  bool ownsSrv = false;
  if (SUCCEEDED(unk->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex2d))) && tex2d) {
   ID3D11Device* dev = nullptr;
   tex2d->GetDevice(&dev);
   if (dev) {
    D3D11_TEXTURE2D_DESC td{};
    tex2d->GetDesc(&td);
    if ((td.BindFlags & D3D11_BIND_SHADER_RESOURCE) && td.Width >= 8 && td.Height >= 8) {
     if (SUCCEEDED(dev->CreateShaderResourceView(tex2d, nullptr, &srv)) && srv) ownsSrv = true;
    }
    dev->Release();
   }
   tex2d->Release();
  } else if (SUCCEEDED(unk->QueryInterface(__uuidof(ID3D11ShaderResourceView), reinterpret_cast<void**>(&srv))) && srv) {
   ownsSrv = true;
  }
  if (!srv) return false;

  D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
  srv->GetDesc(&srvDesc);
  const bool srcIsSrgb = IsSrgbDxgiFormat(srvDesc.Format);
  const bool srcIsFloat = IsLinearFloatDxgiFormat(srvDesc.Format);
  if (outSrcFmt) *outSrcFmt = static_cast<uint32_t>(srvDesc.Format);
  if (outIsSrgb) *outIsSrgb = srcIsSrgb;

  ID3D11Device* dev = nullptr;
  srv->GetDevice(&dev);
  if (!dev) { if (ownsSrv) srv->Release(); return false; }
  ID3D11DeviceContext* ctx = nullptr;
  dev->GetImmediateContext(&ctx);
  if (!ctx) { dev->Release(); if (ownsSrv) srv->Release(); return false; }

  constexpr UINT kW = 16, kH = 16;
  static const char* kBlitVs =
   "struct O{float4 p:SV_POSITION;float2 u:TEXCOORD0;};"
   "O main(uint id:SV_VertexID){O o;o.u=float2((id<<1)&2,id&2);o.p=float4(o.u*float2(2,-2)+float2(-1,1),0,1);return o;}";
  static const char* kBlitPs =
   "Texture2D t:register(t0);SamplerState s:register(s0);"
   "float4 main(float4 p:SV_POSITION,float2 u:TEXCOORD0):SV_TARGET{return t.SampleLevel(s,u,0);}";

  auto compileFn = LoadD3DCompile();
  if (!compileFn) { ctx->Release(); dev->Release(); if (ownsSrv) srv->Release(); return false; }
  ID3DBlob *vsb = nullptr, *psb = nullptr;
  if (FAILED(compileFn(kBlitVs, std::strlen(kBlitVs), "SkinVs", nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsb, nullptr)) ||
      FAILED(compileFn(kBlitPs, std::strlen(kBlitPs), "SkinPs", nullptr, nullptr, "main", "ps_5_0", 0, 0, &psb, nullptr))) {
   if (vsb) vsb->Release(); if (psb) psb->Release();
   ctx->Release(); dev->Release(); if (ownsSrv) srv->Release(); return false;
  }
  ID3D11VertexShader* vs = nullptr; ID3D11PixelShader* ps = nullptr;
  dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &vs);
  dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &ps);
  vsb->Release(); psb->Release();

  // Render into float32 RT (zero 8-bit quantization, zero implicit sRGB re-encoding).
  D3D11_TEXTURE2D_DESC rtd{};
  rtd.Width = kW; rtd.Height = kH; rtd.MipLevels = 1; rtd.ArraySize = 1;
  rtd.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; rtd.SampleDesc.Count = 1;
  rtd.Usage = D3D11_USAGE_DEFAULT; rtd.BindFlags = D3D11_BIND_RENDER_TARGET;
  ID3D11Texture2D* rt = nullptr; ID3D11RenderTargetView* rtv = nullptr; ID3D11Texture2D* stg = nullptr;
  D3D11_TEXTURE2D_DESC sd = rtd;
  sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  D3D11_SAMPLER_DESC smd{};
  smd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  smd.AddressU = smd.AddressV = smd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  ID3D11SamplerState* samp = nullptr;

  bool got = false;
  if (vs && ps &&
      SUCCEEDED(dev->CreateTexture2D(&rtd, nullptr, &rt)) &&
      SUCCEEDED(dev->CreateRenderTargetView(rt, nullptr, &rtv)) &&
      SUCCEEDED(dev->CreateTexture2D(&sd, nullptr, &stg)) &&
      SUCCEEDED(dev->CreateSamplerState(&smd, &samp))) {
   // Save & restore full pipeline state touched by our 16x16 skin sample blit
   ID3D11RenderTargetView* oRtv = nullptr; ID3D11DepthStencilView* oDsv = nullptr;
   D3D11_VIEWPORT oVp{}; UINT oNumVp = 1;
   ID3D11VertexShader* oVs = nullptr; ID3D11PixelShader* oPs = nullptr;
   ID3D11InputLayout* oIl = nullptr; D3D11_PRIMITIVE_TOPOLOGY oTopo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
   ID3D11ShaderResourceView* oSrv = nullptr; ID3D11SamplerState* oSamp = nullptr;
   ID3D11BlendState* oBlend = nullptr; float oBf[4]{}; UINT oSm = 0xFFFFFFFFu;
   ID3D11RasterizerState* oRs = nullptr;
   ctx->OMGetRenderTargets(1, &oRtv, &oDsv);
   ctx->RSGetViewports(&oNumVp, &oVp);
   ctx->VSGetShader(&oVs, nullptr, nullptr); ctx->PSGetShader(&oPs, nullptr, nullptr);
   ctx->IAGetInputLayout(&oIl); ctx->IAGetPrimitiveTopology(&oTopo);
   ctx->PSGetShaderResources(0, 1, &oSrv); ctx->PSGetSamplers(0, 1, &oSamp);
   ctx->OMGetBlendState(&oBlend, oBf, &oSm); ctx->RSGetState(&oRs);

   D3D11_VIEWPORT vp{0.f, 0.f, float(kW), float(kH), 0.f, 1.f};
   ctx->OMSetRenderTargets(1, &rtv, nullptr);
   ctx->RSSetViewports(1, &vp);
   ctx->RSSetState(nullptr);
   ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
   ctx->IASetInputLayout(nullptr);
   ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
   ctx->VSSetShader(vs, nullptr, 0);
   ctx->PSSetShader(ps, nullptr, 0);
   ctx->PSSetShaderResources(0, 1, &srv);
   ctx->PSSetSamplers(0, 1, &samp);
   ctx->Draw(3, 0);
   ctx->CopyResource(stg, rt);

   D3D11_MAPPED_SUBRESOURCE map{};
   if (SUCCEEDED(ctx->Map(stg, 0, D3D11_MAP_READ, 0, &map)) && map.pData) {
    float rs[kW * kH]{};
    float gs[kW * kH]{};
    float bs[kW * kH]{};
    size_t count = 0;
    auto srgbToLin = [](float s) {
     s = s < 0.f ? 0.f : (s > 1.f ? 1.f : s);
     return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    const bool alreadyLinear = srcIsSrgb || srcIsFloat;
    for (UINT y = 0; y < kH; ++y) {
     const auto* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(map.pData) + y * map.RowPitch);
     for (UINT x = 0; x < kW; ++x) {
      float r = row[x * 4 + 0];
      float gv = row[x * 4 + 1];
      float b = row[x * 4 + 2];
      // Avoid double-gamma: _SRGB textures are ALREADY decoded to linear by the GPU sampler!
      if (!alreadyLinear) {
       r = srgbToLin(r);
       gv = srgbToLin(gv);
       b = srgbToLin(b);
      }
      // Filter genuine skin hues: allow dark/tan skin (lum>=0.05) ONLY on pure face_* textures;
      // on composite body_* atlases require lum>=0.30 so dark stockings/leather never darken fair NPCs!
      const float lum = 0.299f * r + 0.587f * gv + 0.114f * b;
      const float minLum = allowDarkFace ? 0.05f : 0.30f;
      if (lum >= minLum && lum <= 0.96f && r > gv * 1.005f && gv >= b * 0.70f && r >= b * 1.03f && (r - b) <= 0.65f && count < (kW * kH)) {
       rs[count] = r; gs[count] = gv; bs[count] = b; ++count;
      }
     }
    }
    ctx->Unmap(stg, 0);
    if (count >= 6) {
     std::sort(rs, rs + count);
     std::sort(gs, gs + count);
     std::sort(bs, bs + count);
     // Use 75th percentile (lit skin tone) so facial shadows/creases never darken the matched body!
     const size_t idx = (std::min)(count - 1, (count * 3) / 4);
     outLinRgb[0] = rs[idx];
     outLinRgb[1] = gs[idx];
     outLinRgb[2] = bs[idx];
     got = true;
    }
   }

   ctx->OMSetRenderTargets(1, &oRtv, oDsv);
   if (oNumVp > 0) ctx->RSSetViewports(oNumVp, &oVp);
   ctx->VSSetShader(oVs, nullptr, 0); ctx->PSSetShader(oPs, nullptr, 0);
   ctx->IASetInputLayout(oIl); ctx->IASetPrimitiveTopology(oTopo);
   ctx->PSSetShaderResources(0, 1, &oSrv); ctx->PSSetSamplers(0, 1, &oSamp);
   ctx->OMSetBlendState(oBlend, oBf, oSm); ctx->RSSetState(oRs);
   if (oRtv) oRtv->Release(); if (oDsv) oDsv->Release();
   if (oVs) oVs->Release(); if (oPs) oPs->Release();
   if (oIl) oIl->Release(); if (oSrv) oSrv->Release(); if (oSamp) oSamp->Release();
   if (oBlend) oBlend->Release(); if (oRs) oRs->Release();
  }
  if (samp) samp->Release();
  if (stg) stg->Release();
  if (rtv) rtv->Release();
  if (rt) rt->Release();
  if (vs) vs->Release();
  if (ps) ps->Release();
  ctx->Release();
  dev->Release();
  if (ownsSrv) srv->Release();
  return got;
 } __except (EXCEPTION_EXECUTE_HANDLER) {
  return false;
 }
}

} // namespace EaiLiquidD3D
