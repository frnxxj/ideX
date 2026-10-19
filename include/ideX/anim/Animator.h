#pragma once

#include "ideX/core/Base.h"

namespace ideX {

class Animator;

// ---------------------------------------------------------------------------
// AnimNode: base of everything an Animator ticks (Animated<T>, Tween<T>, Timeline).
//
// Nodes are linked intrusively into their animator while running, so starting,
// ticking and finishing an animation never allocates. A node unlinks itself when
// it is destroyed, which makes member animations safe: when a widget dies, its
// running animations simply disappear.
// ---------------------------------------------------------------------------
class AnimNode {
public:
    AnimNode() = default;
    virtual ~AnimNode();

    // Copies take over the configuration but start inactive; moves take the place
    // of the source in the animator's list.
    AnimNode(const AnimNode&) {}
    AnimNode& operator=(const AnimNode&) { return *this; }
    AnimNode(AnimNode&& other) noexcept;
    AnimNode& operator=(AnimNode&& other) noexcept;

    bool IsActive() const { return animator_ != nullptr; }
    Animator* GetAnimator() const { return animator_; }
    // Removes the node from its animator without completing it.
    void Stop();

    // Animator used when a node starts without an explicit one (nullptr = Animator::Current()).
    void SetPreferredAnimator(Animator* animator) { preferred_ = animator; }

protected:
    // Links the node into `animator` (or the preferred / current one). No-op when already active.
    void Start(Animator* animator = nullptr);

    // Advances the animation by dt seconds. Return false when finished.
    virtual bool Advance(float dt) = 0;
    // Called after the node was unlinked because Advance() returned false (may restart it).
    virtual void OnFinished() {}

private:
    friend class Animator;
    void ReplaceWith(AnimNode& other);

    Animator* animator_ = nullptr;
    Animator* preferred_ = nullptr;
    AnimNode* prev_ = nullptr;
    AnimNode* next_ = nullptr;
};

// ---------------------------------------------------------------------------
// Animator: ticks a list of running nodes once per frame.
//
// A ui::Context owns one and makes it current while it dispatches input,
// updates and renders, so widgets' animations land there automatically.
// Animations started outside any context go to Animator::Global(), which one
// live Context ticks as well (the first one created; when it is destroyed, the oldest remaining one
// takes over). Animators are not thread-safe: use them on the UI thread.
// ---------------------------------------------------------------------------
class Animator : NonCopyable {
public:
    Animator() = default;
    ~Animator();

    // Process-wide fallback animator.
    static Animator& Global();
    // Animator new animations attach to (the innermost Scope, else Global()).
    static Animator& Current();

    // Makes `animator` current for the lifetime of the scope (nestable, per thread).
    class Scope : NonCopyable {
    public:
        explicit Scope(Animator& animator);
        ~Scope();

    private:
        Animator* previous_;
    };

    // Advances all active nodes. Nodes may start, stop or destroy other nodes from
    // inside callbacks; nodes started during a tick begin advancing next tick.
    void Tick(float dt);

    bool HasActive() const { return head_ != nullptr; }
    size_t ActiveCount() const { return count_; }
    void StopAll();

    // Global time multiplier (slow motion for debugging animations).
    float timeScale = 1.0f;

private:
    friend class AnimNode;
    void Link(AnimNode* node);
    void Unlink(AnimNode* node);

    AnimNode* head_ = nullptr;
    AnimNode* iterNext_ = nullptr;
    size_t count_ = 0;
    bool ticking_ = false;
};

} // namespace ideX
