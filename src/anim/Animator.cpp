#include "ideX/anim/Animator.h"

namespace ideX {
namespace {
thread_local Animator* t_current = nullptr;
} // namespace

// ---------------------------------------------------------------------------
// AnimNode
// ---------------------------------------------------------------------------
AnimNode::~AnimNode() { Stop(); }

AnimNode::AnimNode(AnimNode&& other) noexcept : preferred_(other.preferred_) {
    if (other.animator_) other.ReplaceWith(*this);
}

AnimNode& AnimNode::operator=(AnimNode&& other) noexcept {
    if (this != &other) {
        Stop();
        preferred_ = other.preferred_;
        if (other.animator_) other.ReplaceWith(*this);
    }
    return *this;
}

void AnimNode::Start(Animator* animator) {
    if (animator_) return;
    Animator* a = animator ? animator : (preferred_ ? preferred_ : &Animator::Current());
    a->Link(this);
}

void AnimNode::Stop() {
    if (animator_) animator_->Unlink(this);
}

// Puts `other` into this node's slot in the list (used by moves).
void AnimNode::ReplaceWith(AnimNode& other) {
    Animator* a = animator_;
    other.animator_ = a;
    other.prev_ = prev_;
    other.next_ = next_;
    if (prev_) prev_->next_ = &other; else a->head_ = &other;
    if (next_) next_->prev_ = &other;
    if (a->iterNext_ == this) a->iterNext_ = &other;
    animator_ = nullptr;
    prev_ = next_ = nullptr;
}

// ---------------------------------------------------------------------------
// Animator
// ---------------------------------------------------------------------------
Animator::~Animator() {
    if (t_current == this) t_current = nullptr;
    StopAll();
}

Animator& Animator::Global() {
    static Animator global;
    return global;
}

Animator& Animator::Current() { return t_current ? *t_current : Global(); }

Animator::Scope::Scope(Animator& animator) : previous_(t_current) { t_current = &animator; }
Animator::Scope::~Scope() { t_current = previous_; }

void Animator::Link(AnimNode* node) {
    // New nodes go to the head: a tick in progress walks forward, so they start next tick.
    node->animator_ = this;
    node->prev_ = nullptr;
    node->next_ = head_;
    if (head_) head_->prev_ = node;
    head_ = node;
    ++count_;
}

void Animator::Unlink(AnimNode* node) {
    if (iterNext_ == node) iterNext_ = node->next_;
    if (node->prev_) node->prev_->next_ = node->next_; else head_ = node->next_;
    if (node->next_) node->next_->prev_ = node->prev_;
    node->animator_ = nullptr;
    node->prev_ = node->next_ = nullptr;
    --count_;
}

void Animator::Tick(float dt) {
    dt *= timeScale;
    if (dt < 0.0f) dt = 0.0f;
    // Nested ticks (a callback ticking the same animator) are ignored.
    if (ticking_) return;
    ticking_ = true;
    Scope scope(*this);
    AnimNode* node = head_;
    while (node) {
        // Remember the successor; Unlink() keeps it valid when callbacks remove nodes.
        iterNext_ = node->next_;
        if (!node->Advance(dt)) {
            if (node->animator_ == this) Unlink(node);
            node->OnFinished();  // may restart or destroy the node
        }
        node = iterNext_;
    }
    iterNext_ = nullptr;
    ticking_ = false;
}

void Animator::StopAll() {
    while (head_) Unlink(head_);
}

} // namespace ideX
