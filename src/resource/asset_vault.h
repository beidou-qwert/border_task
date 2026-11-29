// ============================================================================
//  asset_vault.h — 落盘加密资源的运行时读取
//
//  发布版资源以 .bta 形式落盘（AES-256-GCM），只有本模块会在内存里解密；
//  解密结果交给 Assimp / GDI+，不写任何临时文件。
//
//  开发模式：如果 .bta 不存在，会回退读取同名明文资源，方便直接改模型。
// ============================================================================
#pragma once
#include <string>
#include <vector>

namespace bt {
namespace vault {

// 读取逻辑资源（相对 assets/ 的路径，例如
// "normalized/models/grassland/tree_leaves.glb"）。
// 先尝试 <path>.bta；不存在时回退 <path> 明文（仅开发用）。
bool read(const std::string &logicalPath, std::vector<unsigned char> &out);

} // namespace vault
} // namespace bt
