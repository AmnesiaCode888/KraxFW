#pragma once

#include "BoardConfig.hpp"
#include <cstdint>

namespace krax {

enum class LogLevel : uint8_t {
    Off = 0,
    Error = 1,
    Warn = 2,
    Info = 3,
    Debug = 4,
};

// Zero-RAM serial logger (removed unread 844B SPSC ring buffer that raced with NimBLE task).
class Logger {
public:
    static void log(LogLevel lvl, const char* tag, const char* fmt, ...)
        __attribute__((format(printf, 3, 4)));
};

} // namespace krax

#if KRAX_LOG_LEVEL >= 1
#define KRAX_LOGE(tag, fmt, ...) ::krax::Logger::log(::krax::LogLevel::Error, tag, fmt, ##__VA_ARGS__)
#else
#define KRAX_LOGE(tag, fmt, ...) ((void)0)
#endif

#if KRAX_LOG_LEVEL >= 2
#define KRAX_LOGW(tag, fmt, ...) ::krax::Logger::log(::krax::LogLevel::Warn, tag, fmt, ##__VA_ARGS__)
#else
#define KRAX_LOGW(tag, fmt, ...) ((void)0)
#endif

#if KRAX_LOG_LEVEL >= 3
#define KRAX_LOGI(tag, fmt, ...) ::krax::Logger::log(::krax::LogLevel::Info, tag, fmt, ##__VA_ARGS__)
#else
#define KRAX_LOGI(tag, fmt, ...) ((void)0)
#endif

#if KRAX_LOG_LEVEL >= 4
#define KRAX_LOGD(tag, fmt, ...) ::krax::Logger::log(::krax::LogLevel::Debug, tag, fmt, ##__VA_ARGS__)
#else
#define KRAX_LOGD(tag, fmt, ...) ((void)0)
#endif
