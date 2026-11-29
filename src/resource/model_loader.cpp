// ============================================================================
//  model_loader.cpp — 模型导入封装层实现
// ============================================================================
#include "model_loader.h"
#include "../core/log.h"
#include "../core/paths.h"

#include <assimp/cimport.h>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/material.h>

namespace bt {

namespace {

// 导入后处理：统一成「三角形 + 有法线 + 顶点去重 + GL 朝向的 UV」
const unsigned int kImportFlags =
    aiProcess_Triangulate |
    aiProcess_JoinIdenticalVertices |
    aiProcess_GenNormals |
    // UV 的 V 轴：模型格式里 V 朝上，而 GL 贴图原点在左上（图像第一行），
    // 因此必须翻一次。若将来接入的贴图上下颠倒，第一处要改的就是这个标志。
    aiProcess_FlipUVs;

// Assimp 用行主序（a1..d4 就是第 0..3 行），本工程 Mat4 是列主序 m[col*4+row]
Mat4 toMat4(const aiMatrix4x4 &m) {
    Mat4 r;
    const float *s = &m.a1;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            r.m[col * 4 + row] = s[row * 4 + col];
    return r;
}

std::string extensionOf(const std::string &path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return "unknown";
    return path.substr(dot + 1);
}

void readMaterial(const aiScene *scene, unsigned int index, Model &out) {
    if (!scene || index >= scene->mNumMaterials) return;
    const aiMaterial *mat = scene->mMaterials[index];
    if (!mat) return;

    aiColor4D c;
    if (aiGetMaterialColor(mat, AI_MATKEY_BASE_COLOR, &c) == AI_SUCCESS)
        out.baseColor = Vec3(c.r, c.g, c.b);
    else if (aiGetMaterialColor(mat, AI_MATKEY_COLOR_DIFFUSE, &c) == AI_SUCCESS)
        out.baseColor = Vec3(c.r, c.g, c.b);

    float f = 0.0f;
    if (aiGetMaterialFloat(mat, AI_MATKEY_METALLIC_FACTOR, &f) == AI_SUCCESS)
        out.metallic = f;
    if (aiGetMaterialFloat(mat, AI_MATKEY_ROUGHNESS_FACTOR, &f) == AI_SUCCESS)
        out.roughness = f;

    aiString s;
    bool have = false;
    if (aiGetMaterialString(mat, AI_MATKEY_TEXTURE(aiTextureType_BASE_COLOR, 0), &s) == AI_SUCCESS)
        have = true;
    else if (aiGetMaterialString(mat, AI_MATKEY_TEXTURE(aiTextureType_DIFFUSE, 0), &s) == AI_SUCCESS)
        have = true;

    if (!have || s.length == 0) return;

    const std::string ref(s.data, s.length);
    if (!ref.empty() && ref[0] == '*') {
        // "*0" 形式 = 贴图内嵌在 glb 里，当前未实现解包
        BT_WARN("model: embedded texture '%s' not supported yet (export as .gltf + external image)", ref.c_str());
        return;
    }
    // 贴图路径相对「模型文件所在目录」，不是相对工作目录
    out.diffuseTexture = paths::join(paths::dirName(out.sourcePath), ref);
}

void collectMesh(const aiMesh *mesh, const Mat4 &xform, Model &out) {
    if (!mesh || mesh->mNumVertices == 0) return;
    // 只收三角面（多余的点/线图元跳过）
    if (mesh->mPrimitiveTypes != 0 && !(mesh->mPrimitiveTypes & aiPrimitiveType_TRIANGLE)) return;
    if (mesh->mNumFaces == 0) return;

    const unsigned int base = static_cast<unsigned int>(out.vertices.size());
    out.vertices.reserve(out.vertices.size() + mesh->mNumVertices);

    for (unsigned int i = 0; i < mesh->mNumVertices; ++i) {
        ModelVertex v;
        const aiVector3D &p = mesh->mVertices[i];
        v.pos = xform.transformPoint(Vec3(p.x, p.y, p.z));

        if (mesh->mNormals) {
            const aiVector3D &n = mesh->mNormals[i];
            v.normal = xform.transformDirection(Vec3(n.x, n.y, n.z)).normalized();
        }
        if (mesh->mTextureCoords[0]) {
            v.u = mesh->mTextureCoords[0][i].x;
            v.v = mesh->mTextureCoords[0][i].y;
        }
        out.vertices.push_back(v);
    }

    out.indices.reserve(out.indices.size() + static_cast<size_t>(mesh->mNumFaces) * 3);
    for (unsigned int f = 0; f < mesh->mNumFaces; ++f) {
        const aiFace &face = mesh->mFaces[f];
        if (face.mNumIndices < 3) continue;
        for (unsigned int k = 2; k < face.mNumIndices; ++k) {   // 扇形三角化
            out.indices.push_back(base + face.mIndices[0]);
            out.indices.push_back(base + face.mIndices[k - 1]);
            out.indices.push_back(base + face.mIndices[k]);
        }
    }
}

void walk(const aiScene *scene, const aiNode *node, const Mat4 &parent,
          Model &out, std::vector<unsigned int> &usedMaterials) {
    if (!node) return;
    const Mat4 xform = parent * toMat4(node->mTransformation);

    for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
        const unsigned int mi = node->mMeshes[i];
        if (mi >= scene->mNumMeshes) continue;
        const aiMesh *mesh = scene->mMeshes[mi];

        bool seen = false;
        for (unsigned int m : usedMaterials)
            if (m == mesh->mMaterialIndex) { seen = true; break; }
        if (!seen) usedMaterials.push_back(mesh->mMaterialIndex);

        collectMesh(mesh, xform, out);
    }
    for (unsigned int c = 0; c < node->mNumChildren; ++c)
        walk(scene, node->mChildren[c], xform, out, usedMaterials);
}

bool finishScene(const aiScene *scene, const std::string &logicalName, Model &out) {
    std::vector<unsigned int> usedMaterials;
    walk(scene, scene->mRootNode, Mat4(), out, usedMaterials);

    if (out.vertices.empty() || out.indices.size() < 3) {
        BT_ERR("model: '%s' contains no triangle geometry", logicalName.c_str());
        aiReleaseImport(scene);
        return false;
    }

    // 材质：当前道具按「单材质」处理，取第一个被用到的
    if (!usedMaterials.empty()) readMaterial(scene, usedMaterials[0], out);
    if (usedMaterials.size() > 1)
        BT_WARN("model: %d materials found, only the first is used", static_cast<int>(usedMaterials.size()));

    aiReleaseImport(scene);

    // 包围盒
    out.boundsMin = Vec3( 1e30f,  1e30f,  1e30f);
    out.boundsMax = Vec3(-1e30f, -1e30f, -1e30f);
    for (const ModelVertex &v : out.vertices) {
        if (v.pos.x < out.boundsMin.x) out.boundsMin.x = v.pos.x;
        if (v.pos.y < out.boundsMin.y) out.boundsMin.y = v.pos.y;
        if (v.pos.z < out.boundsMin.z) out.boundsMin.z = v.pos.z;
        if (v.pos.x > out.boundsMax.x) out.boundsMax.x = v.pos.x;
        if (v.pos.y > out.boundsMax.y) out.boundsMax.y = v.pos.y;
        if (v.pos.z > out.boundsMax.z) out.boundsMax.z = v.pos.z;
    }

    out.meshKind = extensionOf(logicalName);
    out.ok = true;

    const Vec3 sz = out.size();
    BT_INFO("model '%s': %d verts, %d tris, bbox %.2f x %.2f x %.2f m",
            logicalName.c_str(), static_cast<int>(out.vertices.size()),
            out.triangleCount(), sz.x, sz.y, sz.z);
    BT_INFO("model baseColor=(%.2f %.2f %.2f) metallic=%.2f roughness=%.2f",
            out.baseColor.x, out.baseColor.y, out.baseColor.z, out.metallic, out.roughness);
    if (!out.diffuseTexture.empty()) {
        const bool havePlain = paths::fileExists(out.diffuseTexture);
        const bool haveEnc = paths::fileExists(paths::resolveAsset(out.diffuseTexture + ".bta"));
        if (havePlain || haveEnc)
            BT_INFO("model diffuse map: %s", out.diffuseTexture.c_str());
        else
            BT_WARN("model diffuse map MISSING: %s", out.diffuseTexture.c_str());
    } else if (out.meshKind == "glb" || out.meshKind == "gltf") {
        // 树等资产故意导出成「只带几何」的 glTF，贴图由引擎侧覆盖；不算缺素材
        BT_INFO("model has no diffuse texture (geometry-only %s, texture supplied by caller)",
                out.meshKind.c_str());
    } else {
        BT_WARN("model has no diffuse texture reference (will use flat tint + lighting)");
    }
    return true;
}

} // namespace

