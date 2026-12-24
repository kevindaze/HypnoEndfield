#pragma once
// HypnoEndfield Phase 1 - Hypnosis Interaction State Machine
// Pure header-only C++20 module designed to drive EAI (EndfieldAnimationImporter)
// WITHOUT modifying git-release source files.
//
// Maps HypnoWorker 1.4 hypnosis depth/archetype/weak-point mechanics directly onto:
//   - EAI AhegaoExpression::Settings fields (gazeMode, pupilShrink, gazeHold, mouthMode, blushMode, blushIndex, climaxPreset, presetStage)
//   - EAI PairedAnimations phases (Standby, Insert, Weak, Strong, Finish, After)
//   - EAI MouthContact::Attachment targets (off, mouth, pelvis, chest)
//   - Visual overlay hints (vignette, spiralAlpha, pulseHz)

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

namespace HypnoEndfield {

enum class Stage : int {
    Awake = 0,         // 清醒 (0..19.99)
    Wary = 1,          // 警戒／動搖 (20..39.99)
    Induction = 2,     // 導入／恍惚 (40..59.99)
    ShallowTrance = 3, // 淺催眠 (60..79.99)
    DeepTrance = 4,    // 深催眠 (80..94.99)
    Obedient = 5       // 順從／完全支配 (95..100)
};

enum class HypnoMode : int {
    CommonSense = 0,   // 常識改變
    Sleep = 1,         // 睡眠
    Lover = 2,         // 戀人
    Nympho = 3,        // 癡女化
    TimeStop = 4,      // 時間停止
    MemoryErase = 5,   // 記憶消除
    IgnoreSense = 6,   // 認識阻害
    Xray = 7           // 透視
};

enum class Archetype : int {
    DownerGal = 0,     // ダウナーギャル (low initial resistance, steady trance gain)
    TeasingDevil = 1,  // あざとい性悪女子 (medium resistance, higher weak-point bonus)
    CoolOffice = 2,    // 事務的クール (high initial resistance, slow decay once broken)
    Cheeky = 3         // なまいき (high wary jump, huge obedient contrast)
};

enum class WeakPoint : int {
    Nape = 0,          // うなじ
    Thigh = 1,         // 太もも
    Hip = 2,           // お尻
    Chest = 3,         // 胸
    Ear = 4            // 耳
};

enum class Action : int {
    FocusApp = 0,      // 手機／催眠導入暗示
    Whisper = 1,       // 低聲耳語誘導
    Massage = 2,       // 按摩放鬆（可傳入觸碰部位）
    Command = 3,       // 服從指令測試
    Intimate = 4,      // 體位互動推進
    SnapRelease = 5    // 響指喚醒／重置
};

struct EaiExpressionDirective {
    int gazeMode = 0;      // Matches AhegaoExpression::GazeMode (0=Normal, 1=RollUp, 3=Ahegao, 4=Dazed)
    bool pupilShrink = false;
    bool gazeHold = false;
    int mouthMode = 0;     // 0=Off, 1=Breathing, 2=Climax
    int blushMode = 0;     // 0=Off, 1=Light, 2=Deep
    int blushIndex = 0;    // 0=Blush, 1=Disgust, 3=Shy
    int climaxPreset = 0;  // 0=None, 1=Reluctant, 2=Playful, 3=DazedEcstasy
    int presetStage = 1;   // 1..3
};

struct VisualOverlayDirective {
    float vignette = 0.0f;
    float spiralAlpha = 0.0f;
    float pulseHz = 0.0f;
};

struct PositionSpec {
    std::string_view key;
    std::string_view zhName;
    Stage requiredStage;
    std::string_view attachTarget; // "pelvis", "mouth", "chest"
};

inline constexpr std::array<PositionSpec, 21> kPositions{{
    {"fella",        "口交",             Stage::Induction,     "mouth"},
    {"paizuri",      "乳交",             Stage::Induction,     "chest"},
    {"sumata",       "素股",             Stage::Induction,     "pelvis"},
    {"maesumata",    "站立素股（前）",   Stage::Induction,     "pelvis"},
    {"ushirosumata", "站立素股（後）",   Stage::Induction,     "pelvis"},
    {"seijoui",      "正常位",           Stage::ShallowTrance, "pelvis"},
    {"tukue_grip",   "站立後背（桌）",   Stage::ShallowTrance, "pelvis"},
    {"kabe_grip",    "站立後背（牆）",   Stage::ShallowTrance, "pelvis"},
    {"neback_grip",  "趴臥後背",         Stage::ShallowTrance, "pelvis"},
    {"seijoui2",     "正常位 2",         Stage::DeepTrance,    "pelvis"},
    {"kijoui",       "M字騎乘位",        Stage::DeepTrance,    "pelvis"},
    {"taimen",       "對面坐位",         Stage::DeepTrance,    "pelvis"},
    {"neback2_grip", "趴臥後背 2",       Stage::DeepTrance,    "pelvis"},
    {"matsuba",      "松葉崩",           Stage::DeepTrance,    "pelvis"},
    {"haimensokui",  "背面側位",         Stage::DeepTrance,    "pelvis"},
    {"guriguri",     "騎乘位（磨蹭）",   Stage::Obedient,      "pelvis"},
    {"irruma",       "深喉口交",         Stage::Obedient,      "mouth"},
    {"ekiben",       "背面火車便當",     Stage::Obedient,      "pelvis"},
    {"tachimatsuba", "站立松葉崩",       Stage::Obedient,      "pelvis"},
    {"tachikanae",   "站立鼎",           Stage::Obedient,      "pelvis"},
    {"ijibalance",   "I字平衡",          Stage::Obedient,      "pelvis"},
}};

inline constexpr Stage StageFromDepth(float depth) noexcept {
    if (depth >= 95.0f) return Stage::Obedient;
    if (depth >= 80.0f) return Stage::DeepTrance;
    if (depth >= 60.0f) return Stage::ShallowTrance;
    if (depth >= 40.0f) return Stage::Induction;
    if (depth >= 20.0f) return Stage::Wary;
    return Stage::Awake;
}

inline constexpr std::string_view StageNameZh(Stage s) noexcept {
    switch (s) {
        case Stage::Awake:         return "清醒";
        case Stage::Wary:          return "警戒／動搖";
        case Stage::Induction:     return "導入／恍惚";
        case Stage::ShallowTrance: return "淺催眠";
        case Stage::DeepTrance:    return "深催眠";
        case Stage::Obedient:      return "順從／完全支配";
    }
    return "清醒";
}

inline constexpr std::string_view ModeNameZh(HypnoMode m) noexcept {
    switch (m) {
        case HypnoMode::CommonSense: return "常識改變";
        case HypnoMode::Sleep:       return "睡眠";
        case HypnoMode::Lover:       return "戀人";
        case HypnoMode::Nympho:      return "癡女化";
        case HypnoMode::TimeStop:    return "時間停止";
        case HypnoMode::MemoryErase: return "記憶消除";
        case HypnoMode::IgnoreSense: return "認識阻害";
        case HypnoMode::Xray:        return "透視";
    }
    return "常識改變";
}

inline constexpr float ArchetypeGainMult(Archetype a) noexcept {
    switch (a) {
        case Archetype::DownerGal:    return 1.15f;
        case Archetype::TeasingDevil: return 1.00f;
        case Archetype::CoolOffice:   return 0.80f;
        case Archetype::Cheeky:       return 0.90f;
    }
    return 1.0f;
}

inline constexpr float ArchetypeDecayPerSec(Archetype a) noexcept {
    switch (a) {
        case Archetype::DownerGal:    return 0.45f;
        case Archetype::TeasingDevil: return 0.65f;
        case Archetype::CoolOffice:   return 0.35f; // slow decay once entranced
        case Archetype::Cheeky:       return 0.75f;
    }
    return 0.5f;
}

inline constexpr EaiExpressionDirective ExpressionForStage(Stage s) noexcept {
    switch (s) {
        case Stage::Awake:         return {0, false, false, 0, 0, 0, 0, 1};
        case Stage::Wary:          return {0, false, false, 0, 1, 1, 1, 1};
        case Stage::Induction:     return {4, true,  true,  1, 1, 3, 3, 1};
        case Stage::ShallowTrance: return {4, true,  true,  1, 2, 3, 3, 2};
        case Stage::DeepTrance:    return {1, true,  true,  2, 2, 3, 3, 2};
        case Stage::Obedient:      return {3, true,  false, 2, 2, 3, 3, 3};
    }
    return {};
}

inline constexpr EaiExpressionDirective ExpressionForStageAndMode(Stage s, HypnoMode m) noexcept {
    auto d = ExpressionForStage(s);
    if (s == Stage::Awake) return d;
    switch (m) {
        case HypnoMode::CommonSense:
            return d;
        case HypnoMode::Sleep:
            d.gazeMode = 4;
            d.gazeHold = true;
            d.mouthMode = (static_cast<int>(s) >= static_cast<int>(Stage::ShallowTrance)) ? 1 : 0;
            d.blushMode = (static_cast<int>(s) >= static_cast<int>(Stage::Induction)) ? 1 : 0;
            d.blushIndex = 3;
            return d;
        case HypnoMode::Lover:
            d.gazeMode = (static_cast<int>(s) >= static_cast<int>(Stage::DeepTrance)) ? 4 : 0;
            d.pupilShrink = false;
            d.gazeHold = false;
            d.blushMode = 2;
            d.blushIndex = 3;
            d.climaxPreset = (static_cast<int>(s) >= static_cast<int>(Stage::Induction)) ? 2 : 1;
            return d;
        case HypnoMode::Nympho:
            d.gazeMode = (static_cast<int>(s) >= static_cast<int>(Stage::ShallowTrance)) ? 3 : 4;
            d.pupilShrink = true;
            d.mouthMode = (static_cast<int>(s) >= static_cast<int>(Stage::Induction)) ? 2 : 1;
            d.blushMode = 2;
            d.blushIndex = 0;
            d.climaxPreset = 3;
            return d;
        case HypnoMode::TimeStop:
            d.gazeHold = true;
            d.pupilShrink = true;
            return d;
        case HypnoMode::MemoryErase:
            d.gazeMode = 4;
            d.pupilShrink = true;
            d.blushMode = 0;
            return d;
        case HypnoMode::IgnoreSense:
            d.gazeMode = 4;
            d.gazeHold = true;
            d.mouthMode = 0;
            d.blushMode = 1;
            d.blushIndex = 3;
            return d;
        case HypnoMode::Xray:
            return d;
    }
    return d;
}

inline constexpr VisualOverlayDirective OverlayForStage(Stage s) noexcept {
    switch (s) {
        case Stage::Awake:         return {0.00f, 0.00f, 0.00f};
        case Stage::Wary:          return {0.15f, 0.12f, 0.50f};
        case Stage::Induction:     return {0.30f, 0.25f, 0.80f};
        case Stage::ShallowTrance: return {0.42f, 0.35f, 1.00f};
        case Stage::DeepTrance:    return {0.55f, 0.48f, 1.25f};
        case Stage::Obedient:      return {0.65f, 0.60f, 1.60f};
    }
    return {};
}

inline constexpr std::string_view RecommendedPhase(Stage s) noexcept {
    switch (s) {
        case Stage::Awake:         return "Standby";
        case Stage::Wary:          return "Standby";
        case Stage::Induction:     return "Insert";
        case Stage::ShallowTrance: return "Weak";
        case Stage::DeepTrance:    return "Strong";
        case Stage::Obedient:      return "Finish";
    }
    return "Standby";
}

struct SessionState {
    Archetype archetype = Archetype::DownerGal;
    WeakPoint weakPoint = WeakPoint::Nape;
    HypnoMode activeMode = HypnoMode::CommonSense;
    float depth = 0.0f;          // 0..100 hypnosis depth
    float resistance = 100.0f;   // 100..0 mental resistance
    float arousal = 0.0f;        // 0..100 pleasure / arousal
    float development = 0.0f;    // 0..100 cumulative sensitivity growth
    bool trappedInTrance = false;

