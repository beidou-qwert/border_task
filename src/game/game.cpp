// ============================================================================
//  game.cpp — 场景装配与更新
// ============================================================================
#include "game.h"
#include "../core/log.h"
#include "../core/paths.h"
#include "../resource/asset_vault.h"
#include "../resource/image_loader.h"
#include "../resource/model_loader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace bt {

namespace {

// 敌人配色：按状态区分，方便肉眼确认 AI 确实在跑
const Vec3 kEnemyIdle   (0.45f, 0.46f, 0.50f);
const Vec3 kEnemyChase  (0.90f, 0.48f, 0.10f);
const Vec3 kEnemyAttack (0.95f, 0.16f, 0.12f);

} // namespace

bool Game::init() {
    m_physics.setGravity(-22.0f);
    m_physics.clear();

    m_world.build(m_physics);
    m_player.spawn(m_world.playerSpawn());

    m_enemies.clear();
    const std::vector<Vec3> &spawns = m_world.enemySpawns();
    for (size_t i = 0; i < spawns.size(); ++i) {
        Enemy e;
        e.spawn(spawns[i], static_cast<int>(i));
        m_enemies.push_back(e);
    }

    m_textures.reserve(16);
    m_batches.reserve(4);
    loadProps();

    // 工厂套件是静态场景：把所有摆放实例烘成少量静态网格，整帧只画几次。
    // 失败时保留每资产网格作为回退，保证不出现「模型全没了」。
    if (!buildStaticBatches()) {
        BT_WARN("static batching unavailable - falling back to per-instance draws");
    }

    {
        const Vec3 p = m_world.playerSpawn();
        BT_INFO("world '%s' ready: %d collision box(es), %d enemies, %d props (%d tris)",
                m_world.name(), m_physics.boxCount(), static_cast<int>(m_enemies.size()),
                propCount(), propTriangles());
        BT_INFO("player spawn: (%.2f, %.2f, %.2f)", p.x, p.y, p.z);
    }
    return true;
}

// ---------------------------------------------------------------------------
//  模型资产载入 / 摆放
//  工厂套件每个 OBJ 都是「1 单位 = 1 米」的模块件，共享一张 colormap.png。
// ---------------------------------------------------------------------------
int Game::addModelAsset(const std::string &relativePath,
                        const std::string &textureOverride,
                        bool alphaTest) {
    for (size_t i = 0; i < m_models.size(); ++i) {
        if (m_models[i].name == relativePath) return static_cast<int>(i);
    }

    // 资源以 .bta 落盘，只有这里在内存里解密；没有 .bta 时回退明文（开发模式）
    std::vector<unsigned char> bytes;
    if (!vault::read(relativePath, bytes)) return -1;

    Model model;
    if (!loadModelFromMemory(relativePath, bytes, model)) return -1;

    ModelAsset asset;
    asset.name = relativePath;
    asset.tint = model.baseColor;
    asset.alphaTest = alphaTest;
    asset.localMin = model.boundsMin;
    asset.localMax = model.boundsMax;
    asset.triangles = model.triangleCount();
    asset.vertices = std::move(model.vertices);
    asset.indices = std::move(model.indices);

    // 单模型网格保留为回退路径（静态合批失败时仍能正常显示）
    if (!asset.mesh.upload(asset.vertices, asset.indices)) {
        BT_ERR("props: mesh upload failed: %s", relativePath.c_str());
        return -1;
    }

    // 贴图：树 GLB 不带贴图，由 textureOverride 指定；地面也由引擎侧指定草地贴图
    if (!textureOverride.empty()) {
        asset.texture = acquireTexture(textureOverride);
        asset.tint = Vec3(1.0f, 1.0f, 1.0f);
    }
    if (asset.texture < 0) {
        asset.tint = Vec3(1.0f, 1.0f, 1.0f);   // 兜底贴图自带明暗，不再叠材质底色
        if (!ensureFallbackTexture()) {
            BT_ERR("props: procedural fallback texture creation failed");
            return -1;
        }
    }

    m_models.push_back(std::move(asset));
    return static_cast<int>(m_models.size()) - 1;
}

