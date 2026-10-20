#pragma once

#include "AnimTraits.h"
#include "Animator.h"
#include "Easing.h"
#include "Keyframes.h"

#include <cmath>
#include <functional>
#include <limits>
#include <optional>

namespace ideX {

// Anything a Timeline can schedule: it has a duration and can render its state at any time.
class TimelineItem {
public:
    virtual ~TimelineItem() = default;
    // Total length in seconds including delay and repeats (may be infinite).
    virtual float TotalDuration() const = 0;
    // Renders the state at `time` seconds from the item start (time may be < 0 or past the end).
    virtual void Seek(float time) = 0;
    // The item as an animator node when it can also play on its own (Tween, Timeline), else nullptr.
    // Lets a Timeline stop items it takes over without RTTI.
    virtual AnimNode* AsAnimNode() { return nullptr; }
};

// ---------------------------------------------------------------------------
// Tween<T>: plays a value from A to B (or along Keyframes) over a fixed time.
//
//     Tween<float> fade;
//     fade.From(0).To(1).Duration(0.3f).Ease(Easing::OutCubic()).Bind(&widget->opacity)
//         .OnComplete([] { ... }).Play();
//
// The value is written to the bound pointer and/or passed to onUpdate. Tweens
// can also be placed on a Timeline, which then drives them through Seek().
// ---------------------------------------------------------------------------
template <Animatable T>
class Tween : public AnimNode, public TimelineItem {
public:
    Tween() = default;
    Tween(const T& from, const T& to, float duration, const Easing& easing = Easing::OutCubic())
        : from_(from), to_(to), duration_(duration), easing_(easing), value_(from) {}

    // --- Configuration (chainable) ---------------------------------------------
    // Setters work on lvalues and temporaries alike, so a configured temporary can be
    // moved straight into a Timeline: tl.Then(Tween<float>(0, 1, 0.2f).Bind(&x)).
#define IDEX_TWEEN_SETTER(Signature, ...)                         \
    Tween& Signature& { __VA_ARGS__; return *this; }              \
    Tween&& Signature&& { __VA_ARGS__; return std::move(*this); }
    IDEX_TWEEN_SETTER(From(const T& v), from_ = v)
    IDEX_TWEEN_SETTER(To(const T& v), to_ = v)
    IDEX_TWEEN_SETTER(Duration(float seconds), duration_ = seconds)
    IDEX_TWEEN_SETTER(Ease(const Easing& e), easing_ = e)
    IDEX_TWEEN_SETTER(Delay(float seconds), delay_ = seconds)
    // Extra iterations after the first one; -1 repeats forever.
    IDEX_TWEEN_SETTER(Repeat(int count), repeat_ = count)
    // Every other iteration plays backwards.
    IDEX_TWEEN_SETTER(Yoyo(bool on = true), yoyo_ = on)
    // Play along keyframes instead of From/To. Duration becomes the keyframes' length and
    // the tween easing is reset to Linear (it remaps time before sampling).
    IDEX_TWEEN_SETTER(Keys(Keyframes<T> keys), duration_ = keys.Duration(); keys_ = std::move(keys);
                      easing_ = Easing::Linear())
    // Writes the value into `target` on every update (pointer must outlive the tween).
    IDEX_TWEEN_SETTER(Bind(T* target), target_ = target)
    IDEX_TWEEN_SETTER(OnUpdate(std::function<void(const T&)> fn), onUpdate = std::move(fn))
    IDEX_TWEEN_SETTER(OnComplete(std::function<void()> fn), onComplete = std::move(fn))
#undef IDEX_TWEEN_SETTER

    // --- Playback ----------------------------------------------------------------
    // (Re)starts from the beginning.
    Tween& Play(Animator* animator = nullptr) {
        applied_ = false;
        Seek(0.0f);
        if (TotalDuration() <= 0.0f) {
            if (onComplete) onComplete();
            return *this;
        }
        Start(animator);
        return *this;
    }
    void Pause() { Stop(); }
    void Resume(Animator* animator = nullptr) {
        if (time_ < TotalDuration()) Start(animator);
    }
    // Jumps to the end state and fires onComplete.
    void Complete() {
        Stop();
        float total = TotalDuration();
        Seek(std::isinf(total) ? delay_ + duration_ : total);
        if (onComplete) onComplete();
    }

    bool IsPlaying() const { return IsActive(); }
    const T& Value() const { return value_; }
    float Time() const { return time_; }
    // 0..1 within the current iteration (ignores yoyo direction).
    float Progress() const {
        float local = time_ - delay_;
        if (local <= 0.0f || duration_ <= 0.0f) return 0.0f;
        float total = TotalDuration() - delay_;
        if (local >= total) return 1.0f;
        float p = std::fmod(local, duration_) / duration_;
        return p;
    }

    float TotalDuration() const override {
        if (repeat_ < 0) return std::numeric_limits<float>::infinity();
        return delay_ + duration_ * float(repeat_ + 1);
    }
    AnimNode* AsAnimNode() override { return this; }

    void Seek(float time) override {
        time_ = time;
        float local = time - delay_;
        if (local < 0.0f) {
            // Not started yet: only reset to the start value if we already rendered something.
            if (!applied_) return;
            Apply(SampleAt(0.0f));
            applied_ = false;
            return;
        }
        float p = 1.0f;
        int iter = 0;
        if (duration_ > 0.0f) {
            float iterF = std::floor(local / duration_);
            iter = iterF > 1e9f ? 1000000000 : int(iterF);
            if (repeat_ >= 0 && iter > repeat_) {
                iter = repeat_;
                p = 1.0f;
            } else {
                p = (local - iterF * duration_) / duration_;
            }
        } else if (repeat_ >= 0) {
            iter = repeat_;
        }
        if (yoyo_ && (iter & 1)) p = 1.0f - p;
        Apply(SampleAt(p));
        applied_ = true;
    }

    std::function<void(const T&)> onUpdate;
    std::function<void()> onComplete;

protected:
    bool Advance(float dt) override {
        Seek(time_ + dt);
        return time_ < TotalDuration();
    }
    void OnFinished() override {
        if (onComplete) onComplete();
    }

private:
    T SampleAt(float p) const {
        float e = easing_(p);
        if (keys_) return keys_->Sample(keys_->StartTime() + e * (keys_->Duration() - keys_->StartTime()));
        return anim::Lerp(from_, to_, e);
    }
    void Apply(const T& v) {
        value_ = v;
        if (target_) *target_ = v;
        if (onUpdate) onUpdate(v);
    }

    T from_{}, to_{};
    float duration_ = 0.3f;
    float delay_ = 0.0f;
    Easing easing_ = Easing::OutCubic();
    int repeat_ = 0;
    bool yoyo_ = false;
    bool applied_ = false;
    std::optional<Keyframes<T>> keys_;
    T* target_ = nullptr;
    T value_{};
    float time_ = 0.0f;
};

} // namespace ideX
