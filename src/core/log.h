// ============================================================================
//  log.h — 极简日志（控制台 + 可选落盘）
//  说明：日志文案一律使用 ASCII，避免控制台代码页（GBK）与 UTF-8 冲突导致乱码。
// ============================================================================
#pragma once
#include <cstdio>
#include <cstdarg>

namespace bt {

enum class LogLevel { Info, Warn, Error };

inline void logPrint(LogLevel lv, const char *fmt, ...) {
    const char *tag = (lv == LogLevel::Info)  ? "[INFO]"
                    : (lv == LogLevel::Warn)  ? "[WARN]"
                                              : "[ERR ]";
    std::printf("%s ", tag);
    va_list ap;
    va_start(ap, fmt);
    std::vprintf(fmt, ap);
    va_end(ap);
    std::printf("\n");
    std::fflush(stdout);
}

} // namespace bt

#define BT_INFO(...) ::bt::logPrint(::bt::LogLevel::Info,  __VA_ARGS__)
#define BT_WARN(...) ::bt::logPrint(::bt::LogLevel::Warn,  __VA_ARGS__)
#define BT_ERR(...)  ::bt::logPrint(::bt::LogLevel::Error, __VA_ARGS__)
