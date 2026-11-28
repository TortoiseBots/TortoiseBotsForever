// The log surface the alt-guild host uses (the core's Log.h): the two packet parsers log a malformed packet once.
#pragma once

#include <utility>

namespace fakelog
{
template <typename... Args>
inline void Sink(Args&&... /*args*/) { }
}

#define TC_LOG_TRACE(category, ...) do { ::fakelog::Sink(category, __VA_ARGS__); } while (0)
#define TC_LOG_DEBUG(category, ...) do { ::fakelog::Sink(category, __VA_ARGS__); } while (0)
#define TC_LOG_INFO(category, ...) do { ::fakelog::Sink(category, __VA_ARGS__); } while (0)
#define TC_LOG_WARN(category, ...) do { ::fakelog::Sink(category, __VA_ARGS__); } while (0)
#define TC_LOG_ERROR(category, ...) do { ::fakelog::Sink(category, __VA_ARGS__); } while (0)
