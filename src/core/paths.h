// ============================================================================
//  paths.h — 运行时路径解析
//
//  为什么需要它：游戏可能从任意工作目录启动（双击 EXE、从安装目录启动、
//  开发时从 build/ 启动），所以资源路径不能依赖「当前工作目录」，
//  必须以 EXE 自身位置为锚点去找 assets/。
// ============================================================================
#pragma once
#include <string>

namespace bt {
namespace paths {

// ---- UTF-8 <-> UTF-16（Windows 宽字符 API 需要；中文路径必须转，否则文件名会乱码）----
std::wstring toWide(const std::string &utf8);
std::string  toUtf8(const std::wstring &wide);

// EXE 所在目录（UTF-8，不含结尾分隔符）。失败返回空串。
std::string exeDir();

// 资源根目录：依次探测 <exeDir>/assets、<exeDir>/../assets、<exeDir>/../../assets、
// <cwd>/assets；命中即返回。都没命中则返回 <exeDir>/assets（便于日志看出找过哪儿）。
std::string assetRoot();

// 在资源根下解析相对路径；文件存在则返回可用路径，否则返回约定路径（供报错显示）。
std::string resolveAsset(const std::string &relative);

bool fileExists(const std::string &utf8Path);
bool dirExists(const std::string &utf8Path);

// 拼接（自动补分隔符，统一用 '/'）
std::string join(const std::string &a, const std::string &b);

// 取所在目录（无分隔符则返回空串）
std::string dirName(const std::string &path);

} // namespace paths
} // namespace bt