    Stage CurrentStage() const noexcept { return StageFromDepth(depth); }

    bool IsPositionUnlocked(std::string_view key) const noexcept {
        const Stage st = CurrentStage();
        for (const auto& p : kPositions) {
            if (p.key == key) {
                return static_cast<int>(st) >= static_cast<int>(p.requiredStage);
            }
        }
        return false;
    }

    int UnlockedPositionCount() const noexcept {
        const int st = static_cast<int>(CurrentStage());
        int cnt = 0;
        for (const auto& p : kPositions) {
            if (st >= static_cast<int>(p.requiredStage)) ++cnt;
        }
        return cnt;
    }

    std::string_view ActiveVoiceCue() const noexcept {
        switch (CurrentStage()) {
            case Stage::Awake:         return "re_reply_01";
            case Stage::Wary:          return "re_wary_01";
            case Stage::Induction:     return "re_trance_01";
            case Stage::ShallowTrance: return "re_ok_01";
            case Stage::DeepTrance:    return "re_lover_01";
            case Stage::Obedient:      return "re_chijo_01";
        }
        return "re_reply_01";
    }

    void ApplyAction(Action action, WeakPoint touchedPart = WeakPoint::Nape, float intensity = 1.0f) noexcept {
        if (!std::isfinite(intensity) || intensity < 0.0f) intensity = 0.0f;
        intensity = std::clamp(intensity, 0.0f, 3.0f);
        if (action == Action::SnapRelease) {
            depth = 0.0f;
            resistance = 100.0f;
            arousal = std::max(0.0f, arousal - 50.0f);
            trappedInTrance = false;
            return;
        }
        const float archMult = ArchetypeGainMult(archetype);
        const float devMult = 1.0f + development * 0.01f;
        float dGain = 0.0f;
        float rDrop = 0.0f;
        float aGain = 0.0f;

        switch (action) {
            case Action::FocusApp:
                dGain = 14.0f;
                rDrop = 16.0f;
                aGain = 3.0f;
                break;
            case Action::Whisper:
                dGain = (touchedPart == WeakPoint::Ear) ? 16.0f : 10.0f;
                rDrop = 10.0f;
                aGain = 5.0f;
                break;
            case Action::Massage: {
                const bool hitWeak = (touchedPart == weakPoint);
                const float weakMult = hitWeak ? ((archetype == Archetype::TeasingDevil) ? 1.85f : 1.55f) : 1.0f;
                dGain = 9.0f * weakMult;
                rDrop = 8.0f * weakMult;
                aGain = 12.0f * weakMult;
                development = std::min(100.0f, development + (hitWeak ? 4.5f : 2.0f) * intensity);
                break;
            }
            case Action::Command:
                if (depth >= 40.0f) {
                    dGain = 12.0f;
                    rDrop = 14.0f;
                    aGain = 6.0f;
                } else {
                    // Command while still Awake/Wary causes pushback
                    dGain = -4.0f;
                    rDrop = -6.0f;
                }
                break;
            case Action::Intimate:
                if (depth >= 40.0f) {
                    dGain = 6.5f;
                    rDrop = 8.0f;
                    aGain = 18.0f;
                    development = std::min(100.0f, development + 3.0f * intensity);
                } else {
                    dGain = -8.0f;
                    rDrop = -10.0f;
                }
                break;
            case Action::SnapRelease:
                break;
        }

        const float scale = intensity * ((dGain >= 0.0f) ? (archMult * devMult) : 1.0f);
        depth = std::clamp(depth + dGain * scale, 0.0f, 100.0f);
        resistance = std::clamp(resistance - rDrop * scale, 0.0f, 100.0f);
        arousal = std::clamp(arousal + aGain * intensity * devMult, 0.0f, 100.0f);
        if (depth >= 60.0f) trappedInTrance = true;
    }

    void Tick(float dt) noexcept {
        if (!std::isfinite(dt) || dt <= 0.0f) return;
        dt = std::min(dt, 0.2f);
        // Once in Obedient (>=95), TimeStop, or IgnoreSense mode (>=40), hypnosis locks until SnapRelease
        if (depth >= 95.0f || ((activeMode == HypnoMode::TimeStop || activeMode == HypnoMode::IgnoreSense) && depth >= 40.0f)) return;
        const float decay = ArchetypeDecayPerSec(archetype) * (trappedInTrance ? 0.5f : 1.0f);
        depth = std::max(0.0f, depth - decay * dt);
        arousal = std::max(0.0f, arousal - 1.2f * dt);
        if (depth < 25.0f) trappedInTrance = false;
    }
};

} // namespace HypnoEndfield
