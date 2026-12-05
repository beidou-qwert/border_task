// ============================================================================
//  asset_vault.h — 资源文件运行时读取
//
//  直接读取 assets/ 下的明文资源，不做任何加解密。
// ============================================================================
#pragma once
#include <string>
#include <vector>

namespace bt {
namespace vault {

// 读取逻辑资源（相对 assets/ 的路径，例如
// "normalized/models/grassland/tree_leaves.glb"）。
bool read(const std::string &logicalPath, std::vector<unsigned char> &out);

} // namespace vault
} // namespace bt
