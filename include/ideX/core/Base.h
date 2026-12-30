#pragma once

#if (defined(_MSVC_LANG) && _MSVC_LANG < 202002L) || (!defined(_MSVC_LANG) && __cplusplus < 202002L)
#error "ideX requires C++20 or newer. Enable /std:c++20 or -std=c++20 in the consuming target."
#endif

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <memory>

#define IX_ASSERT(expr) assert(expr)

namespace ideX {

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

// Non-copyable helper for resource-owning classes.
struct NonCopyable {
    NonCopyable() = default;
    NonCopyable(const NonCopyable&) = delete;
    NonCopyable& operator=(const NonCopyable&) = delete;
};

} // namespace ideX
