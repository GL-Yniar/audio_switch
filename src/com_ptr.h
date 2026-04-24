#pragma once

// ============================================================
// COM smart pointer — RAII wrapper for COM interfaces
// ============================================================
template<typename T>
class ComPtr {
    T* p_ = nullptr;
public:
    ComPtr() noexcept = default;
    ~ComPtr() { if (p_) p_->Release(); }
    T* operator->() const { return p_; }
    T& operator* () const { return *p_; }
    T** operator& () { return &p_; }
    T* Get() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    void Release() { if (p_) { p_->Release(); p_ = nullptr; } }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
};
