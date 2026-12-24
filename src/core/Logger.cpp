#include "Logger.hpp"

#include <Arduino.h>
#include <cstdarg>
#include <cstdio>

namespace krax {

static char levelChar(LogLevel lvl) {
    switch (lvl) {
        case LogLevel::Error: return 'E';
        case LogLevel::Warn:  return 'W';
        case LogLevel::Info:  return 'I';
        case LogLevel::Debug: return 'D';
        default:              return '-';
    }
}

void Logger::log(LogLevel lvl, const char* tag, const char* fmt, ...) {
    if (static_cast<uint8_t>(lvl) > KRAX_LOG_LEVEL || lvl == LogLevel::Off) {
        return;
    }
    if (!Serial) {
        return;
    }

    char text[96];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);

    Serial.printf("[%7lu][%c][%s] %s\r\n",
                  static_cast<unsigned long>(millis()),
                  levelChar(lvl),
                  tag ? tag : "-",
                  text);
}

} // namespace krax
