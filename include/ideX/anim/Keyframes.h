#pragma once

#include "AnimTraits.h"
#include "Easing.h"

#include <algorithm>
#include <vector>

namespace ideX {

// ---------------------------------------------------------------------------
// Keyframes<T>: a value curve made of timed keys. Each key's easing shapes the
// segment that arrives at it (like CSS @keyframes / After Effects).
//
//     Keyframes<float> pulse;
//     pulse.Add(0.0f, 1.0f).Add(0.15f, 1.2f, Easing::OutBack()).Add(0.4f, 1.0f, Easing::InOutSine());
//     float s = pulse.Sample(0.2f);
// Play it with Tween<T>::Keys(...).
// ---------------------------------------------------------------------------
template <Animatable T>
class Keyframes {
public:
    struct Key {
        float time = 0.0f;
        T value{};
        Easing easing;  // easing of the segment ending at this key
    };

    Keyframes() = default;
    Keyframes(std::initializer_list<Key> keys) {
        for (const Key& k : keys) Add(k.time, k.value, k.easing);
    }

    // Keys may be added in any order; equal times replace the existing key.
    Keyframes& Add(float time, const T& value, const Easing& easing = Easing::Linear()) {
        auto it = std::lower_bound(keys_.begin(), keys_.end(), time,
                                   [](const Key& k, float t) { return k.time < t; });
        if (it != keys_.end() && it->time == time) {
            it->value = value;
            it->easing = easing;
        } else {
            keys_.insert(it, Key{time, value, easing});
        }
        return *this;
    }
    void Clear() { keys_.clear(); }

    bool Empty() const { return keys_.empty(); }
    size_t Size() const { return keys_.size(); }
    const Key& operator[](size_t i) const { return keys_[i]; }
    float StartTime() const { return keys_.empty() ? 0.0f : keys_.front().time; }
    float Duration() const { return keys_.empty() ? 0.0f : keys_.back().time; }

    T Sample(float time) const {
        if (keys_.empty()) return T{};
        if (time <= keys_.front().time) return keys_.front().value;
        if (time >= keys_.back().time) return keys_.back().value;
        auto it = std::upper_bound(keys_.begin(), keys_.end(), time,
                                   [](float t, const Key& k) { return t < k.time; });
        const Key& b = *it;
        const Key& a = *(it - 1);
        float span = b.time - a.time;
        float t = span > 0.0f ? (time - a.time) / span : 1.0f;
        return anim::Lerp(a.value, b.value, b.easing(t));
    }

private:
    std::vector<Key> keys_;
};

} // namespace ideX