// ---------------------------------------------------------------------------
//  贴图共享：同一路径只解码/上传一次
// ---------------------------------------------------------------------------
int Game::acquireTexture(const std::string &logicalPath) {
    auto it = m_textureCache.find(logicalPath);
    if (it != m_textureCache.end()) return it->second;

    std::vector<unsigned char> bytes;
    if (!vault::read(logicalPath, bytes)) {
        BT_WARN("texture read failed, using fallback: %s", logicalPath.c_str());
        return -1;
    }

    ImageData img;
    if (!loadImageFromMemory(logicalPath, bytes, img)) {
        BT_WARN("texture load failed, using fallback: %s", logicalPath.c_str());
        return -1;
    }

    Texture2D tex;
    if (!tex.create(img.rgba.data(), img.width, img.height, true, true)) {
        BT_WARN("texture upload failed, using fallback: %s", logicalPath.c_str());
        return -1;
    }

    const int index = static_cast<int>(m_textures.size());
    m_textures.push_back(std::move(tex));
    m_textureCache[logicalPath] = index;
    BT_INFO("texture shared: %s (%dx%d, slot %d)", logicalPath.c_str(), img.width, img.height, index);
    return index;
}

bool Game::ensureFallbackTexture() {
    if (m_fallbackTexture.valid()) return true;
    return m_fallbackTexture.createProceduralRock(256);
}

int Game::placeProp(int assetIndex, const Vec3 &feet, float yawDeg,
                    const Vec3 &scale, bool solid, bool alignFeet) {
    if (assetIndex < 0 || assetIndex >= static_cast<int>(m_models.size())) return -1;

    const ModelAsset &asset = m_models[static_cast<size_t>(assetIndex)];
    const Mat4 pivot = alignFeet
        ? Mat4::translation(Vec3(-(asset.localMin.x + asset.localMax.x) * 0.5f,
                                 -asset.localMin.y,
                                 -(asset.localMin.z + asset.localMax.z) * 0.5f))
        : Mat4();

    const float kDeg2Rad = 3.14159265358979f / 180.0f;

    PropInstance inst;
    inst.asset = assetIndex;
    inst.model = Mat4::translation(feet) *
                 Mat4::rotationY(yawDeg * kDeg2Rad) *
                 Mat4::scaling(scale) * pivot;
    m_props.push_back(inst);

    if (solid) {
        // 碰撞：把局部包围盒 8 个角变换到世界空间再取 min/max。
        // 旋转后 AABB 会略微放大（轴对齐盒子包住斜置模型），Alpha 阶段可接受；
        // 最终物理交给 Bullet 时会换成凸包/网格碰撞。
        Vec3 wmin( 1e30f,  1e30f,  1e30f);
        Vec3 wmax(-1e30f, -1e30f, -1e30f);
        for (int ci = 0; ci < 8; ++ci) {
            const Vec3 corner((ci & 1) ? asset.localMax.x : asset.localMin.x,
                              (ci & 2) ? asset.localMax.y : asset.localMin.y,
                              (ci & 4) ? asset.localMax.z : asset.localMin.z);
            const Vec3 w = inst.model.transformPoint(corner);
            wmin.x = std::min(wmin.x, w.x);
            wmin.y = std::min(wmin.y, w.y);
            wmin.z = std::min(wmin.z, w.z);
            wmax.x = std::max(wmax.x, w.x);
            wmax.y = std::max(wmax.y, w.y);
            wmax.z = std::max(wmax.z, w.z);
        }
        m_physics.addBoxMinMax(wmin, wmax);
    }

    return static_cast<int>(m_props.size()) - 1;
}

