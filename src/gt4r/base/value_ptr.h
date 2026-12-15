#pragma once

// An owned object that copies with its owner: a copy holds a copy of the object, and an assignment copies into the object
// already held (its address stays, so pointers to it held elsewhere stay good). For a state that is saved and put back
// whole (a replay's keyframes). T may be incomplete where the owner is declared; the owner's copy is then defined where T
// is complete.

#include <memory>
#include <utility>

namespace gt4r {

template <typename T>
class ValuePtr {
public:
    ValuePtr() = default;
    ValuePtr(std::nullptr_t) {}
    explicit ValuePtr(std::unique_ptr<T> p) : p_(std::move(p)) {}
    ValuePtr(const ValuePtr& o) : p_(o.p_ ? std::make_unique<T>(*o.p_) : nullptr) {}
    ValuePtr(ValuePtr&&) noexcept = default;
    ValuePtr& operator=(const ValuePtr& o) {
        if (this == &o) return *this;
        if (p_ && o.p_) *p_ = *o.p_;
        else p_ = o.p_ ? std::make_unique<T>(*o.p_) : nullptr;
        return *this;
    }
    ValuePtr& operator=(ValuePtr&&) noexcept = default;
    ValuePtr& operator=(std::unique_ptr<T> p) {
        p_ = std::move(p);
        return *this;
    }
    ValuePtr& operator=(std::nullptr_t) {
        p_.reset();
        return *this;
    }
    ~ValuePtr() = default;

    T* get() const { return p_.get(); }
    T& operator*() const { return *p_; }
    T* operator->() const { return p_.get(); }
    explicit operator bool() const { return p_ != nullptr; }
    void reset() { p_.reset(); }

private:
    std::unique_ptr<T> p_;
};

template <typename T> bool operator==(const ValuePtr<T>& p, std::nullptr_t) { return !p; }
template <typename T> bool operator!=(const ValuePtr<T>& p, std::nullptr_t) { return bool(p); }

} // namespace gt4r
