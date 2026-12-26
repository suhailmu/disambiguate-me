// A vector that keeps its first N values inside itself. It never gives memory back while it lives, and
// `append` must not get a part of the vector itself.
#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace core {

template <class T, uint32_t N>
class Small {
    T* data_;
    uint32_t size_ = 0, room_ = N;
    alignas(T) unsigned char inside_[N * sizeof(T)];

    T* inside() { return reinterpret_cast<T*>(inside_); }
    void drop() {
        std::destroy_n(data_, size_);
        if (spilled()) std::allocator<T>().deallocate(data_, room_);
    }
    void take(Small& other) {
        size_ = other.size_;
        if (other.spilled()) {
            data_ = other.data_, room_ = other.room_;
            other.data_ = other.inside(), other.room_ = N;
        } else {
            data_ = inside(), room_ = N;
            std::uninitialized_move_n(other.data_, size_, data_);
            std::destroy_n(other.data_, size_);
        }
        other.size_ = 0;
    }
    void grow(size_t least) {
        static_assert(std::is_nothrow_move_constructible_v<T>, "a move that fails halfway would lose values");
        size_t room = room_ * size_t{2} > least ? room_ * size_t{2} : least;
        if (room > UINT32_MAX) throw std::bad_alloc();
        T* now = std::allocator<T>().allocate(room);
        std::uninitialized_move_n(data_, size_, now);
        std::destroy_n(data_, size_);
        if (spilled()) std::allocator<T>().deallocate(data_, room_);
        data_ = now, room_ = static_cast<uint32_t>(room);
    }

public:
    Small() : data_(inside()) {}
    Small(size_t n, T value) : Small() {
        while (n-- > 0) push_back(value);
    }
    template <class It>
    Small(It from, It to) : Small() { append(from, to); }
    Small(const Small& other) : Small() { append(other.begin(), other.end()); }
    Small(Small&& other) noexcept { take(other); }
    Small& operator=(Small other) noexcept {
        drop();
        take(other);
        return *this;
    }
    ~Small() { drop(); }

    void push_back(T value) {
        if (size_ == room_) grow(size_ + size_t{1});
        new (data_ + size_) T(std::move(value));
        ++size_;
    }
    template <class It>
    void append(It from, It to) {
        for (; from != to; ++from) push_back(*from);
    }
    void pop_back() { data_[--size_].~T(); }
    void truncate(size_t n) {
        while (size_ > n) pop_back();
    }
    void clear() { truncate(0); }
    void insert_front(T value) {
        push_back(std::move(value));
        for (size_t i = size_ - 1; i > 0; --i) std::swap(data_[i], data_[i - 1]);
    }
    void erase_front(size_t n = 1) {
        for (size_t i = n; i < size_; ++i) data_[i - n] = std::move(data_[i]);
        truncate(size_ - n);
    }

    bool spilled() const { return data_ != reinterpret_cast<const T*>(inside_); }
    size_t size() const { return size_; }
    size_t room() const { return room_; }
    bool empty() const { return size_ == 0; }
    T& operator[](size_t i) { return data_[i]; }
    const T& operator[](size_t i) const { return data_[i]; }
    T& back() { return data_[size_ - 1]; }
    const T& back() const { return data_[size_ - 1]; }
    T* begin() { return data_; }
    T* end() { return data_ + size_; }
    const T* begin() const { return data_; }
    const T* end() const { return data_ + size_; }
    const T* data() const { return data_; }
    // The memory outside the vector itself.
    size_t bytes() const { return spilled() ? room_ * sizeof(T) : 0; }
};

}  // namespace core