// ---------------------------------------------------------------------------
//  场景装配：草地 + 蓝花楹树
//
//  工厂套件自 alpha0.2.6 起彻底不再加载；原先的厂房/货箱/机械/外墙全部移除。
//  场景只有：
//    · 200m × 200m 草地地面（贴图平铺）
//    · 一棵从 Blender 源模型导出的蓝花楹（trunk / branches / leaves 三个部件）
//    · 若干草簇（Grass.blend 的三个草对象）
//
//  Blender 4.4 的 .blend 无法被 Assimp 6 直接读取（BlenderDNA 版本差异），
//  所以树先用 bpy 4.4 离线转成 GLB；GLB 只带几何，贴图由引擎侧指定。
// ---------------------------------------------------------------------------
bool Game::loadProps() {
    const std::string dir = "normalized/models/grassland/";
    const std::string tex = dir + "textures/";

    const int ground   = addModelAsset(dir + "ground.glb", tex + "grass_ground.png");
    // 树的 GLB 不带贴图（导出时剥离了 4K 材质），这里按部件指定 512px 贴图
    const int trunk    = addModelAsset(dir + "tree_trunk.glb",    tex + "tree_trunk.png",    false);
    const int branches = addModelAsset(dir + "tree_branches.glb", tex + "tree_branches.png", false);
    const int leaves   = addModelAsset(dir + "tree_leaves.glb",   tex + "tree_leaves.png",   true);

    if (ground < 0 || trunk < 0 || branches < 0 || leaves < 0) {
        BT_ERR("props: grassland assets missing under %s", dir.c_str());
        return false;
    }

    // 地面压暗一点，避免草地贴图在阳光下过曝
    m_models[static_cast<size_t>(ground)].tint = Vec3(0.62f, 0.68f, 0.55f);

    const Vec3 one(1.0f, 1.0f, 1.0f);

    // 地面：200m 大平面，贴图平铺 40 次
    placeProp(ground, Vec3(0.0f, 0.0f, 0.0f), 0.0f, one, false);

    // 树：三个部件共享同一个根变换，不能各自按包围盒底部对齐
    const Vec3 treeFeet(0.0f, 0.0f, -4.0f);
    const Vec3 treeScale(0.5f, 0.5f, 0.5f);
    placeProp(trunk,    treeFeet, 0.0f, treeScale, false, false);
    placeProp(branches, treeFeet, 0.0f, treeScale, false, false);
    placeProp(leaves,   treeFeet, 0.0f, treeScale, false, false);

    // 树干碰撞：树高约 9.6m，只挡树干附近，不挡树冠
    m_physics.addBox(Vec3(0.0f, 3.0f, -4.0f), Vec3(0.9f, 3.0f, 0.9f));

    BT_INFO("props ready: %d model(s), %d instance(s), %d tris total, %d collision box(es)",
            static_cast<int>(m_models.size()), propCount(), propTriangles(),
            m_physics.boxCount());
    BT_INFO("grassland: textured ground + jacaranda tree");
    return true;
}

int Game::propTriangles() const {
    int total = 0;
    for (const PropInstance &p : m_props) {
        if (p.asset >= 0 && p.asset < static_cast<int>(m_models.size()))
            total += m_models[static_cast<size_t>(p.asset)].triangles;
    }
    return total;
}

