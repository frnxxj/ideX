#pragma once

#include "AnimTraits.h"
#include "Animator.h"
#include "Easing.h"
#include "Spring.h"

#include <cmath>
#include <type_traits>

namespace ideX {

// ---------------------------------------------------------------------------
// Transition: how an Animated<T> moves to a new target.
//
//     anim.Set(1.0f, Spring::Bouncy());                       // spring
//     anim.Set(1.0f, Transition(0.25f, Easing::OutCubic()));  // timed tween
//     anim.Set(1.0f, Transition::Instant());
// ---------------------------------------------------------------------------
struct Transition {
    enum class Kind : u8 { Spring, Tween, Instant };

    Kind kind = Kind::Spring;
    Spring spring = Spring::Default();
    float duration = 0.25f;
    Easing easing = Easing::OutCubic();
    float delay = 0.0f;  // seconds before the new target takes effect

    Transition() = default;
    Transition(const Spring& s) : kind(Kind::Spring), spring(s) {}
    Transition(float durationSeconds, const Easing& e = Easing::OutCubic())
        : kind(Kind::Tween), duration(durationSeconds), easing(e) {}

    static Transition UseSpring(const Spring& s) { return Transition(s); }
    static Transition Timed(float durationSeconds, const Easing& e = Easing::OutCubic()) {
        return Transition(durationSeconds, e);
    }
    static Transition Instant() {
        Transition t;
        t.kind = Kind::Instant;
        return t;
    }
    Transition& Delay(float seconds) { delay = seconds; return *this; }
};

// ---------------------------------------------------------------------------
// Animated<T>: a value that smoothly follows its target.
//
//     Animated<float> opacity{0.0f};
//     opacity = 1.0f;                     // animate with the current transition
//     opacity.Set(0.5f, Spring::Snappy()); // with an explicit one
//     dl.PushOpacity(opacity);            // read anywhere (implicit conversion)
//
// Retargeting mid-flight keeps the current velocity, so interrupted animations
// never jump or stop dead. Springs are integrated analytically (stable for any dt).
// ---------------------------------------------------------------------------
template <Animatable T>
class Animated final : public AnimNode {
    using Traits = AnimTraits<T>;
    static constexpr int N = Traits::kCount;
    using Comp = anim::Components<T>;

public:
    Animated() : Animated(T{}) {}
    Animated(const T& value) : value_(value), target_(value) {
        x_ = anim::ToComponents(value);
        tgt_ = x_;
        v_.fill(0.0f);
    }
    Animated(const T& value, const Transition& transition) : Animated(value) { transition_ = transition; }

    Animated& operator=(const T& target) {
        Set(target);
        return *this;
    }

    // --- Reading ----------------------------------------------------------------
    const T& Value() const { return value_; }
    operator const T&() const { return value_; }
    const T& Target() const { return target_; }
    bool IsAnimating() const { return IsActive(); }
    // Velocity in components per second (premultiplied for Color).
    const Comp& VelocityComponents() const { return v_; }
    T Velocity() const
        requires(!std::is_same_v<T, Color>)
    {
        return anim::FromComponents<T>(v_);
    }

    // --- Driving ----------------------------------------------------------------
    // Animate towards `target` with the default transition of this value.
    void Set(const T& target) { Set(target, transition_); }
    void Set(const T& target, const Transition& tr) {
        if (tr.kind == Transition::Kind::Instant) {
            Snap(target);
            return;
        }
        Comp newTarget = anim::ToComponents(target);
        if (tr.delay > 0.0f) {
            // Setting the same delayed target every frame must not restart the delay.
            if (hasPending_ && anim::ToComponents(pendingTarget_) == newTarget) return;
            if (!hasPending_ && newTarget == tgt_) return;
            pendingTarget_ = target;
            pendingTransition_ = tr;
            pendingTransition_.delay = 0.0f;
            delayLeft_ = tr.delay;
            hasPending_ = true;
            Start();
            return;
        }
        hasPending_ = false;
        // Same target again (typical when widgets assign every frame): keep the running motion.
        if (newTarget == tgt_ && (IsActive() || x_ == tgt_)) {
            target_ = target;
            return;
        }
        if (!IsActive() && newTarget == x_) {
            target_ = target;
            tgt_ = newTarget;
            return;
        }
        target_ = target;
        tgt_ = newTarget;
        active_ = tr;
        if (tr.kind == Transition::Kind::Tween) {
            from_ = x_;
            carry_ = v_;
            elapsed_ = 0.0f;
        }
        Start();
    }
    // Jump to `value` and stop.
    void Snap(const T& value) {
        Stop();
        hasPending_ = false;
        value_ = target_ = value;
        x_ = tgt_ = anim::ToComponents(value);
        v_.fill(0.0f);
    }
    // Finish immediately at the current target.
    void Finish() { Snap(hasPending_ ? pendingTarget_ : target_); }
    // Adds an impulse (components per second); keeps animating towards the target.
    void AddVelocity(const Comp& dv) {
        for (int i = 0; i < N; ++i) v_[i] += dv[i];
        if (active_.kind != Transition::Kind::Spring) active_ = Transition(transition_.spring);
        Start();
    }
    void AddVelocity(const T& dv)
        requires(!std::is_same_v<T, Color>)
    {
        AddVelocity(anim::ToComponents(dv));
    }

