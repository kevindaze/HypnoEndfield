#include "hypnosis_engine.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace HypnoEndfield;

    // 1. Verify initial Awake state
    SessionState s;
    s.archetype = Archetype::DownerGal;
    s.weakPoint = WeakPoint::Nape;
    assert(s.CurrentStage() == Stage::Awake);
    assert(s.UnlockedPositionCount() == 0);
    assert(!s.IsPositionUnlocked("seijoui"));

    // 2. Command before Induction pushes back
    s.ApplyAction(Action::Command);
    assert(s.depth == 0.0f);

    // 3. FocusApp drives Awake -> Wary -> Induction
    s.ApplyAction(Action::FocusApp, WeakPoint::Nape, 1.5f);
    assert(s.CurrentStage() == Stage::Wary);
    s.ApplyAction(Action::FocusApp, WeakPoint::Nape, 1.5f);
    assert(static_cast<int>(s.CurrentStage()) >= static_cast<int>(Stage::Induction));
    assert(s.IsPositionUnlocked("fella"));
    assert(s.IsPositionUnlocked("paizuri"));
    assert(!s.IsPositionUnlocked("ekiben"));

    // 4. Weak-point massage bonus > non-weak-point
    SessionState a, b;
    a.archetype = b.archetype = Archetype::TeasingDevil;
    a.weakPoint = b.weakPoint = WeakPoint::Thigh;
    a.ApplyAction(Action::Massage, WeakPoint::Thigh, 1.0f);
    b.ApplyAction(Action::Massage, WeakPoint::Hip, 1.0f);
    assert(a.depth > b.depth);
    assert(a.arousal > b.arousal);

    // 5. Advance to DeepTrance & Obedient and verify EAI expression directives
    while (s.depth < 82.0f) s.ApplyAction(Action::FocusApp, WeakPoint::Nape, 0.5f);
    assert(s.CurrentStage() == Stage::DeepTrance);
    auto deepExpr = ExpressionForStage(s.CurrentStage());
    assert(deepExpr.gazeMode == 1 && deepExpr.pupilShrink && deepExpr.blushIndex == 3);
    assert(s.IsPositionUnlocked("kijoui"));
    assert(s.IsPositionUnlocked("seijoui2"));

    while (s.depth < 96.0f) s.ApplyAction(Action::Intimate, WeakPoint::Nape, 1.5f);
    assert(s.CurrentStage() == Stage::Obedient);
    assert(s.UnlockedPositionCount() == static_cast<int>(kPositions.size()));
    assert(RecommendedPhase(s.CurrentStage()) == "Finish");
    auto obExpr = ExpressionForStage(s.CurrentStage());
    assert(obExpr.gazeMode == 3 && obExpr.climaxPreset == 3 && obExpr.presetStage == 3);

    // 6. Locked in Obedient under Tick
    const float lockedDepth = s.depth;
    for (int i = 0; i < 60; ++i) s.Tick(0.1f);
    assert(std::abs(s.depth - lockedDepth) < 1e-4f);

    // 7. SnapRelease resets cleanly
    s.ApplyAction(Action::SnapRelease);
    assert(s.CurrentStage() == Stage::Awake);
    assert(s.depth == 0.0f);
    assert(s.UnlockedPositionCount() == 0);

    // 8. Verify overlay monotonicity
    for (int i = 0; i < 5; ++i) {
        auto o0 = OverlayForStage(static_cast<Stage>(i));
        auto o1 = OverlayForStage(static_cast<Stage>(i + 1));
        assert(o1.vignette > o0.vignette);
        assert(o1.spiralAlpha > o0.spiralAlpha);
    }

    std::cout << "[PASS] HypnoEndfield hypnosis_engine_tests: all 8 assertions passed ("
              << kPositions.size() << " positions mapped)." << std::endl;
    return 0;
}
