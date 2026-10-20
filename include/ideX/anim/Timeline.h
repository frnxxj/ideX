#pragma once

#include "Tween.h"

#include <concepts>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace ideX {

// ---------------------------------------------------------------------------
// Timeline: arranges tweens (and nested timelines) in time and plays them as one.
//
//     Timeline tl;
//     tl.Then(Tween<float>(0, 1, 0.3f).Bind(&a))            // sequence (owned copy)
//       .Then(slide, 0.1f)                                   // after a 0.1 s gap (referenced)
//       .With(Tween<Color>(c0, c1, 0.5f).Bind(&color))       // parallel with the previous item
//       .Label("burst")
//       .At("burst", pop, 0.05f)
//       .Call([] { puts("done"); });
//     tl.SetSpeed(1.5f).Play();
//
// Items passed as lvalues are referenced and must outlive the timeline; temporaries
// are moved into the timeline. Items are driven only through Seek(), so they never
// run on the animator by themselves while they belong to a timeline.
// ---------------------------------------------------------------------------
class Timeline : public AnimNode, public TimelineItem {
public:
    Timeline() = default;
    Timeline(Timeline&&) noexcept = default;
    Timeline& operator=(Timeline&&) noexcept = default;

    // --- Composition ---------------------------------------------------------------
    // After the current end of the timeline (+ gap).
    Timeline& Then(TimelineItem& item, float gap = 0.0f);
    // Together with the previously added item (+ offset).
    Timeline& With(TimelineItem& item, float offset = 0.0f);
    // At an absolute time.
    Timeline& At(float time, TimelineItem& item);
    // At a label (+ offset). Unknown labels resolve to the current end.
    Timeline& At(std::string_view label, TimelineItem& item, float offset = 0.0f);

    template <class I>
        requires(std::derived_from<std::remove_cvref_t<I>, TimelineItem> && !std::is_lvalue_reference_v<I>)
    Timeline& Then(I&& item, float gap = 0.0f) { return Then(Own(std::move(item)), gap); }
    template <class I>
        requires(std::derived_from<std::remove_cvref_t<I>, TimelineItem> && !std::is_lvalue_reference_v<I>)
    Timeline& With(I&& item, float offset = 0.0f) { return With(Own(std::move(item)), offset); }
    template <class I>
        requires(std::derived_from<std::remove_cvref_t<I>, TimelineItem> && !std::is_lvalue_reference_v<I>)
    Timeline& At(float time, I&& item) { return At(time, Own(std::move(item))); }
    template <class I>
        requires(std::derived_from<std::remove_cvref_t<I>, TimelineItem> && !std::is_lvalue_reference_v<I>)
    Timeline& At(std::string_view label, I&& item, float offset = 0.0f) {
        return At(label, Own(std::move(item)), offset);
    }

    // Extends the end of the timeline by `seconds` (a pause before the next Then()).
    Timeline& Wait(float seconds);
    // Named position: at the current end, or at an explicit time.
    Timeline& Label(std::string name);
    Timeline& Label(std::string name, float time);
    // Callback fired when playback crosses the current end / an explicit time.
    Timeline& Call(std::function<void()> fn);
    Timeline& CallAt(float time, std::function<void()> fn);
    // Returns -1 when the label does not exist.
    float LabelTime(std::string_view label) const;
    void Clear();

    // --- Playback ----------------------------------------------------------------
    Timeline& SetSpeed(float speed) { speed_ = speed; return *this; }
    float Speed() const { return speed_; }
    // Extra iterations (-1 = forever); with yoyo every other iteration plays backwards.
    Timeline& Repeat(int count) { repeat_ = count; return *this; }
    Timeline& Yoyo(bool on = true) { yoyo_ = on; return *this; }

    // Plays from the start (or from the end when reversed).
    Timeline& Play(Animator* animator = nullptr);
    void Pause() { Stop(); }
    void Resume(Animator* animator = nullptr);
    // Flips the playback direction and keeps playing from the current time.
    void Reverse(Animator* animator = nullptr);
    bool IsReversed() const { return direction_ < 0; }
    bool IsPlaying() const { return IsActive(); }

    // Jumps without firing callbacks.
    void Seek(float time) override;
    void Seek(std::string_view label) { Seek(LabelTime(label)); }

    float Time() const { return time_; }
    // Length of one iteration.
    float Duration() const { return end_; }
    float TotalDuration() const override;
    AnimNode* AsAnimNode() override { return this; }
    float Progress() const;

    std::function<void()> onComplete;

protected:
    bool Advance(float dt) override;
    void OnFinished() override {
        if (onComplete) onComplete();
    }

private:
    struct Entry {
        TimelineItem* item = nullptr;
        float start = 0.0f;
    };
    struct CallEntry {
        float time = 0.0f;
        std::function<void()> fn;
    };
    struct LabelEntry {
        std::string name;
        float time = 0.0f;
    };

    template <class I>
    TimelineItem& Own(I&& item) {
        owned_.push_back(std::make_unique<std::remove_cvref_t<I>>(std::move(item)));
        return *owned_.back();
    }
    void Insert(TimelineItem& item, float start);
    void SeekInternal(float time, bool fireCalls);
    void LocalFromTime(float time, int& iter, float& local) const;
    void FireCalls(float from, float to);

    std::vector<Entry> entries_;  // sorted by start
    std::vector<CallEntry> calls_;
    std::vector<LabelEntry> labels_;
    std::vector<std::unique_ptr<TimelineItem>> owned_;
    float end_ = 0.0f;
    float lastStart_ = 0.0f;
    float time_ = 0.0f;
    float local_ = 0.0f;
    int iter_ = 0;
    float speed_ = 1.0f;
    float direction_ = 1.0f;
    int repeat_ = 0;
    bool yoyo_ = false;
};

} // namespace ideX
