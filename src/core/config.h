// ============================================================================
//  config.h — 玩家设置持久化
//  路径：%APPDATA%/<BT_PROJECT_ID>/config.ini
//  注意：配置文件放在用户目录而不是安装目录 —— 安装目录可能只读，
//        且卸载/覆盖安装不应丢掉玩家的设置。
// ============================================================================
#pragma once

namespace bt {

struct GameSettings {
    float brightness = 1.00f;   // 0.60 ~ 1.60，1.0 = 原始亮度
    float volume     = 0.70f;   // 0.00 ~ 1.00，0 = 静音
};

namespace config {

// 配置文件绝对路径；buf 不够时返回 false
bool filePath(char *buf, int n);

// 读取；文件不存在时保留默认值并返回 false
bool load(GameSettings &s);

// 写回（目录不存在会自动创建）
bool save(const GameSettings &s);

} // namespace config
} // namespace bt