bool loadModel(const std::string &path, Model &out) {
    out = Model{};
    out.sourcePath = path;

    if (!paths::fileExists(path)) {
        BT_ERR("model: file not found: %s", path.c_str());
        return false;
    }

    const aiScene *scene = aiImportFile(path.c_str(), kImportFlags);
    if (!scene) {
        BT_ERR("model: assimp import failed for '%s': %s", path.c_str(), aiGetErrorString());
        return false;
    }
    return finishScene(scene, path, out);
}

bool loadModelFromMemory(const std::string &logicalName,
                         const std::vector<unsigned char> &data,
                         Model &out) {
    out = Model{};
    out.sourcePath = logicalName;

    if (data.empty() || data.size() > 0xffffffffu) {
        BT_ERR("model: invalid memory asset size: %s", logicalName.c_str());
        return false;
    }

    const std::string hint = extensionOf(logicalName);
    const aiScene *scene = aiImportFileFromMemory(
        reinterpret_cast<const char *>(data.data()),
        static_cast<unsigned int>(data.size()), kImportFlags, hint.c_str());
    if (!scene) {
        BT_ERR("model: assimp memory import failed for '%s': %s",
               logicalName.c_str(), aiGetErrorString());
        return false;
    }
    return finishScene(scene, logicalName, out);
}

} // namespace bt
