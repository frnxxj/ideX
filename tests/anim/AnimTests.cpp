// Unit tests for the animation engine (no GPU, no UI).
#include "ideX/anim/Anim.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

using namespace ideX;

// ---------------------------------------------------------------------------
// Allocation counter (global operator new replacement) for the zero-allocation tests.
// ---------------------------------------------------------------------------
static std::atomic<long long> g_allocations{0};

void* operator new(std::size_t size) {
    ++g_allocations;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

// ---------------------------------------------------------------------------
// Tiny test runner
// ---------------------------------------------------------------------------
struct TestCase {
    const char* name;
    void (*fn)();
};
static std::vector<TestCase>& Registry() {
    static std::vector<TestCase> r;
    return r;
}
struct Registrar {
    Registrar(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};
static int g_failures = 0;
static const char* g_current = "";

#define TEST(name)                                     \
    static void name();                                \
    static Registrar name##_registrar(#name, &name);   \
    static void name()

#define CHECK(cond)                                                                        \
    do {                                                                                   \
        if (!(cond)) {                                                                     \
            ++g_failures;                                                                  \
            std::printf("  FAILED %s:%d [%s]: %s\n", __FILE__, __LINE__, g_current, #cond); \
        }                                                                                  \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                      \
    do {                                                                                           \
        double va_ = double(a), vb_ = double(b);                                                   \
        if (!(std::fabs(va_ - vb_) <= double(eps))) {                                              \
            ++g_failures;                                                                          \
            std::printf("  FAILED %s:%d [%s]: %s = %g, expected %g (eps %g)\n", __FILE__, __LINE__, \
                        g_current, #a, va_, vb_, double(eps));                                     \
        }                                                                                          \
    } while (0)

static bool Finite(float v) { return std::isfinite(v); }

// Ticks until the animator is idle or `maxTime` passes. Returns elapsed time.
static float RunUntilIdle(Animator& a, float dt, float maxTime) {
    float t = 0.0f;
    while (a.HasActive() && t < maxTime) {
        a.Tick(dt);
        t += dt;
    }
    return t;
}

// ===========================================================================
// Easing
// ===========================================================================
TEST(Easing_EndpointsAndPresets) {
    const Easing all[] = {
        Easing::Linear(),   Easing::InSine(),    Easing::OutSine(),   Easing::InOutSine(),  Easing::InQuad(),
        Easing::OutQuad(),  Easing::InOutQuad(), Easing::InCubic(),   Easing::OutCubic(),   Easing::InOutCubic(),
        Easing::InQuart(),  Easing::OutQuart(),  Easing::InOutQuart(), Easing::InQuint(),   Easing::OutQuint(),
        Easing::InOutQuint(), Easing::InExpo(),  Easing::OutExpo(),   Easing::InOutExpo(),  Easing::InCirc(),
        Easing::OutCirc(),  Easing::InOutCirc(), Easing::InBack(),    Easing::OutBack(),    Easing::InOutBack(),
        Easing::InElastic(), Easing::OutElastic(), Easing::InOutElastic(), Easing::InBounce(), Easing::OutBounce(),
        Easing::InOutBounce(), Easing::Ease(),   Easing::EaseIn(),    Easing::EaseOut(),    Easing::EaseInOut(),
        Easing::Standard(), Easing::Emphasized(), Easing::Bezier(0.3f, 1.5f, 0.6f, -0.4f),
    };
    for (const Easing& e : all) {
        CHECK_NEAR(e(0.0f), 0.0f, 1e-4f);
        CHECK_NEAR(e(1.0f), 1.0f, 1e-4f);
        for (int i = 0; i <= 100; ++i) CHECK(Finite(e(i / 100.0f)));
    }
    // Symmetric InOut curves pass through the middle.
    CHECK_NEAR(Easing::InOutCubic()(0.5f), 0.5f, 1e-5f);
    CHECK_NEAR(Easing::InOutSine()(0.5f), 0.5f, 1e-5f);
    // Out = mirrored In.
    CHECK_NEAR(Easing::OutQuad()(0.25f), 1.0f - Easing::InQuad()(0.75f), 1e-5f);
    // Back overshoots, Quad does not.
    float minBack = 1.0f;
    for (int i = 1; i < 100; ++i) minBack = std::min(minBack, Easing::InBack()(i / 100.0f));
    CHECK(minBack < -0.05f);
}

TEST(Easing_Bezier) {
    // Linear control points give the identity.
    Easing lin = Easing::Bezier(0.0f, 0.0f, 1.0f, 1.0f);
    for (int i = 0; i <= 20; ++i) CHECK_NEAR(lin(i / 20.0f), i / 20.0f, 1e-4f);
    // CSS "ease" at 50% is ~0.8024.
    CHECK_NEAR(Easing::Ease()(0.5f), 0.8024f, 2e-3f);
    // Monotonic for monotonic control points.
    float prev = 0.0f;
    for (int i = 1; i <= 200; ++i) {
        float v = Easing::Standard()(i / 200.0f);
        CHECK(v >= prev - 1e-6f);
        prev = v;
    }
}

TEST(Easing_Steps) {
    Easing end = Easing::Steps(4);
    CHECK_NEAR(end(0.1f), 0.0f, 1e-6f);
    CHECK_NEAR(end(0.3f), 0.25f, 1e-6f);
    CHECK_NEAR(end(0.99f), 0.75f, 1e-6f);
    Easing start = Easing::Steps(4, Easing::StepPosition::Start);
    CHECK_NEAR(start(0.1f), 0.25f, 1e-6f);
    CHECK_NEAR(start(0.3f), 0.5f, 1e-6f);
    Easing none = Easing::Steps(5, Easing::StepPosition::None);
    CHECK_NEAR(none(0.1f), 0.0f, 1e-6f);
    CHECK_NEAR(none(0.5f), 0.5f, 1e-6f);
}

// ===========================================================================
// Spring
// ===========================================================================
TEST(Spring_PresetsDampingRatio) {
    CHECK_NEAR(Spring::Default().DampingRatio(), 1.0f, 0.01f);
    CHECK(Spring::Bouncy().DampingRatio() < 0.6f);
    Spring s = Spring::FromResponse(0.5f, 0.7f);
    CHECK_NEAR(s.DampingRatio(), 0.7f, 1e-4f);
    CHECK_NEAR(s.AngularFrequency(), kTau / 0.5f, 1e-3f);
}

TEST(Spring_StepComposes) {
    // The analytic step is a flow: step(a + b) == step(b) * step(a), for all damping regimes.
    const Spring springs[] = {Spring::Bouncy(), Spring::Default(), Spring(100.0f, 60.0f), Spring(300.0f, 0.0f)};
    for (const Spring& s : springs) {
        float x1 = 1.0f, v1 = -3.0f;
        SpringStep::Compute(s, 0.25f).Apply(x1, v1);
        float x2 = 1.0f, v2 = -3.0f;
        SpringStep a = SpringStep::Compute(s, 0.1f), b = SpringStep::Compute(s, 0.15f);
        a.Apply(x2, v2);
        b.Apply(x2, v2);
        CHECK_NEAR(x1, x2, 1e-4f);
        CHECK_NEAR(v1, v2, 1e-3f);
    }
}

TEST(Spring_MatchesNumericIntegration) {
    // Compare against a fine semi-implicit Euler integration of m x'' = -k x - c v.
    const Spring springs[] = {Spring::Bouncy(), Spring::Default(), Spring(50.0f, 40.0f)};
    for (const Spring& s : springs) {
        float x = 10.0f, v = 5.0f;
        for (int i = 0; i < 100000; ++i) {
            float a = (-s.stiffness * x - s.damping * v) / s.mass;
            v += a * 1e-5f;
            x += v * 1e-5f;
        }
        float ax = 10.0f, av = 5.0f;
        SpringStep::Compute(s, 1.0f).Apply(ax, av);
        CHECK_NEAR(ax, x, 0.02f);
        CHECK_NEAR(av, v, 0.1f);
    }
}

TEST(Spring_Converges) {
    Animator animator;
    const Spring springs[] = {Spring::Default(), Spring::Gentle(), Spring::Snappy(), Spring::Bouncy(),
                              Spring::Stiff(),   Spring::Slow(),   Spring(200.0f, 80.0f)};
    for (const Spring& s : springs) {
        Animated<float> value(0.0f);
        value.SetPreferredAnimator(&animator);
        value.Set(100.0f, s);
        CHECK(value.IsAnimating());
        float t = RunUntilIdle(animator, 1.0f / 60.0f, 10.0f);
        CHECK(t < 5.0f);
        CHECK(!value.IsAnimating());
        CHECK(value.Value() == 100.0f);
    }
}

TEST(Spring_LargeDtIsStable) {
    Animator animator;
    for (float dt : {0.1f, 0.25f, 1.0f, 10.0f}) {
        Animated<Vec2> v(Vec2{0, 0});
        v.SetPreferredAnimator(&animator);
        v.Set({500.0f, -300.0f}, Spring::Stiff());
        float maxAbs = 0.0f;
        for (int i = 0; i < 200 && animator.HasActive(); ++i) {
            animator.Tick(dt);
            CHECK(Finite(v.Value().x) && Finite(v.Value().y));
            maxAbs = std::max(maxAbs, std::fabs(v.Value().x));
        }
        CHECK(!animator.HasActive());
        CHECK(maxAbs <= 500.0f + 1e-3f);  // critically damped: never overshoots, never explodes
        CHECK(v.Value() == Vec2(500.0f, -300.0f));
    }
    // Bouncy spring with a 100 ms frame stays bounded too.
    Animated<float> b(0.0f);
    b.SetPreferredAnimator(&animator);
    b.Set(1.0f, Spring::Bouncy());
    for (int i = 0; i < 300 && animator.HasActive(); ++i) {
        animator.Tick(0.1f);
        CHECK(Finite(b.Value()) && std::fabs(b.Value()) < 2.0f);
    }
    CHECK(!animator.HasActive());
}

TEST(Spring_RetargetKeepsVelocityNoJump) {
    Animator animator;
    Animated<float> v(0.0f);
    v.SetPreferredAnimator(&animator);
    v.Set(100.0f, Spring::Snappy());
    const float dt = 1.0f / 120.0f;
    for (int i = 0; i < 10; ++i) animator.Tick(dt);
    float before = v.Value();
    float velBefore = v.Velocity();
    CHECK(velBefore > 0.0f);
    v.Set(-100.0f);  // reverse direction mid-flight (default transition is a spring too)
    CHECK(v.Value() == before);                     // no jump on retarget
    CHECK(v.Velocity() == velBefore);               // velocity preserved
    animator.Tick(dt);
    // Continuity: the next frame moves by about velocity * dt, still in the old direction.
    float step = v.Value() - before;
    CHECK(step > 0.0f);
    CHECK(std::fabs(step) <= std::fabs(velBefore) * dt * 1.5f);
    RunUntilIdle(animator, dt, 10.0f);
    CHECK(v.Value() == -100.0f);
}

TEST(Tween_RetargetIsContinuous) {
    Animator animator;
    Animated<float> v(0.0f, Transition(0.3f, Easing::InOutCubic()));
    v.SetPreferredAnimator(&animator);
    v = 100.0f;
    const float dt = 1.0f / 60.0f;
    for (int i = 0; i < 8; ++i) animator.Tick(dt);
    float before = v.Value();
    float vel = v.Velocity();
    CHECK(vel > 0.0f);
    v = 0.0f;
    animator.Tick(dt);
    // Carried velocity: still moving forward right after the retarget, by a bounded amount.
    float step = v.Value() - before;
    CHECK(step > -1e-3f);
    CHECK(std::fabs(step) <= std::fabs(vel) * dt * 1.5f + 1e-3f);
    float t = RunUntilIdle(animator, dt, 2.0f);
    CHECK(t <= 0.3f + 2 * dt);
    CHECK(v.Value() == 0.0f);
}

TEST(Animated_DelayAndSnap) {
    Animator animator;
    Animated<float> v(0.0f, Transition(0.2f, Easing::Linear()));
    v.SetPreferredAnimator(&animator);
    v.Set(1.0f, Transition(0.2f, Easing::Linear()).Delay(0.1f));
    animator.Tick(0.05f);
    CHECK(v.Value() == 0.0f);
    animator.Tick(0.1f);  // 0.05 s into the tween
    CHECK_NEAR(v.Value(), 0.25f, 1e-4f);
    v.Snap(5.0f);
    CHECK(!v.IsAnimating());
    CHECK(v.Value() == 5.0f && v.Target() == 5.0f);
    // Setting the same target again does not restart anything.
    v.Set(5.0f);
    CHECK(!v.IsAnimating());
}

TEST(Animated_ColorPremultiplied) {
    Animator animator;
    Animated<Color> c(Colors::Transparent, Transition(1.0f, Easing::Linear()));
    c.SetPreferredAnimator(&animator);
    c = Colors::White;
    animator.Tick(0.5f);
    Color mid = c.Value();
    // Fading in from Transparent stays white (no dark fringe), only alpha changes.
    CHECK_NEAR(mid.r, 1.0f, 1e-4f);
    CHECK_NEAR(mid.a, 0.5f, 1e-4f);
}

TEST(Animator_ZeroAllocationsPerTick) {
    Animator animator;
    std::vector<Animated<Vec2>> values(64);
    std::vector<Animated<Color>> colors(16);
    float sum = 0.0f;
    Tween<float> tween(0.0f, 1.0f, 10.0f);
    tween.OnUpdate([&sum](const float& f) { sum += f; });
    Timeline tl;
    Tween<float> inner(0.0f, 1.0f, 5.0f);
    float innerValue = 0.0f;
    inner.Bind(&innerValue);
    tl.Then(inner);
    for (size_t i = 0; i < values.size(); ++i) {
        values[i].SetPreferredAnimator(&animator);
        values[i].Set(Vec2(float(i) * 10.0f, 50.0f), i % 2 ? Transition(Spring::Bouncy()) : Transition(2.0f));
    }
    for (auto& c : colors) {
        c.SetPreferredAnimator(&animator);
        c.Set(Colors::Violet, Spring::Gentle());
    }
    tween.Play(&animator);
    tl.Play(&animator);
    long long before = g_allocations.load();
    for (int i = 0; i < 60; ++i) animator.Tick(1.0f / 120.0f);
    long long after = g_allocations.load();
    CHECK(after == before);
    CHECK(animator.ActiveCount() == values.size() + colors.size() + 2);
    CHECK(sum > 0.0f && innerValue > 0.0f);
}

TEST(Animator_DestroyAndStopDuringTick) {
    Animator animator;
    auto victim = std::make_unique<Animated<float>>(0.0f);
    victim->SetPreferredAnimator(&animator);
    victim->Set(1.0f, Transition(1.0f));
    {
        Animated<float> scoped(0.0f);
        scoped.SetPreferredAnimator(&animator);
        scoped.Set(1.0f);
        CHECK(animator.ActiveCount() == 2);
    }
    CHECK(animator.ActiveCount() == 1);  // destroyed nodes unlink themselves

    int completions = 0;
    Tween<float> killer(0.0f, 1.0f, 0.1f);
    killer.OnComplete([&] {
        ++completions;
        victim.reset();  // destroys another running node from inside a tick
    });
    killer.Play(&animator);
    RunUntilIdle(animator, 1.0f / 60.0f, 3.0f);
    CHECK(completions == 1);
    CHECK(!victim);
    CHECK(animator.ActiveCount() == 0);

    // A tween restarting itself from onComplete keeps running.
    int loops = 0;
    Tween<float> looper(0.0f, 1.0f, 0.05f);
    looper.OnComplete([&] {
        if (++loops < 3) looper.Play(&animator);
    });
    looper.Play(&animator);
    RunUntilIdle(animator, 1.0f / 60.0f, 3.0f);
    CHECK(loops == 3);
}

TEST(Animator_MoveKeepsNodesLinked) {
    Animator animator;
    std::vector<Animated<float>> v;
    for (int i = 0; i < 4; ++i) {
        v.emplace_back(0.0f);
        v.back().SetPreferredAnimator(&animator);
        v.back().Set(1.0f);
    }
    // Reallocation moved running nodes around.
    CHECK(animator.ActiveCount() == 4);
    RunUntilIdle(animator, 1.0f / 60.0f, 5.0f);
    for (auto& a : v) CHECK(a.Value() == 1.0f);
}

TEST(Animator_ScopeAndGlobal) {
    Animator mine;
    CHECK(&Animator::Current() == &Animator::Global());
    {
        Animator::Scope scope(mine);
        CHECK(&Animator::Current() == &mine);
        Animated<float> a(0.0f);
        a = 1.0f;
        CHECK(a.GetAnimator() == &mine);
    }
    CHECK(&Animator::Current() == &Animator::Global());
}

// ===========================================================================
// Tween / Keyframes / Timeline
// ===========================================================================
TEST(Tween_DelayRepeatYoyo) {
    Animator animator;
    float target = -1.0f;
    int done = 0;
    Tween<float> t(0.0f, 10.0f, 1.0f, Easing::Linear());
    t.Delay(0.5f).Repeat(1).Yoyo().Bind(&target).OnComplete([&] { ++done; });
    CHECK_NEAR(t.TotalDuration(), 2.5f, 1e-6f);
    t.Seek(0.25f);
    CHECK(target == -1.0f);  // inside the delay nothing is written
    t.Seek(1.0f);
    CHECK_NEAR(target, 5.0f, 1e-4f);
    t.Seek(1.75f);           // second iteration plays backwards
    CHECK_NEAR(target, 7.5f, 1e-4f);
    t.Seek(2.5f);
    CHECK_NEAR(target, 0.0f, 1e-4f);

    t.Play(&animator);
    RunUntilIdle(animator, 0.1f, 10.0f);
    CHECK(done == 1);
    CHECK_NEAR(target, 0.0f, 1e-4f);
}

TEST(Keyframes_Sample) {
    Keyframes<float> k;
    k.Add(1.0f, 10.0f).Add(0.0f, 0.0f).Add(2.0f, 0.0f, Easing::Steps(2));
    CHECK(k.Size() == 3);
    CHECK_NEAR(k.Sample(-1.0f), 0.0f, 1e-6f);
    CHECK_NEAR(k.Sample(0.5f), 5.0f, 1e-5f);
    CHECK_NEAR(k.Sample(1.25f), 10.0f, 1e-5f);  // steps: first half holds
    CHECK_NEAR(k.Sample(1.75f), 5.0f, 1e-5f);
    CHECK_NEAR(k.Sample(9.0f), 0.0f, 1e-6f);

    Animator animator;
    Vec2 pos;
    Tween<Vec2> tw;
    tw.Keys(Keyframes<Vec2>{{0.0f, {0, 0}, {}}, {1.0f, {10, 20}, {}}}).Bind(&pos);
    tw.Play(&animator);
    animator.Tick(0.5f);
    CHECK_NEAR(pos.x, 5.0f, 1e-4f);
    CHECK_NEAR(pos.y, 10.0f, 1e-4f);
}

TEST(Timeline_SequenceParallelLabels) {
    Animator animator;
    float a = 0.0f, b = 0.0f, c = 0.0f;
    std::vector<int> events;
    Timeline tl;
    tl.Then(Tween<float>(0.0f, 1.0f, 1.0f, Easing::Linear()).Bind(&a))
        .Label("second")
        .Then(Tween<float>(0.0f, 1.0f, 1.0f, Easing::Linear()).Bind(&b))
        .With(Tween<float>(0.0f, 2.0f, 0.5f, Easing::Linear()).Bind(&c), 0.25f)
        .Call([&] { events.push_back(2); })
        .CallAt(0.5f, [&] { events.push_back(1); });
    CHECK_NEAR(tl.Duration(), 2.0f, 1e-6f);
    CHECK_NEAR(tl.LabelTime("second"), 1.0f, 1e-6f);

    tl.Play(&animator);
    animator.Tick(0.5f);
    CHECK_NEAR(a, 0.5f, 1e-4f);
    CHECK(b == 0.0f && c == 0.0f);
    CHECK(events.size() == 1 && events[0] == 1);
    animator.Tick(1.0f);  // t = 1.5
    CHECK_NEAR(a, 1.0f, 1e-4f);
    CHECK_NEAR(b, 0.5f, 1e-4f);
    CHECK_NEAR(c, 1.0f, 1e-4f);  // started at 1.25, half way through 0.5 s
    RunUntilIdle(animator, 0.1f, 5.0f);
    CHECK_NEAR(b, 1.0f, 1e-4f);
    CHECK_NEAR(c, 2.0f, 1e-4f);
    CHECK(events.size() == 2 && events[1] == 2);

    // Seek to a label and scrub backwards.
    tl.Seek("second");
    CHECK_NEAR(a, 1.0f, 1e-4f);
    CHECK_NEAR(b, 0.0f, 1e-4f);
    tl.Seek(0.25f);
    CHECK_NEAR(a, 0.25f, 1e-4f);
}

TEST(Timeline_SpeedReverseRepeat) {
    Animator animator;
    float x = 0.0f;
    Tween<float> tw(0.0f, 1.0f, 1.0f, Easing::Linear());
    tw.Bind(&x);
    Timeline tl;
    tl.Then(tw);
    tl.SetSpeed(2.0f);
    int completed = 0;
    tl.onComplete = [&] { ++completed; };
    tl.Play(&animator);
    animator.Tick(0.25f);
    CHECK_NEAR(x, 0.5f, 1e-4f);
    float t = RunUntilIdle(animator, 0.05f, 5.0f);
    CHECK(t <= 0.3f);
    CHECK(completed == 1);
    CHECK_NEAR(x, 1.0f, 1e-4f);

    tl.Reverse(&animator);
    animator.Tick(0.25f);
    CHECK_NEAR(x, 0.5f, 1e-4f);
    RunUntilIdle(animator, 0.05f, 5.0f);
    CHECK_NEAR(x, 0.0f, 1e-4f);
    CHECK(completed == 2);

    Timeline loop;
    float y = 0.0f;
    loop.Then(Tween<float>(0.0f, 1.0f, 1.0f, Easing::Linear()).Bind(&y)).Repeat(1).Yoyo();
    loop.Play(&animator);
    animator.Tick(1.5f);
    CHECK_NEAR(y, 0.5f, 1e-4f);
    RunUntilIdle(animator, 0.1f, 5.0f);
    CHECK_NEAR(y, 0.0f, 1e-4f);
}

TEST(Timeline_Nested) {
    Animator animator;
    float x = 0.0f, y = 0.0f;
    Timeline inner;
    inner.Then(Tween<float>(0.0f, 1.0f, 1.0f, Easing::Linear()).Bind(&x));
    Timeline outer;
    outer.Wait(0.5f).Then(inner).Then(Tween<float>(0.0f, 1.0f, 1.0f, Easing::Linear()).Bind(&y));
    CHECK_NEAR(outer.Duration(), 2.5f, 1e-6f);
    outer.Play(&animator);
    animator.Tick(1.0f);
    CHECK_NEAR(x, 0.5f, 1e-4f);
    animator.Tick(1.0f);
    CHECK_NEAR(x, 1.0f, 1e-4f);
    CHECK_NEAR(y, 0.5f, 1e-4f);
}

int main() {
    for (const TestCase& t : Registry()) {
        g_current = t.name;
        int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "[ OK ]" : "[FAIL]", t.name);
    }
    std::printf("%zu tests, %d failed checks\n", Registry().size(), g_failures);
    return g_failures == 0 ? 0 : 1;
}
