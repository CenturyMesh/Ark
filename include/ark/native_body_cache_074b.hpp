#pragma once
#include "ark/json.hpp"
#include <cstddef>
namespace ark {
arkjson::Value nativeBodyCacheInfo074B();
void clearNativeBodyCache074B() noexcept;
// 090B: releases least recently used entries until `amount` accounted bytes
// left the memo; returns the accounted bytes released. Process-wide, thread-safe.
std::size_t releaseNativeBodyCache090B(std::size_t amount) noexcept;
}