// ---------------------------------------------------------------------------
//  静态合批：把 191 个摆放实例烘成「按贴图/材质分组」的少量大网格。
//
//  原来每个实例一次 draw call + 一次 program/VAO/uniform 绑定（约 191 次/帧），
//  工厂场景又全是静态的，所以可以在启动时把顶点变换到世界空间并合并：
//    - 同贴图、同 tint 的实例进同一组；
//    - 顶点法线按当前着色器的口径变换（uModel * n 后再归一化），画面口径不变；
//    - 索引整体加 base 偏移，保持三角形顺序。
//  合批后整帧只剩「每组 1 次」模型绘制，CPU 绑定开销从 191 次降到个位数。
// ---------------------------------------------------------------------------
bool Game::buildStaticBatches() {
    if (m_props.empty()) return false;

    struct Group {
        int  texture = -1;
        Vec3 tint = Vec3(1.0f, 1.0f, 1.0f);
        bool alphaTest = false;
        std::vector<ModelVertex>  verts;
        std::vector<unsigned int> idx;
    };

    const auto sameTint = [](const Vec3 &a, const Vec3 &b) {
        return std::fabs(a.x - b.x) < 1e-3f &&
               std::fabs(a.y - b.y) < 1e-3f &&
               std::fabs(a.z - b.z) < 1e-3f;
    };

    std::vector<Group> groups;
    groups.reserve(4);

    for (const PropInstance &p : m_props) {
        if (p.asset < 0 || p.asset >= static_cast<int>(m_models.size())) continue;
        const ModelAsset &a = m_models[static_cast<size_t>(p.asset)];

        Group *g = nullptr;
        for (Group &candidate : groups) {
            if (candidate.texture == a.texture && candidate.alphaTest == a.alphaTest &&
                sameTint(candidate.tint, a.tint)) {
                g = &candidate;
                break;
            }
        }
        if (!g) {
            groups.push_back(Group{});
            g = &groups.back();
            g->texture = a.texture;
            g->tint = a.tint;
            g->alphaTest = a.alphaTest;
        }

        const unsigned int base = static_cast<unsigned int>(g->verts.size());
        g->verts.reserve(g->verts.size() + a.vertices.size());
        g->idx.reserve(g->idx.size() + a.indices.size());

        for (const ModelVertex &v : a.vertices) {
            ModelVertex w = v;
            w.pos = p.model.transformPoint(v.pos);
            w.normal = p.model.transformDirection(v.normal).normalized();
            g->verts.push_back(w);
        }
        for (unsigned int index : a.indices) {
            g->idx.push_back(base + index);
        }
    }

    if (groups.empty()) return false;

    int totalVerts = 0;
    int totalTris  = 0;
    m_batches.reserve(groups.size());
    for (Group &g : groups) {
        StaticBatch batch;
        batch.texture = g.texture;
        batch.tint = g.tint;
        batch.alphaTest = g.alphaTest;
        batch.triangles = static_cast<int>(g.idx.size() / 3);

        if (!batch.mesh.upload(g.verts, g.idx)) {
            BT_ERR("static batch upload failed (%d verts, %d tris)",
                   static_cast<int>(g.verts.size()), batch.triangles);
            for (StaticBatch &done : m_batches) done.mesh.destroy();
            m_batches.clear();
            return false;
        }

        totalVerts += static_cast<int>(g.verts.size());
        totalTris  += batch.triangles;
        m_batches.push_back(std::move(batch));
    }

    BT_INFO("props batched: %d draw(s), %d verts, %d tris (from %d instances)",
            static_cast<int>(m_batches.size()), totalVerts, totalTris, propCount());
    return true;
}

void Game::shutdown() {
    m_props.clear();

    for (StaticBatch &b : m_batches) b.mesh.destroy();
    m_batches.clear();

    for (ModelAsset &a : m_models) a.mesh.destroy();
    m_models.clear();

    for (Texture2D &t : m_textures) t.destroy();
    m_textures.clear();
    m_textureCache.clear();
    m_fallbackTexture.destroy();

    Mesh::shutdownShared();
}

void Game::resetPlayer() {
    m_player.spawn(m_world.playerSpawn());
    BT_INFO("player reset to spawn (%.2f, %.2f, %.2f)",
            m_world.playerSpawn().x, m_world.playerSpawn().y, m_world.playerSpawn().z);
}

void Game::update(float dt, const Input &input) {
    m_time += dt;

    // ---------------- 玩家 ----------------
    m_player.update(dt, input, m_physics);
    const Vec3 playerFeet = m_player.feetPosition();

    // ---------------- 敌人 ----------------
    // 先算分离推力（避免重叠），再统一推进
    const float kSepRadius = 1.2f;
    for (size_t i = 0; i < m_enemies.size(); ++i) {
        Vec3 sep(0.0f, 0.0f, 0.0f);
        const Vec3 pi = m_enemies[i].feetPosition();

        for (size_t j = 0; j < m_enemies.size(); ++j) {
            if (i == j) continue;
            const Vec3 pj = m_enemies[j].feetPosition();
            Vec3 d = pi - pj;
            d.y = 0.0f;
            const float len = d.length();
            if (len > 1e-4f && len < kSepRadius) {
                const float w = (kSepRadius - len) / kSepRadius;   // 越近推力越强
                sep += d.normalized() * w;
            }
        }
        m_enemies[i].update(dt, playerFeet, sep, m_physics);
    }
}

