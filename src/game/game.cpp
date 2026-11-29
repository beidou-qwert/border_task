// ============================================================================
//  game.cpp — 场景装配与更新
// ============================================================================
#include "game.h"
#include "../core/log.h"
#include "../core/paths.h"
#include "../resource/image_loader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace bt {

namespace {

const Vec3 kGroundColor (0.075f, 0.082f, 0.095f);
const Vec3 kGridColor   (0.150f, 0.165f, 0.190f);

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
int Game::addModelAsset(const std::string &relativePath) {
    for (size_t i = 0; i < m_models.size(); ++i) {
        if (m_models[i].name == relativePath) return static_cast<int>(i);
    }

    // 资源根以 EXE 位置为锚点解析，双击运行 / 从 build 目录运行都能找到
    const std::string fullPath = paths::resolveAsset(relativePath);

    Model model;
    if (!loadModel(fullPath, model)) return -1;

    ModelAsset asset;
    asset.name = relativePath;
    asset.tint = model.baseColor;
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

    // 漫反射贴图：套件共用 Textures/colormap.png。
    // 按路径缓存，16 个模块只解码、只上传一张纹理（原来会重复 16 次）。
    if (!model.diffuseTexture.empty()) {
        asset.texture = acquireTexture(model.diffuseTexture);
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
int Game::acquireTexture(const std::string &fullPath) {
    auto it = m_textureCache.find(fullPath);
    if (it != m_textureCache.end()) return it->second;

    ImageData img;
    if (!loadImage(fullPath, img)) {
        BT_WARN("texture load failed, using fallback: %s", fullPath.c_str());
        return -1;
    }

    Texture2D tex;
    if (!tex.create(img.rgba.data(), img.width, img.height, true, true)) {
        BT_WARN("texture upload failed, using fallback: %s", fullPath.c_str());
        return -1;
    }

    const int index = static_cast<int>(m_textures.size());
    m_textures.push_back(std::move(tex));
    m_textureCache[fullPath] = index;
    BT_INFO("texture shared: %s (%dx%d, slot %d)", fullPath.c_str(), img.width, img.height, index);
    return index;
}

bool Game::ensureFallbackTexture() {
    if (m_fallbackTexture.valid()) return true;
    return m_fallbackTexture.createProceduralRock(256);
}

int Game::placeProp(int assetIndex, const Vec3 &feet, float yawDeg,
                    const Vec3 &scale, bool solid) {
    if (assetIndex < 0 || assetIndex >= static_cast<int>(m_models.size())) return -1;

    const ModelAsset &asset = m_models[static_cast<size_t>(assetIndex)];
    const Mat4 pivot = Mat4::translation(
        Vec3(-(asset.localMin.x + asset.localMax.x) * 0.5f,
             -asset.localMin.y,
             -(asset.localMin.z + asset.localMax.z) * 0.5f));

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
//  场景装配：Kenney 工厂套件搭出的训练场
//
//  布局（Y 轴向上，1 单位 = 1 米）：
//    · 四周外墙：structure-wall 以 2 米跨度环绕场地，替代原来的灰色方块墙
//    · 中庭厂房：12m × 8m，南面留 2m 宽门洞，北面开两扇高窗
//    · 厂房内：机床、传送带、料斗、货箱、屏幕
//    · 场地外：吊机、传送带、货箱、管道
//
//  旧的 rock_face_02 石头道具已弃用（不再载入），资产仍保留在磁盘，待资源管线统一清理。
// ---------------------------------------------------------------------------
bool Game::loadProps() {
    const std::string dir = "normalized/models/kenney_factory/";
    auto asset = [&](const char *name) {
        return addModelAsset(dir + name + ".obj");
    };

    const int wall        = asset("structure-wall");
    const int doorway     = asset("structure-doorway-wide");
    const int windowWide  = asset("structure-window-wide");
    const int floorTile   = asset("floor-large");
    const int roofTile    = asset("top-large");
    const int crateBig    = asset("box-large");
    const int crateSmall  = asset("box-small");
    const int crateLong   = asset("box-long");
    const int machine     = asset("machine");
    const int machineFort = asset("machine-fortified");
    const int conveyor    = asset("conveyor");
    const int conveyorLong= asset("conveyor-long");
    const int crane       = asset("crane");
    const int hopper      = asset("hopper-square");
    const int screen      = asset("screen-flat");
    const int pipe        = asset("pipe-large");

    if (wall < 0) {
        BT_ERR("props: factory kit missing (%sstructure-wall.obj)", dir.c_str());
        return false;
    }

    const Vec3 one(1.0f, 1.0f, 1.0f);
    const Vec3 wide(2.0f, 1.0f, 1.0f);

    // ---------------- 四周外墙 ----------------
    const float R = m_world.groundHalfSize();
    for (float x = -R + 1.0f; x <= R - 1.0f; x += 2.0f) {
        placeProp(wall, Vec3(x, 0.0f,  R), 180.0f, wide, false);
        placeProp(wall, Vec3(x, 0.0f, -R),   0.0f, wide, false);
    }
    for (float z = -R + 1.0f; z <= R - 1.0f; z += 2.0f) {
        placeProp(wall, Vec3(-R, 0.0f, z),  90.0f, wide, false);
        placeProp(wall, Vec3( R, 0.0f, z), -90.0f, wide, false);
    }

    // ---------------- 中庭厂房 ----------------
    const float zSouth = -2.0f;
    const float zNorth = -10.0f;
    const float hx     = 6.0f;

    // 南墙：中间 2 米门洞；北墙：两扇 2 米高窗
    for (float x = -5.5f; x <= 5.5f; x += 1.0f) {
        const bool doorSlot = (x > -1.0f && x < 1.0f);
        if (doorSlot) continue;

        placeProp(wall, Vec3(x, 0.0f, zSouth), 180.0f, one, false);

        const bool windowSlot = (x > -3.0f && x < -1.0f) || (x > 1.0f && x < 3.0f);
        if (windowSlot) {
            if (x < 0.0f) placeProp(windowWide, Vec3(-2.0f, 0.0f, zNorth), 0.0f, one, false);
            else          placeProp(windowWide, Vec3( 2.0f, 0.0f, zNorth), 0.0f, one, false);
        } else {
            placeProp(wall, Vec3(x, 0.0f, zNorth), 0.0f, one, false);
        }
    }
    placeProp(doorway, Vec3(0.0f, 0.0f, zSouth), 180.0f, one, false);

    for (float z = zSouth - 0.5f; z >= zNorth + 0.5f; z -= 1.0f) {
        placeProp(wall, Vec3(-hx, 0.0f, z),  90.0f, one, false);
        placeProp(wall, Vec3( hx, 0.0f, z), -90.0f, one, false);
    }

    // 厂房碰撞：墙体合并成 5 个大盒（南墙中间留门洞），比逐块碰撞稳定
    m_physics.addBox(Vec3(-3.5f, 1.5f, zSouth), Vec3(2.5f, 1.5f, 1.0f));
    m_physics.addBox(Vec3( 3.5f, 1.5f, zSouth), Vec3(2.5f, 1.5f, 1.0f));
    m_physics.addBox(Vec3( 0.0f, 1.5f, zNorth), Vec3(6.0f, 1.5f, 1.0f));
    m_physics.addBox(Vec3(-hx,   1.5f, -6.0f),  Vec3(1.0f, 1.5f, 4.0f));
    m_physics.addBox(Vec3( hx,   1.5f, -6.0f),  Vec3(1.0f, 1.5f, 4.0f));

    // 地面与屋顶（零厚度装饰件，不参与碰撞）
    for (float x = -5.0f; x <= 5.0f; x += 2.0f) {
        for (float z = -9.0f; z <= -3.0f; z += 2.0f) {
            placeProp(floorTile, Vec3(x, 0.01f, z), 0.0f, one, false);
            placeProp(roofTile,  Vec3(x, 3.02f, z), 0.0f, one, false);
        }
    }

    // 厂房内部：机床 / 传送带 / 料斗 / 货箱 / 屏幕
    placeProp(machine,     Vec3(-3.5f, 0.02f, -6.5f),   0.0f, one, true);
    placeProp(machineFort, Vec3(-3.5f, 0.02f, -8.5f),  90.0f, one, true);
    // 传送带靠东侧摆，别堵住从大门进来的直线通道
    placeProp(conveyorLong,Vec3( 1.8f, 0.02f, -6.0f),   0.0f, one, true);
    placeProp(conveyor,    Vec3( 3.6f, 0.02f, -6.0f),   0.0f, one, true);
    placeProp(hopper,      Vec3( 4.0f, 0.02f, -4.5f),   0.0f, one, true);
    placeProp(crateBig,    Vec3( 2.4f, 0.02f, -4.4f),   0.0f, one, true);
    placeProp(crateBig,    Vec3( 3.3f, 0.02f, -4.4f),   0.0f, one, true);
    placeProp(crateSmall,  Vec3( 2.4f, 0.57f, -4.4f),   0.0f, one, true);
    placeProp(screen,      Vec3( 0.0f, 0.02f, -9.3f),   0.0f, one, false);
    placeProp(pipe,        Vec3(-4.6f, 0.02f, -9.2f),   0.0f, one, false);

    // 场地外：吊机、机床、传送带线、货箱堆
    placeProp(crane,       Vec3(11.0f, 0.02f,  -5.0f),  30.0f, one, true);
    placeProp(machine,     Vec3(-15.0f, 0.02f, -9.0f),   0.0f, one, true);
    placeProp(conveyorLong,Vec3(-11.0f, 0.02f, -2.0f),   0.0f, one, true);
    placeProp(conveyor,    Vec3(-13.0f, 0.02f, -2.0f),   0.0f, one, true);
    placeProp(crateBig,    Vec3( 4.0f, 0.02f, 12.0f),    0.0f, one, true);
    placeProp(crateLong,   Vec3( 5.2f, 0.02f, 12.0f),    0.0f, one, true);
    placeProp(crateSmall,  Vec3( 4.0f, 0.59f, 12.0f),    0.0f, one, true);
    placeProp(pipe,        Vec3(13.0f, 0.02f,   2.0f),   0.0f, one, false);

    BT_INFO("props ready: %d model(s), %d instance(s), %d tris total, %d collision box(es)",
            static_cast<int>(m_models.size()), propCount(), propTriangles(),
            m_physics.boxCount());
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
            if (candidate.texture == a.texture && sameTint(candidate.tint, a.tint)) {
                g = &candidate;
                break;
            }
        }
        if (!g) {
            groups.push_back(Group{});
            g = &groups.back();
            g->texture = a.texture;
            g->tint = a.tint;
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
    const float R = m_world.groundHalfSize();

    // ---------------- 地面 + 网格 ----------------
    renderer.quad(Vec3(-R, 0.0f, -R), Vec3(R, 0.0f, -R),
                  Vec3( R, 0.0f,  R), Vec3(-R, 0.0f, R), kGroundColor);
    renderer.grid(R, 1.0f, 0.012f, kGridColor);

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
                        renderer.brightness(), m_lightDir);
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
                        renderer.brightness(), m_lightDir);
            renderer.addDrawStats(a.triangles);
        }
    }
}

} // namespace bt
