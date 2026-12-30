#include "ideX/anim/Timeline.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ideX {

void Timeline::Insert(TimelineItem& item, float start) {
    // A timeline drives its items through Seek(); they must not also run on their own.
    if (AnimNode* node = item.AsAnimNode()) node->Stop();
    auto it = std::upper_bound(entries_.begin(), entries_.end(), start,
                               [](float s, const Entry& e) { return s < e.start; });
    entries_.insert(it, Entry{&item, start});
    lastStart_ = start;
    float d = item.TotalDuration();
    end_ = std::max(end_, start + d);
}

Timeline& Timeline::Then(TimelineItem& item, float gap) {
    Insert(item, std::max(0.0f, end_ + gap));
    return *this;
}

Timeline& Timeline::With(TimelineItem& item, float offset) {
    Insert(item, std::max(0.0f, lastStart_ + offset));
    return *this;
}

Timeline& Timeline::At(float time, TimelineItem& item) {
    Insert(item, std::max(0.0f, time));
    return *this;
}

Timeline& Timeline::At(std::string_view label, TimelineItem& item, float offset) {
    float t = LabelTime(label);
    if (t < 0.0f) t = end_;
    Insert(item, std::max(0.0f, t + offset));
    return *this;
}

Timeline& Timeline::Wait(float seconds) {
    end_ += std::max(0.0f, seconds);
    return *this;
}

Timeline& Timeline::Label(std::string name) { return Label(std::move(name), end_); }

Timeline& Timeline::Label(std::string name, float time) {
    for (LabelEntry& l : labels_) {
        if (l.name == name) {
            l.time = time;
            end_ = std::max(end_, time);
            return *this;
        }
    }
    labels_.push_back({std::move(name), time});
    end_ = std::max(end_, time);
    return *this;
}

Timeline& Timeline::Call(std::function<void()> fn) { return CallAt(end_, std::move(fn)); }

Timeline& Timeline::CallAt(float time, std::function<void()> fn) {
    time = std::max(0.0f, time);
    auto it = std::upper_bound(calls_.begin(), calls_.end(), time,
                               [](float t, const CallEntry& c) { return t < c.time; });
    calls_.insert(it, CallEntry{time, std::move(fn)});
    end_ = std::max(end_, time);
    return *this;
}

float Timeline::LabelTime(std::string_view label) const {
    for (const LabelEntry& l : labels_)
        if (l.name == label) return l.time;
    return -1.0f;
}

void Timeline::Clear() {
    Stop();
    entries_.clear();
    calls_.clear();
    labels_.clear();
    owned_.clear();
    end_ = lastStart_ = time_ = local_ = 0.0f;
    iter_ = 0;
}

float Timeline::TotalDuration() const {
    if (repeat_ < 0) return std::numeric_limits<float>::infinity();
    return end_ * float(repeat_ + 1);
}

float Timeline::Progress() const {
    float total = TotalDuration();
    if (std::isinf(total)) return end_ > 0.0f ? local_ / end_ : 0.0f;
    return total > 0.0f ? Saturate(time_ / total) : 1.0f;
}

Timeline& Timeline::Play(Animator* animator) {
    float total = TotalDuration();
    float startTime = direction_ > 0.0f ? 0.0f : (std::isinf(total) ? end_ : total);
    LocalFromTime(startTime, iter_, local_);
    SeekInternal(startTime, false);
    // Callbacks sitting exactly at the start point.
    for (const CallEntry& c : calls_)
        if (c.time == local_ && c.fn) c.fn();
    Stop();
    Start(animator);
    return *this;
}

void Timeline::Resume(Animator* animator) { Start(animator); }

void Timeline::Reverse(Animator* animator) {
    direction_ = -direction_;
    Start(animator);
}

void Timeline::Seek(float time) {
    float total = TotalDuration();
    time = std::max(0.0f, std::isinf(total) ? time : std::min(time, total));
    SeekInternal(time, false);
}

bool Timeline::Advance(float dt) {
    float total = TotalDuration();
    float t = time_ + dt * speed_ * direction_;
    bool done = false;
    if (t <= 0.0f && direction_ < 0.0f) {
        t = 0.0f;
        done = true;
    } else if (!std::isinf(total) && t >= total && direction_ > 0.0f) {
        t = total;
        done = true;
    }
    t = std::max(t, 0.0f);
    SeekInternal(t, true);
    return !done;
}

void Timeline::LocalFromTime(float time, int& iter, float& local) const {
    if (end_ <= 0.0f) {
        iter = 0;
        local = 0.0f;
        return;
    }
    float f = std::floor(time / end_);
    iter = f > 1e9f ? 1000000000 : int(f);
    local = time - f * end_;
    // Exactly at an iteration boundary: stay at the end of the previous iteration.
    if (iter > 0 && local <= 0.0f) {
        --iter;
        local = end_;
    }
    if (repeat_ >= 0 && iter > repeat_) {
        iter = repeat_;
        local = end_;
    }
    if (yoyo_ && (iter & 1)) local = end_ - local;
}

void Timeline::SeekInternal(float time, bool fireCalls) {
    int iter;
    float local;
    LocalFromTime(time, iter, local);
    if (fireCalls && !calls_.empty()) {
        if (iter == iter_) {
            FireCalls(local_, local);
        } else {
            // Visit every crossed interval. A yoyo turn shares the preceding endpoint.
            const int step = iter > iter_ ? 1 : -1;
            const bool bounce = yoyo_;
            const float length = end_;
            float from = local_;
            for (int i = iter_;; i += step) {
                const bool ascending = (step > 0) != (bounce && (i & 1));
                if (i != iter_) {
                    from = ascending ? 0.0f : length;
                    if (!bounce) {
                        for (size_t j = 0, n = calls_.size(); j < n && j < calls_.size(); ++j)
                            if (calls_[j].time == from && calls_[j].fn) calls_[j].fn();
                    }
                }
                FireCalls(from, i == iter ? local : (ascending ? length : 0.0f));
                if (i == iter || calls_.empty()) break;
            }
        }
    }
    time_ = time;
    iter_ = iter;
    local_ = local;
    for (const Entry& e : entries_) e.item->Seek(local - e.start);
}

void Timeline::FireCalls(float from, float to) {
    if (from == to) return;
    // Calls may modify the timeline; index-based iteration over a snapshot count keeps it safe.
    size_t n = calls_.size();
    if (from < to) {
        for (size_t i = 0; i < n && i < calls_.size(); ++i)
            if (calls_[i].time > from && calls_[i].time <= to && calls_[i].fn) calls_[i].fn();
    } else {
        for (size_t i = n; i-- > 0;)
            if (i < calls_.size() && calls_[i].time < from && calls_[i].time >= to && calls_[i].fn) calls_[i].fn();
    }
}

} // namespace ideX
