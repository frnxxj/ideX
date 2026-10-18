#pragma once

#include "ideX/core/Base.h"

namespace ideX {

// ---------------------------------------------------------------------------
// Easing: maps normalized time 0..1 to progress (usually 0..1, may overshoot).
//
// A small value type (no allocations, trivially copyable), so it can be stored
// in transitions, themes and tweens freely:
//
//     Easing e = Easing::OutCubic();
//     float p = e(0.5f);
//     Easing css = Easing::Bezier(0.25f, 0.1f, 0.25f, 1.0f);
//     Easing steps = Easing::Steps(4);
// ---------------------------------------------------------------------------
struct Easing {
    enum class Type : u8 {
        Linear, Sine, Quad, Cubic, Quart, Quint, Expo, Circ, Back, Elastic, Bounce,
        Bezier,  // cubic-bezier(a, b, c, d)
        Steps,   // a = step count, b = StepPosition
        Custom,  // fn
    };
    enum class Mode : u8 { In, Out, InOut };
    // CSS steps() jump positions.
    enum class StepPosition : u8 { End, Start, None, Both };

    Type type = Type::Linear;
    Mode mode = Mode::In;
    float a = 0.0f, b = 0.0f, c = 0.0f, d = 0.0f;  // parameters (meaning depends on type)
    float (*fn)(float) = nullptr;

    float operator()(float t) const { return Evaluate(t); }
    float Evaluate(float t) const;
    constexpr bool operator==(const Easing&) const = default;

    // --- Presets -------------------------------------------------------------
    static constexpr Easing Linear() { return {}; }
#define IDEX_EASING_FAMILY(Name)                                                          \
    static constexpr Easing In##Name() { return Make(Type::Name, Mode::In); }             \
    static constexpr Easing Out##Name() { return Make(Type::Name, Mode::Out); }           \
    static constexpr Easing InOut##Name() { return Make(Type::Name, Mode::InOut); }
    IDEX_EASING_FAMILY(Sine)
    IDEX_EASING_FAMILY(Quad)
    IDEX_EASING_FAMILY(Cubic)
    IDEX_EASING_FAMILY(Quart)
    IDEX_EASING_FAMILY(Quint)
    IDEX_EASING_FAMILY(Expo)
    IDEX_EASING_FAMILY(Circ)
    IDEX_EASING_FAMILY(Bounce)
#undef IDEX_EASING_FAMILY
    // Back: overshoots by `overshoot` (1.70158 = 10%).
    static constexpr Easing InBack(float overshoot = 1.70158f) { return Make(Type::Back, Mode::In, overshoot); }
    static constexpr Easing OutBack(float overshoot = 1.70158f) { return Make(Type::Back, Mode::Out, overshoot); }
    static constexpr Easing InOutBack(float overshoot = 1.70158f) { return Make(Type::Back, Mode::InOut, overshoot); }
    // Elastic: amplitude >= 1, period in normalized time.
    static constexpr Easing InElastic(float amplitude = 1.0f, float period = 0.3f) {
        return Make(Type::Elastic, Mode::In, amplitude, period);
    }
    static constexpr Easing OutElastic(float amplitude = 1.0f, float period = 0.3f) {
        return Make(Type::Elastic, Mode::Out, amplitude, period);
    }
    static constexpr Easing InOutElastic(float amplitude = 1.0f, float period = 0.45f) {
        return Make(Type::Elastic, Mode::InOut, amplitude, period);
    }

    // CSS cubic-bezier(x1, y1, x2, y2). x values are clamped to 0..1.
    static constexpr Easing Bezier(float x1, float y1, float x2, float y2) {
        return Make(Type::Bezier, Mode::In, x1 < 0 ? 0 : (x1 > 1 ? 1 : x1), y1, x2 < 0 ? 0 : (x2 > 1 ? 1 : x2), y2);
    }
    // CSS steps(n, position).
    static constexpr Easing Steps(int count, StepPosition pos = StepPosition::End) {
        return Make(Type::Steps, Mode::In, float(count < 1 ? 1 : count), float(int(pos)));
    }
    static constexpr Easing Custom(float (*f)(float)) {
        Easing e = Make(Type::Custom, Mode::In);
        e.fn = f;
        return e;
    }

    // CSS keywords.
    static constexpr Easing Ease() { return Bezier(0.25f, 0.1f, 0.25f, 1.0f); }
    static constexpr Easing EaseIn() { return Bezier(0.42f, 0.0f, 1.0f, 1.0f); }
    static constexpr Easing EaseOut() { return Bezier(0.0f, 0.0f, 0.58f, 1.0f); }
    static constexpr Easing EaseInOut() { return Bezier(0.42f, 0.0f, 0.58f, 1.0f); }
    // Material 3 / Fluent style curves.
    static constexpr Easing Standard() { return Bezier(0.2f, 0.0f, 0.0f, 1.0f); }
    static constexpr Easing Decelerate() { return Bezier(0.0f, 0.0f, 0.0f, 1.0f); }
    static constexpr Easing Accelerate() { return Bezier(0.3f, 0.0f, 1.0f, 1.0f); }
    static constexpr Easing Emphasized() { return Bezier(0.05f, 0.7f, 0.1f, 1.0f); }

private:
    static constexpr Easing Make(Type t, Mode m, float pa = 0, float pb = 0, float pc = 0, float pd = 0) {
        Easing e;
        e.type = t;
        e.mode = m;
        e.a = pa;
        e.b = pb;
        e.c = pc;
        e.d = pd;
        return e;
    }
};

} // namespace ideX
