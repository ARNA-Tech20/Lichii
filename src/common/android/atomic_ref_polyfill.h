// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix: the NDK's libc++ has no std::atomic_ref yet. Android builds force-include this header
// (see the root CMakeLists.txt) so the arm64 paths that use it compile. It covers the operations
// the code base uses, on top of the compiler's __atomic builtins.

#pragma once

#ifdef __cplusplus
#include <atomic>
#include <type_traits>

#if !defined(__cpp_lib_atomic_ref)
namespace std {

template <typename T>
struct atomic_ref {
    static_assert(is_trivially_copyable_v<T>);
    explicit atomic_ref(T& object) noexcept : ptr{&object} {}
    atomic_ref(const atomic_ref&) noexcept = default;

    T load(memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_load_n(ptr, Convert(order));
    }
    void store(T desired, memory_order order = memory_order_seq_cst) const noexcept {
        __atomic_store_n(ptr, desired, Convert(order));
    }
    T exchange(T desired, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_exchange_n(ptr, desired, Convert(order));
    }
    bool compare_exchange_strong(T& expected, T desired,
                                 memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_compare_exchange_n(ptr, &expected, desired, false, Convert(order),
                                           Failure(order));
    }
    bool compare_exchange_weak(T& expected, T desired,
                               memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_compare_exchange_n(ptr, &expected, desired, true, Convert(order),
                                           Failure(order));
    }
    T fetch_add(T value, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_add(ptr, value, Convert(order));
    }
    T fetch_sub(T value, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_sub(ptr, value, Convert(order));
    }
    T fetch_or(T value, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_or(ptr, value, Convert(order));
    }
    T fetch_and(T value, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_and(ptr, value, Convert(order));
    }
    operator T() const noexcept {
        return load();
    }

private:
    static constexpr int Convert(memory_order order) noexcept {
        switch (order) {
        case memory_order_relaxed:
            return __ATOMIC_RELAXED;
        case memory_order_consume:
            return __ATOMIC_CONSUME;
        case memory_order_acquire:
            return __ATOMIC_ACQUIRE;
        case memory_order_release:
            return __ATOMIC_RELEASE;
        case memory_order_acq_rel:
            return __ATOMIC_ACQ_REL;
        default:
            return __ATOMIC_SEQ_CST;
        }
    }
    static constexpr int Failure(memory_order order) noexcept {
        switch (order) {
        case memory_order_release:
            return __ATOMIC_RELAXED;
        case memory_order_acq_rel:
            return __ATOMIC_ACQUIRE;
        default:
            return Convert(order);
        }
    }

    T* ptr;
};

} // namespace std
#endif
#endif
