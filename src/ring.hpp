#pragma once
// A double-ended queue of fixed capacity in one block of memory. std::deque keeps large elements
// in many small blocks, which makes indexing them slow.
#include <cstddef>
#include <vector>

template <class T>
class Ring {
    std::vector<T> slots_;
    size_t mask_ = 0, head_ = 0, size_ = 0;
public:
    explicit Ring(size_t capacity) {
        size_t n = 1;
        while (n < capacity) n *= 2;          // a power of two, so wrapping is a mask
        slots_.resize(n);
        mask_ = n - 1;
    }
    size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    T& operator[](size_t i) { return slots_[(head_ + i) & mask_]; }
    const T& operator[](size_t i) const { return slots_[(head_ + i) & mask_]; }
    T& front() { return (*this)[0]; }
    const T& front() const { return (*this)[0]; }
    T& back() { return (*this)[size_ - 1]; }
    const T& back() const { return (*this)[size_ - 1]; }
    void push_back(const T& v) { (*this)[size_++] = v; }    // the caller keeps within capacity
    void pop_back() { --size_; }
    void pop_front() { head_ = (head_ + 1) & mask_; --size_; }
    void clear() { size_ = 0; }
};
