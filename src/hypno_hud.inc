// HypnoWorker 1.4-inspired native Win32/GDI+ Spatial HUD (zero HTML).
// Three tight layered edge windows leave the center of the viewport completely open:
//   - TopHud:   character badge + quick utility pills + glowing hypnosis status banner + depth chip
//   - LeftHud:  contextual Interaction panel (post-hypnosis) / H-scene panel (during playback) + Pleasure/Climax bars
//   - PhoneHud: right-hand smartphone with animated pink-purple spiral, 5 hypnosis modes, and Camera app tab (F6 FP + head hide)

namespace HypnoHud {

constexpr wchar_t kClassName[] = L"Endfield.Hypno.HudWidget";
ULONG_PTR gdiToken = 0;

HWND topWnd = nullptr;
HWND leftWnd = nullptr;
HWND phoneWnd = nullptr;
HWND aimWnd = nullptr;
HWND pickerWnd = nullptr;
bool classRegistered = false;

bool phoneOpen = true;
int phoneTab = 0; // 0 = Hypnosis app, 1 = Camera app
bool touchMenuOpen = false;
enum PickerMode { PickerNone = 0, PickerPositions = 1, PickerTargets = 2 };
PickerMode pickerMode = PickerNone;
RECT pickerAnchorScreen{};
bool pickerAnchorBottom = false;
std::vector<std::string> pickerTargets;
float spiralAngle = 0.f;
float spiralPulse = 0.f;
ULONGLONG lastSpiralTick = 0;
bool spiralTimerOn = false;

enum WidgetId { W_Top = 0, W_Left = 1, W_Phone = 2, W_Aim = 3, W_Picker = 4 };

enum HitKind { HitButton = 0, HitSlider = 1, HitSpiral = 2 };

bool lastInteractive = false;
bool styleInitialized = false;
bool IsHudHwnd(HWND h) { return h && (h == topWnd || h == leftWnd || h == phoneWnd || h == aimWnd || h == pickerWnd); }

enum HudCmd {
 CmdNone = 0,
 CmdTargetMenu,
 CmdToggleFp,
 CmdToggleHead,
 CmdCycleVis,
 CmdTogglePhone,
 CmdOpenAdvanced,
 CmdLanguageMenu,
 CmdCollapse,
 CmdToggleFreeUnlock,
 CmdPhoneTab,
 CmdHypnoMode,
 CmdCastHypno,
 CmdCommand,
 CmdSnapRelease,
 CmdCycleArchetype,
 CmdStartH,
 CmdToggleTouchMenu,
 CmdTouchPart,
 CmdWhisper,
 CmdClothToggleOrRestore,
 CmdClothRestoreLast,
 CmdPositionMenu,
 CmdPhase,
 CmdAdvancePhase,
 CmdEjaculate,
 CmdStopH,
 CmdSpeedSlider,
 CmdFpLookMode,
 CmdFpAutoHide,
 CmdToggleHideGameUi,
 CmdToggleBreast,
 CmdToggleSound,
 CmdFpResetLook,
 CmdFpSlider,
 CmdSetWeakPoint,
 CmdToggleFollow,
 CmdSpawnFemaleMenu,
 CmdRemoveSpawned,
 CmdNpcLock,
 CmdNpcBodyToggle,
 CmdNpcSkinCycle,
 CmdPickPosition,
 CmdPickTarget,
 CmdClosePicker,
};

struct Hit {
 RECT rc{};
 HitKind kind = HitButton;
 HudCmd cmd = CmdNone;
 int param = 0;
 float low = 0.f, high = 1.f, step = 1.f, value = 0.f;
};

struct Surface {
 HDC dc = nullptr;
 HBITMAP dib = nullptr;
 uint32_t* pixels = nullptr;
 int w = 0, h = 0;
 std::vector<Hit> hits;
 int hover = -1;
 int pressed = -1;
 bool Ensure(int nw, int nh) {
  nw = std::max(1, nw);
  nh = std::max(1, nh);
  if (dc && dib && w == nw && h == nh) return true;
  Free();
  HDC screen = GetDC(nullptr);
  if (!screen) return false;
  dc = CreateCompatibleDC(screen);
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = nw;
  bi.bmiHeader.biHeight = -nh;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  ReleaseDC(nullptr, screen);
  if (!dc || !dib || !bits) {
   Free();
   return false;
  }
  SelectObject(dc, dib);
  pixels = static_cast<uint32_t*>(bits);
  w = nw;
  h = nh;
  return true;
 }
 void Clear() {
  if (pixels && w > 0 && h > 0) memset(pixels, 0, size_t(w) * size_t(h) * 4);
 }
 void Free() {
  if (dib) { DeleteObject(dib); dib = nullptr; }
  if (dc) { DeleteDC(dc); dc = nullptr; }
  pixels = nullptr;
  w = h = 0;
 }
};

Surface surf[5];

struct SliderDragState {
 bool active = false;
 int widget = -1;
 int hitIndex = -1;
 HudCmd cmd = CmdNone;
 int param = 0;
 float low = 0.f, high = 1.f, step = 1.f;
 int left = 0, right = 1;
} drag;

// Color palette matched to HypnoWorker 1.4 Tutorial screenshots (charcoal + hot pink + warm gold + cyan climax)
inline Gdiplus::Color C(BYTE a, BYTE r, BYTE g, BYTE b) { return Gdiplus::Color(a, r, g, b); }
const Gdiplus::Color kBgPanel    = C(230, 22, 17, 26);
const Gdiplus::Color kBgPanelAlt = C(236, 30, 22, 36);
const Gdiplus::Color kBgCard     = C(218, 36, 26, 42);
const Gdiplus::Color kBgBtn      = C(228, 42, 32, 48);
const Gdiplus::Color kBgBtnHover = C(245, 76, 44, 78);
const Gdiplus::Color kBorderSoft = C(150, 96, 68, 108);
const Gdiplus::Color kPink       = C(255, 240, 104, 162);
const Gdiplus::Color kPinkDark   = C(255, 196, 62, 128);
const Gdiplus::Color kPinkGlow   = C(190, 255, 128, 192);
const Gdiplus::Color kPurple     = C(255, 134, 74, 212);
const Gdiplus::Color kGold       = C(255, 240, 206, 126);
const Gdiplus::Color kGoldDark   = C(255, 198, 158, 76);
const Gdiplus::Color kCyan       = C(255, 108, 211, 255);
const Gdiplus::Color kTextMain   = C(255, 248, 240, 246);
const Gdiplus::Color kTextMuted  = C(210, 184, 166, 184);
const Gdiplus::Color kTextDim    = C(180, 136, 122, 140);

void RoundPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
 r = std::max(0.f, std::min(r, std::min(w, h) * 0.5f));
 const float d = r * 2.f;
 path.Reset();
 if (r < 0.5f) {
  path.AddRectangle(Gdiplus::RectF(x, y, w, h));
  return;
 }
 path.AddArc(x, y, d, d, 180.f, 90.f);
 path.AddArc(x + w - d, y, d, d, 270.f, 90.f);
 path.AddArc(x + w - d, y + h - d, d, d, 0.f, 90.f);
 path.AddArc(x, y + h - d, d, d, 90.f, 90.f);
 path.CloseFigure();
}

void FillRound(Gdiplus::Graphics& g, float x, float y, float w, float h, float r, const Gdiplus::Color& fill,
               const Gdiplus::Color* stroke = nullptr, float strokeW = 1.f) {
 Gdiplus::GraphicsPath p;
 RoundPath(p, x, y, w, h, r);
 Gdiplus::SolidBrush br(fill);
 g.FillPath(&br, &p);
 if (stroke) {
  Gdiplus::Pen pn(*stroke, strokeW);
  g.DrawPath(&pn, &p);
 }
}

void FillRoundGrad(Gdiplus::Graphics& g, float x, float y, float w, float h, float r,
                   const Gdiplus::Color& c0, const Gdiplus::Color& c1,
                   const Gdiplus::Color* stroke = nullptr, float strokeW = 1.f, bool vertical = false) {
 Gdiplus::GraphicsPath p;
 RoundPath(p, x, y, w, h, r);
 Gdiplus::LinearGradientBrush br(
  Gdiplus::PointF(x, y),
  vertical ? Gdiplus::PointF(x, y + h) : Gdiplus::PointF(x + w, y),
  c0, c1);
 g.FillPath(&br, &p);
 if (stroke) {
  Gdiplus::Pen pn(*stroke, strokeW);
  g.DrawPath(&pn, &p);
 }
}

void DrawStr(Gdiplus::Graphics& g, const std::wstring& s, float x, float y, float w, float h,
             float sizePx, const Gdiplus::Color& col, int style = Gdiplus::FontStyleRegular,
             Gdiplus::StringAlignment align = Gdiplus::StringAlignmentNear) {
 Gdiplus::FontFamily ff(L"Microsoft JhengHei UI");
 Gdiplus::Font gdipFont(&ff, sizePx, style, Gdiplus::UnitPixel);
 Gdiplus::SolidBrush br(col);
 Gdiplus::StringFormat fmt;
 fmt.SetAlignment(align);
 fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
 fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
 fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
 Gdiplus::RectF rect(x, y, w, h);
 g.DrawString(s.c_str(), int(s.size()), &gdipFont, rect, &fmt, &br);
}

void AddHit(Surface& sf, float x, float y, float w, float h, HudCmd cmd, int param = 0,
            HitKind kind = HitButton, float low = 0.f, float high = 1.f, float step = 1.f, float val = 0.f) {
 sf.hits.push_back({{int(std::lround(x)), int(std::lround(y)), int(std::lround(x + w)), int(std::lround(y + h))},
                    kind, cmd, param, low, high, step, val});
}

