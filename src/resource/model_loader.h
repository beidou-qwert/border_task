// ============================================================================
//  model_loader.h — 模型导入封装层（Assimp wrapper）
//
//  《技术架构设计文档》九、第三方库清单：Assimp 负责模型加载，
//  并规定「third_party 中的第三方库不直接修改，如需适配仅在封装层进行」。
//  本文件即该封装层 —— 引擎其它部分只认 Model，不认 Assimp 类型。
//
//  只使用 Assimp 的 C 接口（aiImportFile / aiReleaseImport）：
//  本工程主程序是 -static 链接的，而 assimp 是动态库、带自己的一份
//  libstdc++；走 C 边界可以避免 C++ 对象跨 DLL 传递带来的 ABI 隐患。
// ============================================================================
#pragma once
#include <string>
#include <vector>
#include "../core/math3d.h"

namespace bt {

// 与 GPU 顶点布局一致（8 float：pos + normal + uv）
struct ModelVertex {
    Vec3  pos;
    Vec3  normal;
    float u = 0.0f;
    float v = 0.0f;
};

struct Model {
    std::vector<ModelVertex>  vertices;
    std::vector<unsigned int> indices;

    Vec3  boundsMin, boundsMax;
    Vec3  baseColor  = Vec3(0.72f, 0.70f, 0.68f);   // glTF baseColorFactor / MTL Kd
    float metallic   = 0.0f;
    float roughness  = 1.0f;

    std::string diffuseTexture;   // 已按模型文件目录解析好的路径；空 = 模型未引用贴图
    std::string sourcePath;
    std::string meshKind;         // 例如 "glTF2" / "obj"，仅用于日志

    bool ok = false;

    Vec3 size()   const { return boundsMax - boundsMin; }
    Vec3 center() const { return (boundsMin + boundsMax) * 0.5f; }
    int  triangleCount() const { return static_cast<int>(indices.size() / 3); }
};

// 导入任意 Assimp 支持的格式（glTF / glb / OBJ / FBX / DAE …）
bool loadModel(const std::string &path, Model &out);

// 从内存导入（用于落盘加密资源；logicalName 只用于日志和扩展名判定）
bool loadModelFromMemory(const std::string &logicalName,
                         const std::vector<unsigned char> &data,
                         Model &out);

} // namespace bt
