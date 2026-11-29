// ============================================================================
//  log.h — 极简日志（控制台 + 可选落盘）
//  说明：日志文案一律使用 ASCII，避免控制台代码页（GBK）与 UTF-8 冲突导致乱码。
//
//  2026-11-29（alpha0.2.5）：主程序改为 Windows 子系统后，双击启动不再有控制台；
//  此时 stdout 可能不可用，日志可经 --log-file <路径> 同时写入文件，便于玩家反馈。
// ============================================================================
#pragma once
#include <cstdio>
#include <cstdarg>

namespace bt {

enum class LogLevel { Info, Warn, Error };

namespace detail {

// 可选的日志文件；nullptr = 只写标准输出
inline FILE *&logSink() {
    static FILE *sink = nullptr;
    return sink;
}

} // namespace detail

// 由 main 在解析完命令行后调用；传 nullptr 表示关闭落盘
inline void logSetFile(FILE *fp) { detail::logSink() = fp; }

inline void logPrint(LogLevel lv, const char *fmt, ...) {
    const char *tag = (lv == LogLevel::Info)  ? "[INFO]"
                    : (lv == LogLevel::Warn)  ? "[WARN]"
                                              : "[ERR ]";

    char body[4096];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    std::printf("%s %s\n", tag, body);
    std::fflush(stdout);

    if (FILE *fp = detail::logSink()) {
        std::fprintf(fp, "%s %s\n", tag, body);
        std::fflush(fp);
    }
}

} // namespace bt

#define BT_INFO(...) ::bt::logPrint(::bt::LogLevel::Info,  __VA_ARGS__)
#define BT_WARN(...) ::bt::logPrint(::bt::LogLevel::Warn,  __VA_ARGS__)
#define BT_ERR(...)  ::bt::logPrint(::bt::LogLevel::Error, __VA_ARGS__)