    // Default transition used by Set(target) / operator=.
    void SetTransition(const Transition& tr) { transition_ = tr; }
    const Transition& GetTransition() const { return transition_; }
    // Spring rest threshold (displacement and velocity/10, in component units).
    void SetRestEpsilon(float eps) { restEpsilon_ = eps; }

protected:
    bool Advance(float dt) override {
        if (hasPending_) {
            delayLeft_ -= dt;
            if (delayLeft_ > 0.0f) {
                StepCurrent(dt);  // keep moving towards the previous target meanwhile
                return true;
            }
            hasPending_ = false;
            Transition tr = pendingTransition_;
            T target = pendingTarget_;
            // Retarget in place (node is already linked).
            target_ = target;
            tgt_ = anim::ToComponents(target);
            active_ = tr;
            from_ = x_;
            carry_ = v_;
            elapsed_ = 0.0f;
            dt = -delayLeft_;  // leftover time after the delay
        }
        bool running = StepCurrent(dt);
        value_ = anim::FromComponents<T>(x_);
        return running;
    }

private:
    // Returns false when the motion settled exactly on the target.
    bool StepCurrent(float dt) {
        if (dt <= 0.0f) return true;
        if (active_.kind == Transition::Kind::Tween) {
            float d = active_.duration > 1e-6f ? active_.duration : 1e-6f;
            elapsed_ += dt;
            if (elapsed_ >= d) {
                SettleAtTarget();
                return hasPending_;
            }
            float t = elapsed_ / d;
            float e = active_.easing(t);
            // Velocity carried from the interrupted motion fades out over the tween:
            // f(0) = 0, f'(0) = 1, f(d) = f'(d) = 0.
            float k = 1.0f - t;
            float carry = elapsed_ * k * k;
            for (int i = 0; i < N; ++i) {
                float nx = from_[i] + (tgt_[i] - from_[i]) * e + carry_[i] * carry;
                v_[i] = (nx - x_[i]) / dt;
                x_[i] = nx;
            }
            value_ = anim::FromComponents<T>(x_);
            return true;
        }
        SpringStep step = SpringStep::Compute(active_.spring, dt);
        bool rest = true;
        float eps = restEpsilon_ > 0.0f ? restEpsilon_ : Traits::kRestEpsilon;
        for (int i = 0; i < N; ++i) {
            float off = x_[i] - tgt_[i];
            step.Apply(off, v_[i]);
            x_[i] = tgt_[i] + off;
            if (!(std::fabs(off) <= eps && std::fabs(v_[i]) <= eps * 10.0f)) rest = false;
        }
        if (rest) {
            SettleAtTarget();
            return hasPending_;
        }
        value_ = anim::FromComponents<T>(x_);
        return true;
    }
    void SettleAtTarget() {
        x_ = tgt_;
        v_.fill(0.0f);
        value_ = target_;
    }

    T value_;
    T target_;
    Comp x_{}, v_{}, tgt_{};
    Comp from_{}, carry_{};
    float elapsed_ = 0.0f;
    float restEpsilon_ = 0.0f;
    Transition transition_;  // default for Set(target)
    Transition active_;      // transition currently running
    // Delayed retarget.
    T pendingTarget_{};
    Transition pendingTransition_;
    float delayLeft_ = 0.0f;
    bool hasPending_ = false;
};

} // namespace ideX