void DrawButton(Gdiplus::Graphics& g, Surface& sf, float x, float y, float w, float h,
                const std::wstring& label, HudCmd cmd, int param = 0, bool accent = false, bool active = false,
                bool gold = false, float fontSize = 13.f, bool disabled = false, float rad = 7.f) {
 const int idx = int(sf.hits.size());
 const bool hov = !disabled && sf.hover == idx;
 Gdiplus::Color stroke = kBorderSoft;
 if (disabled) {
  FillRound(g, x, y, w, h, rad, C(170, 32, 26, 36), &stroke, 1.f);
  DrawStr(g, label, x + 6, y, w - 12, h, fontSize, kTextDim, Gdiplus::FontStyleRegular, Gdiplus::StringAlignmentCenter);
 } else if (gold) {
  stroke = hov ? C(255, 255, 232, 168) : C(210, 224, 184, 96);
  FillRoundGrad(g, x, y, w, h, rad, hov ? C(255, 248, 218, 144) : kGold, hov ? C(255, 218, 178, 92) : kGoldDark, &stroke, 1.2f);
  DrawStr(g, label, x + 6, y, w - 12, h, fontSize, C(255, 34, 22, 14), Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
 } else if (accent) {
  stroke = hov ? C(255, 255, 198, 226) : kPinkGlow;
  FillRoundGrad(g, x, y, w, h, rad, hov ? C(255, 255, 128, 182) : kPink, hov ? kPink : kPinkDark, &stroke, 1.2f);
  DrawStr(g, label, x + 6, y, w - 12, h, fontSize, C(255, 255, 255, 255), Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
 } else if (active) {
  stroke = kPink;
  FillRoundGrad(g, x, y, w, h, rad, C(240, 124, 42, 92), C(240, 88, 30, 74), &stroke, 1.4f);
  DrawStr(g, label, x + 6, y, w - 12, h, fontSize, C(255, 255, 228, 244), Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
 } else {
  stroke = hov ? kPink : kBorderSoft;
  FillRound(g, x, y, w, h, rad, hov ? kBgBtnHover : kBgBtn, &stroke, 1.f);
  DrawStr(g, label, x + 6, y, w - 12, h, fontSize, kTextMain, Gdiplus::FontStyleRegular, Gdiplus::StringAlignmentCenter);
 }
 if (!disabled) AddHit(sf, x, y, w, h, cmd, param);
}

void DrawPhoneSlider(Gdiplus::Graphics& g, Surface& sf, float x, float y, float w, float h,
                     const std::wstring& label, const std::wstring& valueTxt,
                     HudCmd cmd, int param, float val, float low, float high, float step,
                     const Gdiplus::Color& fillCol) {
 const int idx = int(sf.hits.size());
 const bool hov = sf.hover == idx || (drag.active && drag.cmd == cmd && drag.param == param);
 DrawStr(g, label, x, y, 76.f, h, 12.f, kTextMuted);
 DrawStr(g, valueTxt, x + w - 48.f, y, 48.f, h, 12.f, kTextMain, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentFar);
 const float tx = x + 78.f;
 const float tw = std::max(40.f, w - 130.f);
 const float cy = y + h * 0.5f;
 FillRound(g, tx, cy - 3.f, tw, 6.f, 3.f, C(220, 62, 48, 72));
 const float f = std::clamp((val - low) / std::max(0.001f, high - low), 0.f, 1.f);
 if (f > 0.01f) FillRound(g, tx, cy - 3.f, std::max(6.f, tw * f), 6.f, 3.f, fillCol);
 const float kx = tx + tw * f;
 Gdiplus::SolidBrush kb(hov ? C(255, 255, 255, 255) : fillCol);
 Gdiplus::Pen kp(C(255, 26, 16, 30), 1.5f);
 g.FillEllipse(&kb, kx - 6.5f, cy - 6.5f, 13.f, 13.f);
 g.DrawEllipse(&kp, kx - 6.5f, cy - 6.5f, 13.f, 13.f);
 AddHit(sf, tx - 6.f, y, tw + 12.f, h, cmd, param, HitSlider, low, high, step, val);
}

void DrawSpiral(Gdiplus::Graphics& g, float cx, float cy, float radius, float angleRad, float pulse, bool hypnotized) {
 // Outer ambient glow ring
 for (int ring = 3; ring >= 1; --ring) {
  const float rr = radius * (1.f + ring * 0.08f + pulse * 0.06f);
  const BYTE a = static_cast<BYTE>((hypnotized ? 58 : 28) / ring);
  Gdiplus::SolidBrush glow(C(a, 232, 82, 186));
  g.FillEllipse(&glow, cx - rr, cy - rr, rr * 2.f, rr * 2.f);
 }
 // Deep disc background
 Gdiplus::GraphicsPath disc;
 disc.AddEllipse(cx - radius, cy - radius, radius * 2.f, radius * 2.f);
 Gdiplus::PathGradientBrush pgb(&disc);
 Gdiplus::Color surr[]{C(255, 34, 14, 52)};
 int cnt = 1;
 pgb.SetCenterColor(hypnotized ? C(255, 198, 92, 238) : C(255, 126, 56, 168));
 pgb.SetSurroundColors(surr, &cnt);
 g.FillPath(&pgb, &disc);

 // Clip to circle and render 4 crisp glowing Archimedean spiral arms
 auto state = g.Save();
 g.SetClip(&disc);
 constexpr int kArms = 4;
 constexpr int kSteps = 64;
 for (int arm = 0; arm < kArms; ++arm) {
  const float base = angleRad + arm * (6.2831853f / kArms);
  Gdiplus::PointF pts[kSteps];
  for (int i = 0; i < kSteps; ++i) {
   const float t = float(i) / float(kSteps - 1);
   const float rr = radius * (0.04f + 0.98f * t);
   const float theta = base + t * 11.2f;
   pts[i] = Gdiplus::PointF(cx + std::cos(theta) * rr, cy + std::sin(theta) * rr);
  }
  const Gdiplus::Color armCol = (arm % 2 == 0)
   ? (hypnotized ? C(240, 255, 134, 214) : C(210, 224, 108, 206))
   : (hypnotized ? C(220, 178, 128, 255) : C(185, 152, 92, 228));
  Gdiplus::Pen pen(armCol, hypnotized ? 4.4f : 3.6f);
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  pen.SetLineJoin(Gdiplus::LineJoinRound);
  g.DrawLines(&pen, pts, kSteps);
 }
 // Bright center iris pulse
 const float ir = radius * (0.14f + pulse * 0.05f);
 Gdiplus::SolidBrush core(C(240, 255, 226, 248));
 g.FillEllipse(&core, cx - ir, cy - ir, ir * 2.f, ir * 2.f);
 g.Restore(state);

 Gdiplus::Pen rim(hypnotized ? kPink : C(200, 182, 104, 224), 2.f);
 g.DrawEllipse(&rim, cx - radius, cy - radius, radius * 2.f, radius * 2.f);
}

void DrawMeterCard(Gdiplus::Graphics& g, float x, float y, float w, float h,
                   const std::wstring& zh, const std::wstring& en, float pct, const Gdiplus::Color& col) {
 const Gdiplus::Color edge = C(170, col.GetR(), col.GetG(), col.GetB());
 FillRound(g, x, y, w, h, 8.f, kBgPanel, &edge, 1.f);
 // Diagonal accent bar on left
 FillRound(g, x + 6.f, y + 8.f, 4.f, h - 16.f, 2.f, col);
 const float enX = x + (zh.size() >= 3 ? 64.f : 50.f);
 DrawStr(g, zh, x + 16.f, y + 3.f, 52.f, 20.f, 13.f, kTextMain, Gdiplus::FontStyleBold);
 DrawStr(g, en, enX, y + 4.f, 92.f, 18.f, 10.f, kTextDim, Gdiplus::FontStyleBold);
 wchar_t numBuf[16]{};
 swprintf_s(numBuf, L"%.0f", std::clamp(pct, 0.f, 100.f));
 DrawStr(g, numBuf, x + w - 70.f, y + 1.f, 58.f, 26.f, 21.f, col,
         Gdiplus::FontStyleBold | Gdiplus::FontStyleItalic, Gdiplus::StringAlignmentFar);
 const float bx = x + 16.f, by = y + h - 13.f, bw = w - 28.f;
 FillRound(g, bx, by, bw, 6.f, 3.f, C(210, 56, 40, 62));
 const float f = std::clamp(pct / 100.f, 0.f, 1.f);
 if (f > 0.01f) FillRound(g, bx, by, std::max(6.f, bw * f), 6.f, 3.f, col);
}

std::wstring TargetLabel() {
 if (!snapshot.hypnoLockedName.empty()) {
  if (snapshot.hypnoLockedIsNpc) return Wide(snapshot.hypnoLockedName);
  return EaiLanguage::Translate(Wide(snapshot.hypnoLockedName));
 }
 if (snapshot.draftTarget.empty()) return L"未鎖定目標";
 return EaiLanguage::Translate(Wide(CharacterNames::Name(snapshot.draftTarget)));
}

std::wstring AimTargetLabel() {
 if (!snapshot.aimHasTarget) return L"範圍內無目標";
 return (snapshot.aimIsNpc ? L"[NPC] " : L"") + Wide(snapshot.aimTargetName);
}

int FemaleCount() {
 int n = 0;
 for (const auto& op : snapshot.operatorRoster) {
  if (!op.male && op.enabled) ++n;
 }
 return n > 0 ? n : int(snapshot.targets.size());
}

std::wstring StatusLineText() {
 if (snapshot.hypnoFollowEnabled && !snapshot.hypnoInScene && !snapshot.hypnoFollowStatus.empty()) {
  return L"跟我來：" + Wide(snapshot.hypnoFollowStatus);
 }
 if (!snapshot.spawnCharacterStatus.empty() && snapshot.hypnoStatus.rfind("正在召喚", 0) == 0) {
  return Wide(snapshot.spawnCharacterStatus);
 }
 return Wide(snapshot.hypnoStatus);
}

std::wstring ActiveModeName() {
 static const wchar_t* kModes[]{L"常識改變", L"睡眠", L"戀人", L"癡女化", L"時間停止", L"記憶消除", L"認識阻害", L"透視"};
 return kModes[std::clamp(snapshot.hypnoMode, 0, 7)];
}

std::wstring ActivePosName() {
 for (const auto& p : snapshot.hypnoPositions) {
  if (p.key == snapshot.hypnoActivePosition) return Wide(p.name);
 }
 return L"正常位";
}

std::wstring PhaseZh(const std::string& ph) {
 if (ph == "Standby") return L"待機中";
 if (ph == "Insert") return L"插入／導入";
 if (ph == "Weak") return L"慢速循環";
 if (ph == "Strong") return L"快速循環";
 if (ph == "Finish") return L"高潮中";
 if (ph == "After") return L"事後餘韻";
 return L"待機中";
}

void PushLayered(HWND hwnd, Surface& sf, int sx, int sy) {
 if (!hwnd || !sf.dc) return;
 POINT src{0, 0};
 POINT dst{sx, sy};
 SIZE sz{sf.w, sf.h};
 BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
 UpdateLayeredWindow(hwnd, nullptr, &dst, &sz, sf.dc, &src, 0, &bf, ULW_ALPHA);
}

void RenderTop(int originX, int originY, int clientW) {
 if (!topWnd) return;
 const int h = 64;
 const int w = std::clamp(clientW, 480, 2560);
 auto& sf = surf[W_Top];
 if (!sf.Ensure(w, h)) return;
 sf.Clear();
 sf.hits.clear();

 Gdiplus::Graphics g(sf.dc);
 g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
 g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

 const bool inter = editing.load();
 const bool hypnotized = snapshot.hypnoDepth >= 20.f;

 // Top-left character & quick utility bar
 const std::wstring target = TargetLabel();
 if (inter) {
  const float pillW = 420.f;
  FillRound(g, 14.f, 10.f, pillW, 42.f, 10.f, kBgPanel, &kBorderSoft, 1.f);
  FillRound(g, 20.f, 17.f, 4.f, 28.f, 2.f, kPink);
  DrawButton(g, sf, 30.f, 15.f, 92.f, 32.f, target + L" ▾", CmdTargetMenu, 0, false, false, false, 12.f, false, 6.f);
  DrawButton(g, sf, 126.f, 15.f, 68.f, 32.f, snapshot.firstPersonEnabled ? L"第一人稱" : L"第三人稱", CmdToggleFp, 0, false, snapshot.firstPersonEnabled, false, 11.5f, false, 6.f);
  DrawButton(g, sf, 198.f, 15.f, 64.f, 32.f, snapshot.hypnoHideGameUi ? L"原UI:隱" : L"原UI:顯", CmdToggleHideGameUi, 0, false, snapshot.hypnoHideGameUi, false, 11.5f, false, 6.f);
  DrawButton(g, sf, 266.f, 15.f, 58.f, 32.f, phoneOpen ? L"收手機" : L"開手機", CmdTogglePhone, 0, false, phoneOpen, false, 11.5f, false, 6.f);
  DrawButton(g, sf, 328.f, 15.f, 50.f, 32.f, L"進階", CmdOpenAdvanced, 0, false, false, false, 11.5f, false, 6.f);
  DrawButton(g, sf, 382.f, 15.f, 42.f, 32.f,
             EaiLanguage::language == EaiLanguage::Language::Japanese ? L"日" :
             EaiLanguage::language == EaiLanguage::Language::English ? L"EN" : L"中",
             CmdLanguageMenu, 0, false, false, false, 11.5f, false, 6.f);
 } else {
  FillRound(g, 14.f, 12.f, 206.f, 36.f, 9.f, C(188, 22, 17, 26), &kBorderSoft, 1.f);
  FillRound(g, 20.f, 18.f, 4.f, 24.f, 2.f, hypnotized ? kPink : kTextDim);
  DrawStr(g, target + L"  [F1]", 30.f, 12.f, 182.f, 36.f, 13.f, kTextMain, Gdiplus::FontStyleBold);
 }

 // Top-center Hypnosis Banner (classic HypnoWorker 1.4 pink banner!)
 if ((hypnotized || snapshot.hypnoFreeUnlock) && w >= 860) {
  const float bw = (w < 1440) ? 268.f : 310.f;
  const float bx = (float(w) - bw) * 0.5f;
  const Gdiplus::Color edge = hypnotized ? kPinkGlow : kGold;
  FillRoundGrad(g, bx, 8.f, bw, 46.f, 9.f,
                hypnotized ? C(230, 82, 24, 68) : C(210, 48, 36, 22),
                hypnotized ? C(230, 42, 16, 48) : C(210, 32, 24, 18), &edge, 1.2f);
  const std::wstring topLine = hypnotized
   ? (L"催眠中 · " + ActiveModeName() + (snapshot.hypnoMode == 4 ? L"（時間凍結）" : L""))
   : L"自由解鎖模式 · 體位全開";
  DrawStr(g, topLine, bx + 12.f, 11.f, bw - 24.f, 22.f, 13.f,
          hypnotized ? C(255, 255, 224, 240) : kGold, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
  const std::wstring subLine = hypnotized
   ? (Wide(snapshot.hypnoStageName) + L"  " + std::to_wstring(int(std::lround(snapshot.hypnoDepth))) + L"%")
   : (L"HYPNOSIS · 可直接開始互動");
  DrawStr(g, subLine, bx + 12.f, 32.f, bw - 24.f, 16.f, 11.f,
          kTextMuted, Gdiplus::FontStyleRegular, Gdiplus::StringAlignmentCenter);
  if (hypnotized) {
   FillRound(g, bx + 18.f, 49.f, bw - 36.f, 3.f, 1.5f, C(180, 62, 34, 64));
   const float df = std::clamp(snapshot.hypnoDepth / 100.f, 0.f, 1.f);
   if (df > 0.01f) FillRound(g, bx + 18.f, 49.f, std::max(4.f, (bw - 36.f) * df), 3.f, 1.5f, kPink);
  }
 }

 // Top-right compact status chip
 const float rw = inter ? 228.f : 186.f;
 const float rx = float(w) - rw - 14.f;
 FillRound(g, rx, 10.f, rw, 40.f, 9.f, kBgPanel, &kBorderSoft, 1.f);
 wchar_t sbuf[64]{};
 swprintf_s(sbuf, L"深度 %.0f%% · 開發 %.0f%%", snapshot.hypnoDepth, snapshot.hypnoDevelopment);
 DrawStr(g, sbuf, rx + 12.f, 10.f, rw - (inter ? 68.f : 24.f), 40.f, 12.f, kTextMain);
 if (inter) {
  DrawButton(g, sf, rx + rw - 54.f, 15.f, 46.f, 30.f, L"收起", CmdCollapse, 0, false, false, false, 12.f, false, 6.f);
 }

 PushLayered(topWnd, sf, originX, originY);
 SetWindowPos(topWnd, HWND_TOPMOST, originX, originY, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void RenderLeft(int originX, int originY, int clientH) {
 if (!leftWnd) return;
 const bool inter = editing.load();
 const bool inH = snapshot.hypnoInScene;
 const bool hypnotized = snapshot.hypnoDepth >= 20.f || snapshot.hypnoFreeUnlock;
 const int w = 332;

 // Compute exact height based on live state so window hugs the content tightly
 int h = 0;
 const float meterPleasure = std::max(snapshot.hypnoArousal, snapshot.expressionPleasure * 100.f);
 const float meterClimax = std::clamp(snapshot.expressionClimax * 100.f, 0.f, 100.f);

 if (!inter) {
  h = inH ? 134 : (snapshot.hypnoFollowEnabled ? 84 : 66);
 } else if (inH) {
  h = touchMenuOpen ? 484 : 412;
 } else if (!hypnotized) {
  h = 224;
 } else {
  h = touchMenuOpen ? 396 : 328;
 }
 h = std::min(h, std::max(140, clientH - 86));

 auto& sf = surf[W_Left];
 if (!sf.Ensure(w, h)) return;
 sf.Clear();
 sf.hits.clear();

 Gdiplus::Graphics g(sf.dc);
 g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
 g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

 float y = 4.f;
 DrawMeterCard(g, 4.f, y, float(w - 8), 46.f, L"快感", L"PLEASURE", meterPleasure, kPink);
 y += 52.f;

 if (inH) {
  DrawMeterCard(g, 4.f, y, float(w - 8), 46.f, L"射精感", L"CLIMAX", meterClimax, kCyan);
  y += 52.f;
 }

 if (!inter) {
  if (inH) {
   FillRound(g, 4.f, y, float(w - 8), 22.f, 6.f, C(196, 22, 17, 26), &kBorderSoft, 1.f);
   const std::wstring camHint = snapshot.firstPersonEnabled
    ? L"第一人稱 · 左/右拖轉頭 · 滾輪FOV · 雙擊中鍵重置"
    : L"左拖旋轉 · 中拖平移 · 雙擊中鍵重置 · 滾輪縮放";
   DrawStr(g, camHint, 10.f, y, float(w - 20), 22.f, 10.5f, kTextMuted, Gdiplus::FontStyleRegular, Gdiplus::StringAlignmentCenter);
  } else if (snapshot.hypnoFollowEnabled) {
   FillRound(g, 4.f, y, float(w - 8), 22.f, 6.f, C(196, 28, 18, 36), &kPink, 1.f);
   DrawStr(g, L"● 跟我來 · " + Wide(snapshot.hypnoFollowStatus), 10.f, y, float(w - 20), 22.f, 10.5f, C(255, 255, 214, 236), Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
  }
 } else if (!inH) {
  // Post-hypnosis / Conversation state (tutorial_3.png!)
  const float cardH = float(h) - y - 4.f;
  FillRound(g, 4.f, y, float(w - 8), cardH, 10.f, kBgPanelAlt, &kBorderSoft, 1.f);
  float cy = y + 10.f;
  const float half = (float(w - 28) - 8.f) * 0.5f;
  const std::wstring spawnLbl = L"召喚女角(" + std::to_wstring(FemaleCount()) + L") ▾";
  const std::wstring followLbl = snapshot.hypnoFollowEnabled ? L"● 跟我來:開" : L"○ 跟我來";
  if (!hypnotized) {
   DrawStr(g, L"先召喚女角並用手機催眠，或自由解鎖", 16.f, cy, float(w - 32), 24.f, 12.f, kTextMuted,
           Gdiplus::FontStyleRegular, Gdiplus::StringAlignmentCenter);
   cy += 28.f;
   DrawButton(g, sf, 14.f, cy, float(w - 28), 38.f, L"舉起右手催眠手機", CmdTogglePhone, 1, true, false, false, 14.f);
   cy += 44.f;
   DrawButton(g, sf, 14.f, cy, half, 30.f, spawnLbl, CmdSpawnFemaleMenu, 0, false, false, false, 11.5f);
   DrawButton(g, sf, 14.f + half + 8.f, cy, half, 30.f, followLbl, CmdToggleFollow, 0, false, snapshot.hypnoFollowEnabled, false, 11.5f);
   cy += 36.f;
   DrawButton(g, sf, 14.f, cy, float(w - 28), 30.f, L"○ 自由解鎖（跳過催眠直接做愛）", CmdToggleFreeUnlock, 0, false, false, false, 12.f);
  } else {
   if (snapshot.hypnoLockedIsNpc) {
    DrawButton(g, sf, 14.f, cy, float(w - 28), 38.f,
               L"♥  NPC 素體 H 動畫 (21體位)", CmdStartH, 0, true, false, false, 13.f, false, 8.f);
   } else {
    DrawButton(g, sf, 14.f, cy, float(w - 28), 38.f, L"♥  開始做愛 (H)", CmdStartH, 0, true, false, false, 14.5f);
   }
   cy += 44.f;
   DrawButton(g, sf, 14.f, cy, half, 30.f, followLbl, CmdToggleFollow, 0, false, snapshot.hypnoFollowEnabled, false, 12.f);
   DrawButton(g, sf, 14.f + half + 8.f, cy, half, 30.f, spawnLbl, CmdSpawnFemaleMenu, 0, false, false, false, 11.5f);
   cy += 36.f;
   DrawButton(g, sf, 14.f, cy, half, 32.f, touchMenuOpen ? L"觸摸 ▴" : L"觸摸 ▾", CmdToggleTouchMenu, 0, false, touchMenuOpen, false, 12.5f);
   DrawButton(g, sf, 14.f + half + 8.f, cy, half, 32.f, L"低聲耳語", CmdWhisper, 0, false, false, false, 12.5f);
   cy += 38.f;
   if (touchMenuOpen) {
    static const wchar_t* kParts[]{L"後頸", L"大腿", L"臀部", L"胸部", L"耳朵"};
    const float pw = (float(w - 28) - 12.f) / 3.f;
    for (int i = 0; i < 5; ++i) {
     const int col = i % 3, row = i / 3;
     const bool isWeak = (i == snapshot.hypnoWeakPoint);
     std::wstring lbl = isWeak ? (L"★" + std::wstring(kParts[i])) : kParts[i];
     DrawButton(g, sf, 14.f + col * (pw + 6.f), cy + row * 32.f, pw, 26.f, lbl, CmdTouchPart, i, false, isWeak, false, 11.5f, false, 6.f);
    }
    cy += 68.f;
   }
   DrawButton(g, sf, 14.f, cy, half, 32.f, L"服從指令", CmdCommand, 0, false, false, false, 12.5f);
   DrawButton(g, sf, 14.f + half + 8.f, cy, half, 32.f, L"響指喚醒", CmdSnapRelease, 0, false, false, false, 12.5f);
   cy += 38.f;
   const std::wstring clothLbl = snapshot.hypnoLockedIsNpc
    ? (snapshot.npcStripStage == 0 ? L"脫衣 (1/2 脫外套)" :
       snapshot.npcStripStage == 1 ? L"脫衣 (2/2 全裸)" : L"一鍵穿回全部")
    : (snapshot.clothPullStrippedCount > 0
       ? (L"穿回服裝 (" + std::to_wstring(snapshot.clothPullStrippedCount) + L")")
       : (snapshot.clothPullEnabled ? L"拖曳脫衣:開" : L"拖曳脫衣:關"));
   DrawButton(g, sf, 14.f, cy, half, 30.f, clothLbl, CmdClothToggleOrRestore, 0, false,
              snapshot.hypnoLockedIsNpc && snapshot.npcStripStage > 0,
              (!snapshot.hypnoLockedIsNpc && snapshot.clothPullStrippedCount > 0) ||
              (snapshot.hypnoLockedIsNpc && snapshot.npcStripStage == 2), 11.5f);
   DrawButton(g, sf, 14.f + half + 8.f, cy, half, 30.f, snapshot.hypnoFreeUnlock ? L"● 自由解鎖" : L"○ 自由解鎖", CmdToggleFreeUnlock, 0, false, snapshot.hypnoFreeUnlock, false, 11.5f, false, 6.f);
   cy += 36.f;
   DrawButton(g, sf, 14.f, cy, half, 26.f,
              snapshot.hypnoLockedIsNpc ? Wide(snapshot.npcSkinLabel) :
              (L"弱點：" + std::wstring(
               snapshot.hypnoWeakPoint == 0 ? L"後頸" : snapshot.hypnoWeakPoint == 1 ? L"大腿" :
               snapshot.hypnoWeakPoint == 2 ? L"臀部" : snapshot.hypnoWeakPoint == 3 ? L"胸部" : L"耳朵")),
              snapshot.hypnoLockedIsNpc ? CmdNpcSkinCycle : CmdSetWeakPoint,
              0, false, snapshot.hypnoLockedIsNpc && snapshot.npcSkinPreset > 0, false, 11.f, false, 6.f);
   DrawButton(g, sf, 14.f + half + 8.f, cy, half, 26.f, snapshot.breastEnabled ? L"● 胸晃:開" : L"○ 胸晃:關", CmdToggleBreast, 0, false, snapshot.breastEnabled, false, 11.f, false, 6.f);
   cy += 30.f;
   DrawStr(g, StatusLineText(), 14.f, cy, float(w - 28), 20.f, 10.5f, kTextDim);
  }
 } else {
  // Active H-scene panel (exact layout from h_1.png!)
  const float cardH = float(h) - y - 4.f;
  FillRound(g, 4.f, y, float(w - 8), cardH, 10.f, kBgPanelAlt, &kBorderSoft, 1.f);
  float cy = y + 8.f;
  DrawStr(g, PhaseZh(snapshot.hypnoActivePhase), 16.f, cy, 160.f, 22.f, 13.f, C(255, 255, 206, 232), Gdiplus::FontStyleBold);
  DrawButton(g, sf, float(w - 110), cy - 1.f, 96.f, 24.f, snapshot.hypnoFreeUnlock ? L"● 自由解鎖" : L"○ 自由解鎖", CmdToggleFreeUnlock, 0, false, snapshot.hypnoFreeUnlock, false, 11.f, false, 6.f);
  cy += 28.f;

  // Position selector row
  DrawStr(g, L"體位", 16.f, cy, 42.f, 32.f, 12.f, kTextMuted);
  DrawButton(g, sf, 58.f, cy, float(w - 72), 32.f, ActivePosName() + L"  ▾", CmdPositionMenu, 0, false, false, false, 13.f);
  cy += 38.f;

  // Playback speed slider
  wchar_t spBuf[16]{};
  swprintf_s(spBuf, L"%.1f×", snapshot.animationSpeed);
  DrawPhoneSlider(g, sf, 16.f, cy, float(w - 30), 26.f, L"速度", spBuf, CmdSpeedSlider, 0, snapshot.animationSpeed, 0.5f, 2.0f, 0.1f, kPink);
  cy += 30.f;

  // 6 Phase chips (2×3 compact pill row)
  static const char* kPhKeys[]{"Standby", "Insert", "Weak", "Strong", "Finish", "After"};
  static const wchar_t* kPhLbls[]{L"待機", L"插入", L"慢速", L"快速", L"高潮", L"餘韻"};
  const float phW = (float(w - 28) - 10.f) / 3.f;
  for (int i = 0; i < 6; ++i) {
   const int col = i % 3, row = i / 3;
   const bool act = snapshot.hypnoActivePhase == kPhKeys[i];
   DrawButton(g, sf, 14.f + col * (phW + 5.f), cy + row * 28.f, phW, 24.f, kPhLbls[i], CmdPhase, i, false, act, false, 11.f, false, 5.f);
  }
  cy += 60.f;

  // Quick H-scene toggles (FP / Head Hide / Breast / Touch)
  const float tW = (float(w - 28) - 12.f) / 4.f;
  DrawButton(g, sf, 14.f, cy, tW, 26.f, snapshot.firstPersonEnabled ? L"第一人稱" : L"環繞視角", CmdToggleFp, 0, false, snapshot.firstPersonEnabled, false, 10.5f, false, 6.f);
  DrawButton(g, sf, 14.f + (tW + 4.f), cy, tW, 26.f, snapshot.controlledVisibility == 1 ? L"頭:隱藏" : L"罪袋頭", CmdToggleHead, 0, false, snapshot.controlledVisibility == 1, false, 10.5f, false, 6.f);
  DrawButton(g, sf, 14.f + 2 * (tW + 4.f), cy, tW, 26.f, snapshot.breastEnabled ? L"胸晃:開" : L"胸晃:關", CmdToggleBreast, 0, false, snapshot.breastEnabled, false, 10.5f, false, 6.f);
  DrawButton(g, sf, 14.f + 3 * (tW + 4.f), cy, tW, 26.f, touchMenuOpen ? L"觸摸 ▴" : L"觸摸 ▾", CmdToggleTouchMenu, 0, false, touchMenuOpen, false, 10.5f, false, 6.f);
  cy += 32.f;

  if (touchMenuOpen) {
   static const wchar_t* kParts[]{L"後頸", L"大腿", L"臀部", L"胸部", L"耳朵"};
   const float pw = (float(w - 28) - 12.f) / 3.f;
   for (int i = 0; i < 5; ++i) {
    const int col = i % 3, row = i / 3;
    const bool isWeak = (i == snapshot.hypnoWeakPoint);
    DrawButton(g, sf, 14.f + col * (pw + 6.f), cy + row * 32.f, pw, 26.f, isWeak ? (L"★" + std::wstring(kParts[i])) : kParts[i], CmdTouchPart, i, false, isWeak, false, 11.f, false, 5.f);
   }
   cy += 70.f;
  }

  // Primary Insert/Advance + Ejaculate + Stop row
  const float btnSpan = float(w - 28);
  const float mainW = btnSpan * 0.48f;
  const float ejW = btnSpan * 0.25f;
  const float stW = btnSpan - mainW - ejW - 10.f;
  DrawButton(g, sf, 14.f, cy, mainW, 36.f,
             snapshot.hypnoActivePhase == "Standby" ? L"▶ 插入" :
             snapshot.hypnoActivePhase == "Finish" ? L"→ 餘韻" : L"▶ 推進",
             CmdAdvancePhase, 0, true, false, false, 13.f);
  DrawButton(g, sf, 14.f + mainW + 5.f, cy, ejW, 36.f, L"射精", CmdEjaculate, 0, false, true, false, 13.f);
  DrawButton(g, sf, 14.f + mainW + ejW + 10.f, cy, stW, 36.f, L"停止", CmdStopH, 0, false, false, false, 12.5f);
  cy += 42.f;

  // Signature bottom cream/gold clothing bar (h_1.png!)
  if (snapshot.hypnoLockedIsNpc) {
   const float skinW = 86.f;
   const float rem = btnSpan - skinW - 6.f;
   if (snapshot.npcStripStage > 0) {
    const float cLeft = rem * 0.60f;
    DrawButton(g, sf, 14.f, cy, cLeft, 32.f,
               snapshot.npcStripStage == 1 ? L"脫內衣(2/2全裸)" : L"一鍵穿回全部",
               CmdClothToggleOrRestore, 0, false, false, true, 11.f);
    DrawButton(g, sf, 14.f + cLeft + 4.f, cy, rem - cLeft - 4.f, 32.f,
               L"穿回一件", CmdClothRestoreLast, 0, false, false, false, 11.f);
   } else {
    DrawButton(g, sf, 14.f, cy, rem, 32.f,
               L"脫外套 (1/2 內衣素體)",
               CmdClothToggleOrRestore, 0, false, false, true, 11.f);
   }
   DrawButton(g, sf, 14.f + rem + 6.f, cy, skinW, 32.f,
              Wide(snapshot.npcSkinLabel), CmdNpcSkinCycle, 0, false,
              snapshot.npcSkinPreset > 0, false, 10.5f, false, 6.f);
  } else if (snapshot.clothPullStrippedCount > 0) {
   const float cLeft = btnSpan * 0.62f;
   DrawButton(g, sf, 14.f, cy, cLeft, 32.f,
              L"一鍵穿回全部 (" + std::to_wstring(snapshot.clothPullStrippedCount) + L")",
              CmdClothToggleOrRestore, 0, false, false, true, 11.5f);
   DrawButton(g, sf, 14.f + cLeft + 6.f, cy, btnSpan - cLeft - 6.f, 32.f,
              L"復原一件", CmdClothRestoreLast, 0, false, false, false, 11.5f);
  } else {
   DrawButton(g, sf, 14.f, cy, btnSpan, 32.f,
              snapshot.clothPullEnabled ? L"服裝脫衣：開（環繞下拖衣可脫）" : L"服裝脫衣：關（點此開啟）",
              CmdClothToggleOrRestore, 0, false, false, true, 11.5f);
  }
  cy += 35.f;
  DrawStr(g, Wide(snapshot.hypnoStatus), 14.f, cy, btnSpan, 18.f, 10.5f, kTextDim);
 }

 const int sx = originX + 14;
 const int sy = originY + std::max(72, clientH - h - 14);
 PushLayered(leftWnd, sf, sx, sy);
 SetWindowPos(leftWnd, HWND_TOPMOST, sx, sy, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void RenderPhone(int originX, int originY, int clientW, int clientH) {
 if (!phoneWnd) return;
 const bool inter = editing.load();
 const bool raised = inter && phoneOpen;
 const bool hypnotized = snapshot.hypnoDepth >= 20.f;
 const int w = raised ? 268 : 228;
 const int h = raised ? std::min(504, std::max(420, clientH - 96)) : 78;

 auto& sf = surf[W_Phone];
 if (!sf.Ensure(w, h)) return;
 sf.Clear();
 sf.hits.clear();

 Gdiplus::Graphics g(sf.dc);
 g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
 g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

 SYSTEMTIME st{};
 GetLocalTime(&st);
 wchar_t clockBuf[16]{};
 swprintf_s(clockBuf, L"%02d:%02d", st.wHour, st.wMinute);

 if (!raised) {
  // Lowered right-hand phone peek (exact feel of tutorial_3.png bottom-right!)
  const Gdiplus::Color rim = hypnotized ? kPinkGlow : C(190, 140, 96, 178);
  FillRoundGrad(g, 4.f, 4.f, float(w - 8), float(h + 14), 18.f, C(238, 34, 18, 48), C(240, 20, 12, 28), &rim, 1.6f, true);
  DrawStr(g, clockBuf, 18.f, 11.f, 54.f, 16.f, 11.f, kTextMuted);
  DrawStr(g, hypnotized ? (L"催眠 " + std::to_wstring(int(std::lround(snapshot.hypnoDepth))) + L"%") : L"待機中",
          float(w - 94), 11.f, 76.f, 16.f, 11.f, hypnotized ? kPink : kTextDim, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentFar);
  DrawStr(g, L"催眠アプリ", 18.f, 29.f, float(w - 36), 24.f, 15.f, kTextMain, Gdiplus::FontStyleBold);
  DrawStr(g, L"對象：" + TargetLabel() + L" · Ver.14", 18.f, 52.f, float(w - 36), 18.f, 11.f, kTextMuted);
  if (inter) AddHit(sf, 4.f, 4.f, float(w - 8), float(h - 4), CmdTogglePhone, 1);
 } else {
  // Full raised right-hand smartphone (exact layout from tutorial_3.png & yobai_1.png!)
  const Gdiplus::Color rim = hypnotized ? kPinkGlow : C(210, 154, 102, 198);
  // Phone outer bezel
  FillRoundGrad(g, 4.f, 4.f, float(w - 8), float(h - 8), 26.f, C(248, 32, 16, 46), C(248, 18, 10, 26), &rim, 2.f, true);
  // Top speaker notch
  FillRound(g, float(w) * 0.5f - 32.f, 10.f, 64.f, 5.f, 2.5f, C(200, 68, 52, 82));
  // Status bar
  DrawStr(g, clockBuf, 20.f, 18.f, 52.f, 16.f, 11.f, kTextMuted);
  DrawStr(g, snapshot.connected ? L"● 已連線" : L"○ 未連線", float(w - 92), 18.f, 72.f, 16.f, 11.f,
          snapshot.connected ? C(255, 130, 238, 168) : kGold, Gdiplus::FontStyleRegular, Gdiplus::StringAlignmentFar);

  // App tabs: 催眠 | 相機 (exact HypnoWorker phone tabs!)
  const float tabW = (float(w - 36) - 6.f) * 0.5f;
  DrawButton(g, sf, 18.f, 38.f, tabW, 26.f, L"催眠", CmdPhoneTab, 0, false, phoneTab == 0, false, 12.f, false, 8.f);
  DrawButton(g, sf, 18.f + tabW + 6.f, 38.f, tabW, 26.f, L"相機", CmdPhoneTab, 1, false, phoneTab == 1, false, 12.f, false, 8.f);

  float y = 72.f;
  if (phoneTab == 0) {
   DrawStr(g, L"催眠アプリ", 18.f, y, float(w - 36), 24.f, 16.f, kTextMain, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
   y += 26.f;
   const bool canCast = snapshot.aimHasTarget;
   const float showDepth = canCast ? snapshot.aimTargetDepth : 0.f;
   const bool targetHypnotized = canCast && showDepth >= 20.f;
   // Target pill inside phone strictly reflects the character inside the camera reticle!
   const Gdiplus::Color pillRim = canCast ? (snapshot.aimIsNpc ? kCyan : kPink) : kBorderSoft;
   FillRound(g, 18.f, y, float(w - 36), 28.f, 8.f, C(190, 48, 28, 66), &pillRim, 1.f);
   DrawStr(g, AimTargetLabel(), 26.f, y, 146.f, 28.f, 11.5f, canCast ? kTextMain : kTextDim, Gdiplus::FontStyleBold);
   wchar_t pctBuf[24]{};
   if (canCast) swprintf_s(pctBuf, L"%.0f%%", showDepth);
   else wcscpy_s(pctBuf, L"--");
   DrawStr(g, pctBuf, float(w - 70), y, 44.f, 28.f, 12.f, targetHypnotized ? kPink : kTextMuted, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentFar);
   y += 34.f;

   // Hero animated hypnotic spiral (only glows & casts when a valid target is inside reticle!)
   const float spR = std::clamp(float(h - 332) * 0.5f, 52.f, 70.f);
   const float spCx = float(w) * 0.5f;
   const float spCy = y + spR + 4.f;
   DrawSpiral(g, spCx, spCy, spR, spiralAngle, canCast ? spiralPulse : 0.f, targetHypnotized);
   if (canCast) AddHit(sf, spCx - spR, spCy - spR, spR * 2.f, spR * 2.f, CmdCastHypno, 0, HitSpiral);
   y = spCy + spR + 8.f;

   // Status line + depth bar
   const std::wstring stTxt = !canCast
    ? L"請將鏡頭對準女角或 NPC"
    : targetHypnotized
       ? (L"催眠中（" + ActiveModeName() + L"）· " + std::to_wstring(int(std::lround(showDepth))) + L"%")
       : L"已對準目標 · 點擊發動催眠";
   DrawStr(g, stTxt, 16.f, y, float(w - 32), 20.f, 11.5f,
           !canCast ? kTextDim : targetHypnotized ? C(255, 255, 210, 236) : kPinkGlow,
           Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
   y += 22.f;
   FillRound(g, 22.f, y, float(w - 44), 5.f, 2.5f, C(210, 62, 34, 72));
   const float df = std::clamp(showDepth / 100.f, 0.f, 1.f);
   if (df > 0.01f) FillRound(g, 22.f, y, std::max(5.f, float(w - 44) * df), 5.f, 2.5f, kPink);
   y += 12.f;

   // All 8 Hypnosis Mode chips (exact HypnoWorker 1.4 modes!)
   static const wchar_t* kModes[]{L"常識", L"睡眠", L"戀人", L"癡女", L"時停", L"消記", L"阻認", L"透視"};
   const float m4 = (float(w - 36) - 9.f) / 4.f;
   for (int i = 0; i < 8; ++i) {
    const int col = i % 4, row = i / 4;
    DrawButton(g, sf, 18.f + col * (m4 + 3.f), y + row * 31.f, m4, 27.f, kModes[i], CmdHypnoMode, i, false, snapshot.hypnoMode == i, false, 11.5f, false, 5.f);
   }
   y += 66.f;
   const float m2 = (float(w - 36) - 6.f) * 0.5f;

   // Primary cast CTA (disabled when no valid target is inside camera range/reticle!)
   const std::wstring castLbl = !canCast
    ? L"範圍內無目標"
    : targetHypnotized ? L"強化催眠" : L"發動催眠";
   DrawButton(g, sf, 18.f, y, float(w - 36), 38.f,
              castLbl, CmdCastHypno, 0, canCast, false, false, 13.5f, !canCast, 10.f);
   y += 46.f;

   // Footer: Archetype + Lower phone
   static const wchar_t* kArch[]{L"辣妹", L"小惡魔", L"高冷", L"傲嬌"};
   DrawButton(g, sf, 18.f, y, m2, 26.f, L"性格：" + std::wstring(kArch[std::clamp(snapshot.hypnoArchetype, 0, 3)]), CmdCycleArchetype, 0, false, false, false, 11.f, false, 6.f);
   DrawButton(g, sf, 18.f + m2 + 6.f, y, m2, 26.f, L"收起手機", CmdTogglePhone, 0, false, false, false, 11.f, false, 6.f);
  } else {
   // Camera & Settings App tab inside smartphone
   DrawStr(g, L"相機 / 實況設定", 18.f, y, float(w - 36), 22.f, 14.5f, kTextMain, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
   y += 28.f;
   DrawButton(g, sf, 18.f, y, float(w - 36), 32.f,
              snapshot.firstPersonEnabled ? L"● 第一人稱：開 (F6)" : L"○ 環繞視角 ↔ 第一人稱 (F6)",
              CmdToggleFp, 0, snapshot.firstPersonEnabled, false, false, 11.5f, false, 8.f);
   y += 37.f;
   static const wchar_t* kVis[]{L"全部顯示", L"隱藏罪袋頭", L"僅陰莖顯示", L"全部隱藏"};
   DrawButton(g, sf, 18.f, y, float(w - 36), 30.f,
              L"男主身體：" + std::wstring(kVis[std::clamp(snapshot.controlledVisibility, 0, 3)]) + L" ▾",
              CmdCycleVis, 0, false, snapshot.controlledVisibility != 0, false, 11.5f, false, 8.f);
   y += 35.f;
   const float m2 = (float(w - 36) - 6.f) * 0.5f;
   DrawButton(g, sf, 18.f, y, m2, 27.f, snapshot.hypnoHideGameUi ? L"● 隱藏原版UI" : L"○ 隱藏原版UI", CmdToggleHideGameUi, 0, false, snapshot.hypnoHideGameUi, false, 10.5f, false, 6.f);
   DrawButton(g, sf, 18.f + m2 + 6.f, y, m2, 27.f, snapshot.firstPersonAutoHideHead ? L"● FP自動隱頭" : L"○ FP自動隱頭", CmdFpAutoHide, 0, false, snapshot.firstPersonAutoHideHead, false, 10.5f, false, 6.f);
   y += 32.f;
   DrawButton(g, sf, 18.f, y, m2, 27.f, snapshot.breastEnabled ? L"● 胸部物理:開" : L"○ 胸部物理:關", CmdToggleBreast, 0, false, snapshot.breastEnabled, false, 10.5f, false, 6.f);
   DrawButton(g, sf, 18.f + m2 + 6.f, y, m2, 27.f, snapshot.soundLink ? L"● 音效語音:開" : L"○ 音效語音:關", CmdToggleSound, 0, false, snapshot.soundLink, false, 10.5f, false, 6.f);
   y += 33.f;

   DrawStr(g, L"第一人稱視線目標", 18.f, y, float(w - 36), 17.f, 10.5f, kTextMuted);
   y += 19.f;
   static const wchar_t* kLook[]{L"眼睛視角", L"看女角臉", L"自由轉頭"};
   const float lw = (float(w - 36) - 8.f) / 3.f;
   for (int i = 0; i < 3; ++i) {
    DrawButton(g, sf, 18.f + i * (lw + 4.f), y, lw, 25.f, kLook[i], CmdFpLookMode, i, false, snapshot.firstPersonLookMode == i, false, 10.5f, false, 6.f);
   }
   y += 31.f;

   wchar_t b0[16]{}, b1[16]{}, b2[16]{};
   swprintf_s(b0, L"%.0f cm", snapshot.firstPersonEyeForwardCm);
   swprintf_s(b1, L"%.0f cm", snapshot.firstPersonEyeUpCm);
   swprintf_s(b2, L"%.0f°", snapshot.firstPersonFovDeg);
   DrawPhoneSlider(g, sf, 18.f, y, float(w - 36), 24.f, L"前後偏移", b0, CmdFpSlider, 0, snapshot.firstPersonEyeForwardCm, -20.f, 30.f, 1.f, kPink);
   y += 26.f;
   DrawPhoneSlider(g, sf, 18.f, y, float(w - 36), 24.f, L"上下偏移", b1, CmdFpSlider, 1, snapshot.firstPersonEyeUpCm, -20.f, 20.f, 1.f, kPink);
   y += 26.f;
   DrawPhoneSlider(g, sf, 18.f, y, float(w - 36), 24.f, L"視野 FOV", b2, CmdFpSlider, 2, snapshot.firstPersonFovDeg, 40.f, 100.f, 1.f, kCyan);
   y += 32.f;

   DrawButton(g, sf, 18.f, y, m2, 29.f, L"↺ 重設視角", CmdFpResetLook, 0, false, false, false, 11.5f, false, 7.f);
   DrawButton(g, sf, 18.f + m2 + 6.f, y, m2, 29.f, L"收起手機", CmdTogglePhone, 0, false, false, false, 11.5f, false, 7.f);
   y += 34.f;
   DrawButton(g, sf, 18.f, y, m2, 27.f, L"鎖定路人NPC", CmdNpcLock, 0, false, snapshot.npcBodyLocked, false, 10.5f, false, 6.f);
   DrawButton(g, sf, 18.f + m2 + 6.f, y, m2, 27.f, snapshot.npcBodyEnabled ? L"● 素體替換:開" : L"○ 素體替換:關", CmdNpcBodyToggle, 0, false, snapshot.npcBodyEnabled, false, 10.5f, false, 6.f);
   y += 30.f;
   DrawStr(g, snapshot.npcBodyStatus.empty() ? (snapshot.firstPersonEnabled ? L"左/右拖轉頭 · 滾輪調 FOV" : L"左拖旋轉 · 中拖平移 · 滾輪縮放") : Wide(snapshot.npcBodyStatus),
           16.f, y, float(w - 32), 18.f, 10.f, snapshot.npcBodyLocked ? kPink : kTextDim, Gdiplus::FontStyleRegular, Gdiplus::StringAlignmentCenter);
  }
  // Home gesture bar
  FillRound(g, float(w) * 0.5f - 40.f, float(h - 15), 80.f, 4.f, 2.f, C(150, 210, 190, 218));
 }

 const int sx = originX + std::max(0, clientW - w - 16);
 const int sy = originY + std::max(72, clientH - h - (raised ? 16 : 0));
 PushLayered(phoneWnd, sf, sx, sy);
 SetWindowPos(phoneWnd, HWND_TOPMOST, sx, sy, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void UpdateInteractiveStyle(bool interactive) {
 if (styleInitialized && interactive == lastInteractive) return;
 styleInitialized = true;
 lastInteractive = interactive;
 HWND list[]{topWnd, leftWnd, phoneWnd, pickerWnd};
 for (HWND h : list) {
  if (!h) continue;
  LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
  if (interactive) ex &= ~LONG_PTR(WS_EX_TRANSPARENT);
  else ex |= LONG_PTR(WS_EX_TRANSPARENT);
  // ALWAYS keep WS_EX_NOACTIVATE on spatial HUD widgets so clicking buttons NEVER steals focus from Endfield!
  // (Allows continuous WASD movement & mouse camera rotation while holding the hypnosis phone!)
  ex |= LONG_PTR(WS_EX_NOACTIVATE);
  SetWindowLongPtrW(h, GWL_EXSTYLE, ex);
  SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
 }
}

void ClosePicker() {
 pickerMode = PickerNone;
 if (pickerWnd) ShowWindow(pickerWnd, SW_HIDE);
}

void RenderPicker(int originX, int originY, int clientW, int clientH) {
 if (!pickerWnd) return;
 if (pickerMode == PickerNone || !editing.load()) {
  ShowWindow(pickerWnd, SW_HIDE);
  return;
 }
 auto& sf = surf[W_Picker];
 const bool isPos = (pickerMode == PickerPositions);
 int cols = isPos ? 2 : 3;
 int count = 0;
 if (isPos) {
  count = int(snapshot.hypnoPositions.size());
 } else {
  pickerTargets.clear();
  for (const auto& op : snapshot.operatorRoster) {
   if (!op.male && op.enabled) pickerTargets.push_back(op.id);
  }
  if (pickerTargets.empty()) pickerTargets = snapshot.targets;
  count = int(pickerTargets.size());
 }
 const int rows = std::max(1, (count + cols - 1) / cols);
 const int npcShown = isPos ? 0 : std::min(6, int(snapshot.nearbyFemaleNpcs.size()));
 const int npcRows = isPos ? 0 : (npcShown > 0 ? (npcShown + 1) / 2 : 0);
 const float npcSectionH = isPos ? 0.f : (npcShown > 0 ? (26.f + npcRows * 26.f + std::max(0, npcRows - 1) * 4.f + 8.f) : 0.f);
 const float pad = 12.f;
 const float headerH = 34.f;
 const float cellH = isPos ? 30.f : 28.f;
 const float gap = 5.f;
 const float footerH = isPos ? 28.f : 38.f;
 const int w = isPos ? 404 : 416;
 const int h = int(std::ceil(pad + headerH + 6.f + rows * cellH + std::max(0, rows - 1) * gap + npcSectionH + 10.f + footerH + pad));

 if (!sf.Ensure(w, h)) return;
 sf.Clear();
 sf.hits.clear();

 Gdiplus::Graphics g(sf.dc);
 g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
 g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

 // Dark charcoal rounded card with subtle hot-pink rim matching PhoneHud / LeftHud
 FillRoundGrad(g, 3.f, 3.f, float(w - 6), float(h - 6), 12.f,
               C(254, 30, 19, 40), C(254, 17, 11, 25), &kPinkGlow, 1.5f, true);
 FillRound(g, 12.f, 11.f, 4.f, 20.f, 2.f, kPink);

 std::wstring title = isPos
  ? (L"選擇體位  (" + std::to_wstring(count) + L")")
  : (L"召喚 / 切換女性角色  (" + std::to_wstring(count) + L")");
 DrawStr(g, title, 22.f, 9.f, float(w - 68), 26.f, 13.5f, kTextMain, Gdiplus::FontStyleBold);
 DrawButton(g, sf, float(w - 40), 10.f, 28.f, 24.f, L"×", CmdClosePicker, 0, false, false, false, 14.f, false, 6.f);

 const float gridTop = pad + headerH + 2.f;
 const float gridW = float(w) - pad * 2.f;
 const float cellW = (gridW - gap * float(cols - 1)) / float(cols);

 if (isPos) {
  for (int i = 0; i < count; ++i) {
   const auto& p = snapshot.hypnoPositions[i];
   const int col = i % cols, row = i / cols;
   const float cx = pad + col * (cellW + gap);
   const float cy = gridTop + row * (cellH + gap);
   const int idx = int(sf.hits.size());
   const bool hov = p.unlocked && sf.hover == idx;
   const Gdiplus::Color stroke = p.active ? kPink : (hov ? kPinkGlow : kBorderSoft);
   if (!p.unlocked) {
    FillRound(g, cx, cy, cellW, cellH, 6.f, C(232, 34, 24, 40), &kBorderSoft, 1.f);
    DrawStr(g, L"[鎖] " + Wide(p.name), cx + 8.f, cy, cellW - 44.f, cellH, 11.5f, kTextDim);
   } else if (p.active) {
    FillRoundGrad(g, cx, cy, cellW, cellH, 6.f, C(244, 148, 46, 106), C(244, 96, 30, 78), &stroke, 1.3f);
    DrawStr(g, L"▶ " + Wide(p.name), cx + 8.f, cy, cellW - 44.f, cellH, 11.8f, C(255, 255, 238, 248), Gdiplus::FontStyleBold);
   } else {
    FillRound(g, cx, cy, cellW, cellH, 6.f, hov ? kBgBtnHover : kBgBtn, &stroke, 1.f);
    DrawStr(g, Wide(p.name), cx + 8.f, cy, cellW - 44.f, cellH, 11.8f, kTextMain);
   }
   const wchar_t* badge = (p.attach == "mouth") ? L"口" : (p.attach == "chest") ? L"胸" : L"盆";
   const Gdiplus::Color badgeCol = (p.attach == "mouth") ? kCyan : (p.attach == "chest") ? kGold : kPink;
   FillRound(g, cx + cellW - 30.f, cy + 6.f, 22.f, cellH - 12.f, 4.f, C(210, 44, 28, 54), &badgeCol, 0.9f);
   DrawStr(g, badge, cx + cellW - 30.f, cy + 5.f, 22.f, cellH - 10.f, 10.f, badgeCol, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);
   if (p.unlocked) AddHit(sf, cx, cy, cellW, cellH, CmdPickPosition, i);
  }
  const float fy = gridTop + rows * (cellH + gap) + 4.f;
  DrawStr(g, L"無縫淡入切換 · 點擊體位立即套用（Esc 關閉）", pad, fy, gridW, footerH - 4.f, 10.5f, kTextMuted,
          Gdiplus::FontStyleRegular, Gdiplus::StringAlignmentCenter);
 } else {
  for (int i = 0; i < count; ++i) {
   const auto& id = pickerTargets[i];
   const int col = i % cols, row = i / cols;
   const float cx = pad + col * (cellW + gap);
   const float cy = gridTop + row * (cellH + gap);
   const bool act = (id == snapshot.draftTarget);
   const std::wstring lbl = EaiLanguage::Translate(Wide(CharacterNames::Name(id)));
   DrawButton(g, sf, cx, cy, cellW, cellH, act ? (L"● " + lbl) : lbl, CmdPickTarget, i, false, act, false, 11.5f, false, 6.f);
  }
  float fy = gridTop + rows * (cellH + gap) + 6.f;
  if (npcShown > 0) {
   FillRound(g, pad, fy, gridW, 1.f, 0.f, kBorderSoft);
   fy += 6.f;
   DrawStr(g, L"附近女性 NPC 名單（" + std::to_wstring(snapshot.nearbyFemaleNpcs.size()) + L"）· 已過濾男性／物件",
           pad, fy, gridW, 18.f, 10.5f, kCyan, Gdiplus::FontStyleBold);
   fy += 20.f;
   const float nw = (gridW - 6.f) * 0.5f;
   for (int ni = 0; ni < npcShown; ++ni) {
    const auto& npc = snapshot.nearbyFemaleNpcs[ni];
    const int nc = ni % 2, nr = ni / 2;
    const float nx = pad + nc * (nw + 6.f);
    const float ny = fy + nr * 30.f;
    const Gdiplus::Color nRim = npc.inReticle ? kCyan : kBorderSoft;
    FillRound(g, nx, ny, nw, 24.f, 5.f, npc.inReticle ? C(235, 30, 58, 76) : C(215, 34, 24, 42), &nRim, 1.f);
    wchar_t nbuf[96]{};
    swprintf_s(nbuf, L"%s%s (%.1fm)", npc.inReticle ? L"◎ " : L"", Wide(npc.name).c_str(), npc.distanceM);
    DrawStr(g, nbuf, nx + 7.f, ny, nw - 14.f, 24.f, 10.5f, npc.inReticle ? C(255, 210, 246, 255) : kTextMuted);
   }
   fy += npcRows * 30.f + 4.f;
  }
  DrawButton(g, sf, pad, fy, gridW, 28.f, L"移除已召喚女角", CmdRemoveSpawned, 0, false, false, false, 11.5f, false, 6.f);
 }

 int sx = pickerAnchorScreen.left;
 int sy = pickerAnchorBottom ? (pickerAnchorScreen.top - h - 6) : (pickerAnchorScreen.bottom + 6);
 if (isPos && pickerAnchorScreen.right > 0 && (originX + clientW - pickerAnchorScreen.right) >= w + 28) {
  // Open to the right of LeftHud so pleasure/phase controls remain unobstructed
  sx = pickerAnchorScreen.right + 18;
  sy = originY + clientH - h - 16;
 }
 sx = std::clamp(sx, originX + 12, std::max(originX + 12, originX + clientW - w - 12));
 sy = std::clamp(sy, originY + 68, std::max(originY + 68, originY + clientH - h - 12));
 PushLayered(pickerWnd, sf, sx, sy);
 SetWindowPos(pickerWnd, HWND_TOPMOST, sx, sy, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void RenderAim(int originX, int originY, int clientW, int clientH) {
 if (!aimWnd) return;
 const bool showAim = editing.load() && phoneOpen && phoneTab == 0 && !snapshot.hypnoInScene;
 if (!showAim) {
  ShowWindow(aimWnd, SW_HIDE);
  return;
 }
 const int w = std::clamp(clientW - 640, 340, 560);
 const int h = std::clamp(clientH - 170, 280, 480);
 auto& sf = surf[W_Aim];
 if (!sf.Ensure(w, h)) return;
 sf.Clear();
 sf.hits.clear();

 Gdiplus::Graphics g(sf.dc);
 g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
 g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

 const bool hasAim = snapshot.aimHasTarget;
 const bool targetHypno = hasAim && snapshot.aimTargetDepth >= 20.f;
 const float pulse = hasAim ? spiralPulse : 0.f;
 const Gdiplus::Color accent = hasAim
  ? (targetHypno ? C(235, 255, 118, 190) : (snapshot.aimIsNpc ? C(225, 108, 211, 255) : C(225, 232, 108, 212)))
  : C(145, 138, 124, 156);
 const Gdiplus::Color glow = hasAim
  ? C(BYTE(std::min(150.f, 54.f + pulse * 90.f)), 244, 96, 198)
  : C(42, 132, 118, 148);

 // Outer subtle viewfinder border glow
 FillRound(g, 8.f, 8.f, float(w - 16), float(h - 16), 14.f,
           C(BYTE(std::min(38.f, 8.f + pulse * 28.f)), 214, 72, 174), &glow, 1.2f);

 // Four crisp glowing camera corner brackets (┌ ┐ └ ┘)
 const float bx0 = 14.f, by0 = 14.f, bx1 = float(w - 14), by1 = float(h - 14);
 const float bl = 34.f;
 Gdiplus::Pen bp(accent, 3.0f);
 bp.SetStartCap(Gdiplus::LineCapRound);
 bp.SetEndCap(Gdiplus::LineCapRound);
 g.DrawLine(&bp, bx0, by0, bx0 + bl, by0);
 g.DrawLine(&bp, bx0, by0, bx0, by0 + bl);
 g.DrawLine(&bp, bx1, by0, bx1 - bl, by0);
 g.DrawLine(&bp, bx1, by0, bx1, by0 + bl);
 g.DrawLine(&bp, bx0, by1, bx0 + bl, by1);
 g.DrawLine(&bp, bx0, by1, bx0, by1 - bl);
 g.DrawLine(&bp, bx1, by1, bx1 - bl, by1);
 g.DrawLine(&bp, bx1, by1, bx1, by1 - bl);

 // Top-left viewfinder REC pill
 FillRound(g, 28.f, 24.f, 134.f, 22.f, 6.f, C(172, 24, 14, 34), &glow, 1.f);
 Gdiplus::SolidBrush recDot(C(255, 255, 84, 148));
 g.FillEllipse(&recDot, 36.f, 30.5f, 9.f, 9.f);
 DrawStr(g, L"HYPNO-CAM · 瞄準", 49.f, 24.f, 108.f, 22.f, 10.5f, C(240, 255, 224, 244), Gdiplus::FontStyleBold);

 // Top-right zoom / mode indicator
 FillRound(g, float(w - 118), 24.f, 90.f, 22.f, 6.f, C(172, 24, 14, 34), &glow, 1.f);
 DrawStr(g, ActiveModeName(), float(w - 114), 24.f, 82.f, 22.f, 10.5f, kPink, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);

 // Center hypnotic aiming reticle (spinning dashed arc + faint mini spiral + crosshair ticks)
 const float cx = float(w) * 0.5f;
 const float cy = float(h) * 0.48f;
 const float rr = 58.f + pulse * 18.f;
 Gdiplus::Pen ringPen(hasAim ? C(210, 244, 118, 204) : C(115, 168, 152, 184), targetHypno ? 2.2f : 1.7f);
 for (int a = 0; a < 4; ++a) {
  const float startDeg = spiralAngle * 57.29578f * (hasAim ? 0.55f : 0.25f) + float(a) * 90.f;
  g.DrawArc(&ringPen, cx - rr, cy - rr, rr * 2.f, rr * 2.f, startDeg, 58.f);
 }
 const float rInner = 34.f + pulse * 10.f;
 Gdiplus::Pen innerPen(hasAim ? C(165, 198, 128, 255) : C(85, 146, 134, 162), 1.4f);
 for (int a = 0; a < 3; ++a) {
  const float startDeg = -spiralAngle * 57.29578f * (hasAim ? 0.85f : 0.35f) + float(a) * 120.f;
  g.DrawArc(&innerPen, cx - rInner, cy - rInner, rInner * 2.f, rInner * 2.f, startDeg, 74.f);
 }
 // Subtle inner crosshair ticks around center
 Gdiplus::Pen chPen(hasAim ? C(225, 255, 198, 232) : C(125, 184, 172, 196), 1.5f);
 g.DrawLine(&chPen, cx - 18.f, cy, cx - 6.f, cy);
 g.DrawLine(&chPen, cx + 6.f, cy, cx + 18.f, cy);
 g.DrawLine(&chPen, cx, cy - 18.f, cx, cy - 6.f);
 g.DrawLine(&chPen, cx, cy + 6.f, cx, cy + 18.f);
 Gdiplus::SolidBrush cDot(hasAim ? C(245, 255, 134, 214) : C(155, 176, 160, 184));
 g.FillEllipse(&cDot, cx - 2.5f, cy - 2.5f, 5.f, 5.f);

 // Bottom-center target lock banner
 const float bw = std::min(float(w - 28), hasAim ? 396.f : 306.f);
 const float bx = (float(w) - bw) * 0.5f;
 const float by = float(h - 48);
 FillRound(g, bx, by, bw, 28.f, 8.f, C(204, 24, 14, 34), &accent, 1.1f);
 wchar_t aimBuf[160]{};
 if (hasAim) {
  if (targetHypno) {
   swprintf_s(aimBuf, L"● 已對準：%s (%.1fm) · 催眠 %.0f%%", AimTargetLabel().c_str(), snapshot.aimDistanceM, snapshot.aimTargetDepth);
  } else {
   swprintf_s(aimBuf, L"● 已對準：%s (%.1fm)（點右側漩渦催眠）", AimTargetLabel().c_str(), snapshot.aimDistanceM);
  }
 } else {
  const std::wstring miss = snapshot.aimStatus.empty() ? L"範圍內無目標 · 請將鏡頭對準角色" : Wide(snapshot.aimStatus);
  swprintf_s(aimBuf, L"○ %s", miss.c_str());
 }
 DrawStr(g, aimBuf, bx + 10.f, by, bw - 20.f, 28.f, 11.f, hasAim ? C(255, 255, 232, 248) : kTextMuted, Gdiplus::FontStyleBold, Gdiplus::StringAlignmentCenter);

 const int sx = originX + (clientW - w) / 2;
 const int sy = originY + std::max(68, (clientH - h) / 2 - 6);
 PushLayered(aimWnd, sf, sx, sy);
 SetWindowPos(aimWnd, HWND_TOPMOST, sx, sy, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void HideAll() {
 if (spiralTimerOn && phoneWnd) { KillTimer(phoneWnd, 42); spiralTimerOn = false; }
 ClosePicker();
 if (topWnd) ShowWindow(topWnd, SW_HIDE);
 if (leftWnd) ShowWindow(leftWnd, SW_HIDE);
 if (phoneWnd) ShowWindow(phoneWnd, SW_HIDE);
 if (aimWnd) ShowWindow(aimWnd, SW_HIDE);
}

void UpdateAll(HWND mainPanel, DWORD foregroundPid) {
 static std::string lastHiddenReason;
 static bool loggedVisible = false;
 auto noteHide = [&](const char* reason) {
  if (lastHiddenReason != reason) {
   lastHiddenReason = reason;
   HudLog(std::string("[HypnoHud] Hidden reason=") + reason);
  }
  HideAll();
 };
 if (!hypnoGameUi) { noteHide("hypnoGameUi_off"); return; }
 if (vrPanelOpen.load()) { noteHide("vr_open"); return; }
 if (closing) { noteHide("closing"); return; }
 if (fileDialogOpen) { noteHide("file_dialog"); return; }
 if (popupMenuOpen) { noteHide("popup_menu"); return; }
 if (!visible) { noteHide("not_visible"); return; }
 if (!owner) { noteHide("no_owner"); return; }
 if (foregroundPid != GetCurrentProcessId()) { noteHide("not_foreground_pid"); return; }
 if (IsIconic(owner)) { noteHide("owner_iconic"); return; }
 RECT client{};
 POINT origin{};
 if (!GetClientRect(owner, &client) || !ClientToScreen(owner, &origin) || client.right < 200 || client.bottom < 160) {
  noteHide("tiny_or_invalid_client");
  return;
 }
 if (!loggedVisible || !lastHiddenReason.empty()) {
  loggedVisible = true;
  lastHiddenReason.clear();
  HudLog("[HypnoHud] Visible owner=" + std::to_string(reinterpret_cast<uintptr_t>(owner)) +
         " client=" + std::to_string(client.right) + "x" + std::to_string(client.bottom) +
         " editing=" + std::to_string(editing.load()));
 }
 ShowWindow(mainPanel, SW_HIDE);
 SetWindowLongPtrW(topWnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
 SetWindowLongPtrW(leftWnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
 SetWindowLongPtrW(phoneWnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
 if (aimWnd) SetWindowLongPtrW(aimWnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
 if (pickerWnd) SetWindowLongPtrW(pickerWnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
 UpdateInteractiveStyle(editing.load());

 const bool wantSpiral = editing.load() && phoneOpen && phoneTab == 0;
 if (wantSpiral && !spiralTimerOn && phoneWnd) {
  lastSpiralTick = GetTickCount64();
  SetTimer(phoneWnd, 42, 40, nullptr);
  spiralTimerOn = true;
 } else if (!wantSpiral && spiralTimerOn && phoneWnd) {
  KillTimer(phoneWnd, 42);
  spiralTimerOn = false;
 }

 RenderAim(origin.x, origin.y, int(client.right), int(client.bottom));
 RenderTop(origin.x, origin.y, int(client.right));
 RenderLeft(origin.x, origin.y, int(client.bottom));
 RenderPhone(origin.x, origin.y, int(client.right), int(client.bottom));
 RenderPicker(origin.x, origin.y, int(client.right), int(client.bottom));
}

int WidgetFromHwnd(HWND hwnd) {
 if (hwnd == topWnd) return W_Top;
 if (hwnd == leftWnd) return W_Left;
 if (hwnd == phoneWnd) return W_Phone;
 if (hwnd == pickerWnd) return W_Picker;
 return -1;
}

int HitAt(const Surface& sf, int x, int y) {
 for (int i = int(sf.hits.size()) - 1; i >= 0; --i) {
  const auto& rc = sf.hits[i].rc;
  if (x >= rc.left && x <= rc.right && y >= rc.top && y <= rc.bottom) return i;
 }
 return -1;
}

void ApplySliderAt(int x) {
 if (!drag.active || !execute) return;
 const float t = std::clamp(float(x - drag.left) / std::max(1.f, float(drag.right - drag.left)), 0.f, 1.f);
 const float raw = drag.low + t * (drag.high - drag.low);
 const float snapped = std::clamp(std::round(raw / drag.step) * drag.step, drag.low, drag.high);
 if (drag.cmd == CmdSpeedSlider) {
  execute({Action::AnimationSpeed, 0, snapped});
  snapshot.animationSpeed = snapped;
 } else if (drag.cmd == CmdFpSlider) {
  execute({Action::FirstPersonTune, drag.param, snapped});
  if (drag.param == 0) snapshot.firstPersonEyeForwardCm = snapped;
  else if (drag.param == 1) snapshot.firstPersonEyeUpCm = snapped;
  else if (drag.param == 2) snapshot.firstPersonFovDeg = snapped;
 }
}

void TogglePicker(PickerMode mode, HWND anchor, RECT rc, bool anchorBottom) {
 if (pickerMode == mode) {
  ClosePicker();
  return;
 }
 POINT p0{rc.left, rc.top}, p1{rc.right, rc.bottom};
 ClientToScreen(anchor, &p0);
 ClientToScreen(anchor, &p1);
 pickerAnchorScreen = {p0.x, p0.y, p1.x, p1.y};
 pickerAnchorBottom = anchorBottom;
 pickerMode = mode;
 surf[W_Picker].hover = -1;
 surf[W_Picker].pressed = -1;
 RECT client{};
 POINT origin{};
 if (owner && GetClientRect(owner, &client) && ClientToScreen(owner, &origin)) {
  RenderPicker(origin.x, origin.y, int(client.right), int(client.bottom));
 }
}

void OpenTargetMenu(HWND anchor, RECT rc, bool anchorBottom = false) {
 TogglePicker(PickerTargets, anchor, rc, anchorBottom);
}

void OpenPositionMenu(HWND anchor, RECT rc) {
 TogglePicker(PickerPositions, anchor, rc, true);
}

void DispatchHit(HWND hwnd, const Hit& hit) {
 if (!execute && hit.cmd != CmdTogglePhone && hit.cmd != CmdPhoneTab &&
     hit.cmd != CmdToggleTouchMenu && hit.cmd != CmdOpenAdvanced && hit.cmd != CmdCollapse &&
     hit.cmd != CmdClosePicker) {
  return;
 }
 switch (hit.cmd) {
  case CmdTargetMenu: OpenTargetMenu(hwnd, hit.rc, false); break;
  case CmdSpawnFemaleMenu: OpenTargetMenu(hwnd, hit.rc, true); break;
  case CmdClosePicker: ClosePicker(); break;
  case CmdPickPosition:
   if (hit.param >= 0 && hit.param < int(snapshot.hypnoPositions.size())) {
    const auto& p = snapshot.hypnoPositions[hit.param];
    if (p.unlocked) {
     ClosePicker();
     execute({Action::HypnoPlayPosition, 0, 0, p.key});
    }
   }
   break;
  case CmdPickTarget:
   if (hit.param >= 0 && hit.param < int(pickerTargets.size())) {
    const auto id = pickerTargets[hit.param];
    ClosePicker();
    execute({Action::HypnoSpawnFemale, 0, 0, id});
   }
   break;
  case CmdToggleFollow: execute({Action::HypnoFollowToggle}); break;
  case CmdRemoveSpawned: ClosePicker(); execute({Action::RemoveSpawnedCharacter}); break;
  case CmdNpcLock: execute({Action::NpcLock}); break;
  case CmdNpcBodyToggle: execute({Action::NpcBodyToggle}); break;
  case CmdNpcSkinCycle: execute({Action::NpcSkinCycle}); break;
  case CmdLanguageMenu: ChooseLanguage(hwnd); break;
  case CmdToggleFp: execute({Action::FirstPersonToggle}); break;
  case CmdToggleHead: execute({Action::ControlledVisibility, -1}); break;
  case CmdCycleVis: execute({Action::ControlledVisibility, (snapshot.controlledVisibility + 1) % 4}); break;
  case CmdCommand: execute({Action::HypnoAction, 3, float(snapshot.hypnoWeakPoint)}); break;
  case CmdEjaculate: execute({Action::LiquidTest}); break;
  case CmdClothRestoreLast:
   if (snapshot.hypnoLockedIsNpc) execute({Action::NpcStripRestore});
   else execute({Action::ClothPullRestoreLast});
   break;
  case CmdToggleBreast: execute({Action::BreastEnabled}); break;
  case CmdToggleSound: execute({Action::SoundLink}); break;
  case CmdTogglePhone: phoneOpen = (hit.param != 0) ? (hit.param > 0) : !phoneOpen; break;
  case CmdPhoneTab: phoneTab = std::clamp(hit.param, 0, 1); break;
  case CmdOpenAdvanced: {
   hypnoGameUi = false;
   scroll = 0;
   HideAll();
   HWND mainP = panel.load();
   if (mainP) {
    SetWindowLongPtrW(mainP, GWL_EXSTYLE, GetWindowLongPtrW(mainP, GWL_EXSTYLE) & ~LONG_PTR(WS_EX_NOACTIVATE));
    ShowWindow(mainP, SW_SHOW);
    SetForegroundWindow(mainP);
    SetFocus(mainP);
    Tick(mainP);
   }
   return;
  }
  case CmdCollapse: {
   HWND mainP = panel.load();
   if (mainP) SetExpanded(mainP, false);
   return;
  }
  case CmdToggleFreeUnlock: execute({Action::HypnoConfig, 2}); break;
  case CmdCycleArchetype: execute({Action::HypnoConfig, 0}); break;
  case CmdSetWeakPoint: execute({Action::HypnoConfig, 1}); break;
  case CmdHypnoMode: execute({Action::HypnoMode, hit.param}); break;
  case CmdCastHypno:
   if (snapshot.aimHasTarget) spiralPulse = 1.f;
   execute({Action::HypnoAction, 0, float(snapshot.hypnoWeakPoint)});
   break;
  case CmdSnapRelease:
   touchMenuOpen = false;
   execute({Action::HypnoAction, 5, 0.f});
   break;
  case CmdStartH:
   touchMenuOpen = false;
   execute({Action::HypnoPlayPosition, 0, 0, snapshot.hypnoActivePosition.empty() ? std::string("seijoui") : snapshot.hypnoActivePosition});
   break;
  case CmdToggleTouchMenu: touchMenuOpen = !touchMenuOpen; break;
  case CmdTouchPart: execute({Action::HypnoAction, 2, float(hit.param)}); break;
  case CmdWhisper: execute({Action::HypnoAction, 1, 4.f}); break;
  case CmdClothToggleOrRestore:
   if (snapshot.hypnoLockedIsNpc) {
    if (snapshot.npcStripStage >= 2) execute({Action::NpcStripRestoreAll});
    else execute({Action::NpcStripStep});
   } else if (snapshot.clothPullStrippedCount > 0) execute({Action::ClothPullRestoreAll});
   else execute({Action::ClothPullToggle});
   break;
  case CmdPositionMenu: OpenPositionMenu(hwnd, hit.rc); break;
  case CmdPhase: execute({Action::HypnoPhase, hit.param}); break;
  case CmdAdvancePhase: {
   static const char* kSeq[]{"Standby", "Insert", "Weak", "Strong", "Finish", "After"};
   int cur = 0;
   for (int i = 0; i < 6; ++i) if (snapshot.hypnoActivePhase == kSeq[i]) cur = i;
   const int next = (cur + 1) % 6;
   execute({Action::HypnoPhase, next});
   break;
  }
  case CmdStopH:
   touchMenuOpen = false;
   execute({Action::HypnoStop});
   break;
  case CmdFpLookMode: execute({Action::FirstPersonLookMode, hit.param}); break;
  case CmdFpAutoHide: execute({Action::FirstPersonTune, 3}); break;
  case CmdToggleHideGameUi: execute({Action::HypnoHideGameUi}); break;
  case CmdFpResetLook: execute({Action::FirstPersonResetLook}); break;
  default: break;
 }
 HWND mainP = panel.load();
 if (mainP) Tick(mainP);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
 const int wid = WidgetFromHwnd(hwnd);
 const int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
 switch (msg) {
  case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
  case WM_KEYDOWN:
   if (w == VK_ESCAPE && editing.load()) {
    if (pickerMode != PickerNone) {
     ClosePicker();
    } else {
     HWND mainP = panel.load();
     if (mainP) { SetExpanded(mainP, false); Tick(mainP); }
    }
   }
   return 0;
  case WM_TIMER:
   if (w == 42 && wid == W_Phone && editing.load() && phoneOpen && phoneTab == 0 && owner) {
    const auto now = GetTickCount64();
    const float dt = std::min(0.1f, float(now - lastSpiralTick) * 0.001f);
    lastSpiralTick = now;
    spiralAngle += dt * (snapshot.hypnoDepth >= 20.f ? 2.6f : 1.35f);
    spiralPulse = std::max(0.f, spiralPulse - dt * 2.4f);
    RECT client{};
    POINT origin{};
    if (GetClientRect(owner, &client) && ClientToScreen(owner, &origin)) {
     RenderAim(origin.x, origin.y, int(client.right), int(client.bottom));
     RenderPhone(origin.x, origin.y, int(client.right), int(client.bottom));
    }
   }
   return 0;
  case WM_MOUSEMOVE:
   if (wid >= 0 && wid != W_Aim && editing.load()) {
    if (drag.active && drag.widget == wid) {
     ApplySliderAt(x);
     RECT client{};
     POINT origin{};
     if (GetClientRect(owner, &client) && ClientToScreen(owner, &origin)) {
      if (wid == W_Left) RenderLeft(origin.x, origin.y, int(client.bottom));
      else if (wid == W_Phone) RenderPhone(origin.x, origin.y, int(client.right), int(client.bottom));
     }
    } else {
     auto& sf = surf[wid];
     const int nh = HitAt(sf, x, y);
     if (nh != sf.hover) {
      sf.hover = nh;
      TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
      TrackMouseEvent(&tme);
      RECT client{};
      POINT origin{};
      if (GetClientRect(owner, &client) && ClientToScreen(owner, &origin)) {
       if (wid == W_Top) RenderTop(origin.x, origin.y, int(client.right));
       else if (wid == W_Left) RenderLeft(origin.x, origin.y, int(client.bottom));
       else if (wid == W_Phone) RenderPhone(origin.x, origin.y, int(client.right), int(client.bottom));
       else if (wid == W_Picker) RenderPicker(origin.x, origin.y, int(client.right), int(client.bottom));
      }
     }
    }
   }
   return 0;
  case WM_MOUSELEAVE:
   if (wid >= 0 && wid != W_Aim && surf[wid].hover != -1) {
    surf[wid].hover = -1;
    RECT client{};
    POINT origin{};
    if (owner && GetClientRect(owner, &client) && ClientToScreen(owner, &origin)) {
     if (wid == W_Top) RenderTop(origin.x, origin.y, int(client.right));
     else if (wid == W_Left) RenderLeft(origin.x, origin.y, int(client.bottom));
     else if (wid == W_Phone) RenderPhone(origin.x, origin.y, int(client.right), int(client.bottom));
     else if (wid == W_Picker) RenderPicker(origin.x, origin.y, int(client.right), int(client.bottom));
    }
   }
   return 0;
  case WM_LBUTTONDOWN:
   if (wid >= 0 && wid != W_Aim && editing.load()) {
    mouseCaptured = true;
    auto& sf = surf[wid];
    const int hi = HitAt(sf, x, y);
    sf.pressed = hi;
    if (hi >= 0 && sf.hits[hi].kind == HitSlider) {
     const auto& hit = sf.hits[hi];
     drag = {true, wid, hi, hit.cmd, hit.param, hit.low, hit.high, hit.step, hit.rc.left + 6, hit.rc.right - 6};
     ApplySliderAt(x);
    }
    SetCapture(hwnd);
   }
   return 0;
  case WM_LBUTTONUP:
   if (wid >= 0 && wid != W_Aim) {
    const bool wasFpDrag = drag.active && drag.cmd == CmdFpSlider;
    drag.active = false;
    mouseCaptured = false;
    ReleaseCapture();
    if (wasFpDrag && execute) execute({Action::SaveSound});
    auto& sf = surf[wid];
    const int hi = HitAt(sf, x, y);
    const int pr = sf.pressed;
    sf.pressed = -1;
    if (hi >= 0 && hi == pr && sf.hits[hi].kind != HitSlider) {
     DispatchHit(hwnd, sf.hits[hi]);
    } else if (wasFpDrag) {
     HWND mainP = panel.load();
     if (mainP) Tick(mainP);
    }
   }
   return 0;
  case WM_CAPTURECHANGED:
   drag.active = false;
   mouseCaptured = false;
   return 0;
  case WM_ERASEBKGND:
   return 1;
 }
 return DefWindowProcW(hwnd, msg, w, l);
}

void Init() {
 Gdiplus::Status gdiStatus = Gdiplus::Ok;
 if (!gdiToken) {
  Gdiplus::GdiplusStartupInput input;
  gdiStatus = Gdiplus::GdiplusStartup(&gdiToken, &input, nullptr);
 }
 if (!classRegistered) {
  WNDCLASSEXW cls{sizeof(cls)};
  cls.hInstance = instance;
  cls.lpfnWndProc = Proc;
  cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  cls.lpszClassName = kClassName;
  RegisterClassExW(&cls);
  classRegistered = true;
 }
 const DWORD ex = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
 if (!topWnd) topWnd = CreateWindowExW(ex, kClassName, L"HypnoTopHud", WS_POPUP, 0, 0, 640, 64, nullptr, nullptr, instance, nullptr);
 if (!leftWnd) leftWnd = CreateWindowExW(ex, kClassName, L"HypnoLeftHud", WS_POPUP, 0, 0, 324, 128, nullptr, nullptr, instance, nullptr);
 if (!phoneWnd) phoneWnd = CreateWindowExW(ex, kClassName, L"HypnoPhoneHud", WS_POPUP, 0, 0, 228, 78, nullptr, nullptr, instance, nullptr);
 if (!aimWnd) aimWnd = CreateWindowExW(ex, kClassName, L"HypnoAimHud", WS_POPUP, 0, 0, 480, 380, nullptr, nullptr, instance, nullptr);
 if (!pickerWnd) pickerWnd = CreateWindowExW(ex, kClassName, L"HypnoPickerHud", WS_POPUP, 0, 0, 416, 400, nullptr, nullptr, instance, nullptr);
 HudLog("[HypnoHud] Init gdi=" + std::to_string(int(gdiStatus)) +
        " top=" + std::to_string(reinterpret_cast<uintptr_t>(topWnd)) +
        " left=" + std::to_string(reinterpret_cast<uintptr_t>(leftWnd)) +
        " phone=" + std::to_string(reinterpret_cast<uintptr_t>(phoneWnd)) +
        " picker=" + std::to_string(reinterpret_cast<uintptr_t>(pickerWnd)) +
        " err=" + std::to_string(GetLastError()));
}

void Shutdown() {
 if (spiralTimerOn && phoneWnd) { KillTimer(phoneWnd, 42); spiralTimerOn = false; }
 if (topWnd) { DestroyWindow(topWnd); topWnd = nullptr; }
 if (leftWnd) { DestroyWindow(leftWnd); leftWnd = nullptr; }
 if (phoneWnd) { DestroyWindow(phoneWnd); phoneWnd = nullptr; }
 if (aimWnd) { DestroyWindow(aimWnd); aimWnd = nullptr; }
 if (pickerWnd) { DestroyWindow(pickerWnd); pickerWnd = nullptr; }
 for (auto& sf : surf) sf.Free();
 if (classRegistered) { UnregisterClassW(kClassName, instance); classRegistered = false; }
 if (gdiToken) { Gdiplus::GdiplusShutdown(gdiToken); gdiToken = 0; }
}

bool MouseOverAny() {
 if (!editing.load()) return false;
 POINT cursor{};
 if (!GetCursorPos(&cursor)) return false;
 HWND list[]{topWnd, leftWnd, phoneWnd, pickerWnd};
 for (HWND h : list) {
  if (!h || !IsWindowVisible(h)) continue;
  RECT rc{};
  if (GetWindowRect(h, &rc) && PtInRect(&rc, cursor)) return true;
 }
 return false;
}

} // namespace HypnoHud