GameStats Game::stats() const {
    GameStats s;
    s.enemyCount = static_cast<int>(m_enemies.size());
    s.playerFeet = m_player.feetPosition();
    s.playerSpeed = m_player.speedXZ();
    s.playerGrounded = m_player.grounded();
    s.nearestEnemyDist = 1e9f;

    for (const Enemy &e : m_enemies) {
        if (e.state() == EnemyState::Chase || e.state() == EnemyState::Attack) ++s.enemiesChasing;
        const float d = e.distanceTo(m_player.feetPosition());
        if (d < s.nearestEnemyDist) s.nearestEnemyDist = d;
    }
    if (s.enemyCount == 0) s.nearestEnemyDist = 0.0f;
    return s;
}

void Game::render(Renderer &renderer) {
    // ---------------- 敌人（低多边形人形占位体：腿 / 躯干 / 头）----------------
    for (const Enemy &e : m_enemies) {
        Vec3 color = kEnemyIdle;
        switch (e.state()) {
        case EnemyState::Chase:  color = kEnemyChase;  break;
        case EnemyState::Attack: color = kEnemyAttack; break;
        default: break;
        }

        const Vec3 f = e.feetPosition();

        // 双腿
        renderer.box(Vec3(f.x - 0.16f, f.y + 0.42f, f.z), Vec3(0.11f, 0.42f, 0.12f), color * 0.75f);
        renderer.box(Vec3(f.x + 0.16f, f.y + 0.42f, f.z), Vec3(0.11f, 0.42f, 0.12f), color * 0.75f);
        // 躯干
        renderer.box(Vec3(f.x, f.y + 1.10f, f.z), Vec3(0.32f, 0.28f, 0.20f), color);
        // 头
        renderer.box(Vec3(f.x, f.y + 1.58f, f.z), Vec3(0.19f, 0.19f, 0.19f), color * 1.15f);
    }

    // ---------------- 导入模型（走 Mesh 自己的着色器：平行光 + 半球环境光）----------------
    // 说明：图元批次在 endFrame 才提交，这里先画模型，深度测试会保证遮挡关系正确。
    //
    // 优先走静态合批：顶点已烘到世界空间，uModel 传单位矩阵，整帧每组只一次 draw。
    // 合批失败时退回「每实例一次」的旧路径，保证画面不缺失。
    if (!m_batches.empty()) {
        const Mat4 identity;
        for (const StaticBatch &b : m_batches) {
            const Texture2D *tex = (b.texture >= 0 && b.texture < static_cast<int>(m_textures.size()))
                                       ? &m_textures[static_cast<size_t>(b.texture)]
                                       : &m_fallbackTexture;
            b.mesh.draw(renderer.viewProj(), identity, tex, b.tint,
                        renderer.brightness(), m_lightDir, b.alphaTest);
            renderer.addDrawStats(b.triangles);
        }
    } else {
        for (const PropInstance &p : m_props) {
            if (p.asset < 0 || p.asset >= static_cast<int>(m_models.size())) continue;
            const ModelAsset &a = m_models[static_cast<size_t>(p.asset)];
            const Texture2D *tex = (a.texture >= 0 && a.texture < static_cast<int>(m_textures.size()))
                                       ? &m_textures[static_cast<size_t>(a.texture)]
                                       : &m_fallbackTexture;
            a.mesh.draw(renderer.viewProj(), p.model, tex, a.tint,
                        renderer.brightness(), m_lightDir, a.alphaTest);
            renderer.addDrawStats(a.triangles);
        }
    }
}

} // namespace bt
