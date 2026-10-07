// ============================================================================
//  game.cpp — 场景装配与更新
// ============================================================================
#include "game.h"
#include "../core/log.h"
#include "../core/paths.h"
#include "../resource/image_loader.h"

#include <algorithm>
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

    loadProps();

    {
        const Vec3 p = m_world.playerSpawn();
        BT_INFO("world '%s' ready: %d static boxes, %d enemies, %d props (%d tris)",
                m_world.name(), m_physics.boxCount(), static_cast<int>(m_enemies.size()),
                propCount(), propTriangles());
        BT_INFO("player spawn: (%.2f, %.2f, %.2f)", p.x, p.y, p.z);
    }
    return true;
}

// ---------------------------------------------------------------------------
//  导入模型：把 assets/normalized 下归一化过的模型装进显存并在场景里摆放
// ---------------------------------------------------------------------------
bool Game::loadProps() {
    // 资源根以 EXE 位置为锚点解析，双击运行 / 从 build 目录运行都能找到
    const std::string modelPath =
        paths::resolveAsset("normalized/models/rock_face_02/rock_face_02.gltf");

    Model model;
    if (!loadModel(modelPath, model)) {
        BT_WARN("props: rock_face_02 not loaded; scene renders without imported models");
        return false;
    }

    ModelAsset asset;
    asset.name = modelPath;
    asset.tint = model.baseColor;
    asset.localMin = model.boundsMin;
    asset.localMax = model.boundsMax;

    if (!asset.mesh.upload(model.vertices, model.indices)) {
        BT_ERR("props: mesh upload failed");
        return false;
    }

    // 漫反射贴图：模型引用了且文件在场就用真图，否则用程序化石纹兜底
    if (!model.diffuseTexture.empty()) {
        ImageData img;
        if (loadImage(model.diffuseTexture, img))
            asset.textured = asset.diffuse.create(img.rgba.data(), img.width, img.height, true, true);
    }
    if (!asset.textured) {
        asset.diffuse.createProceduralRock(256);
        asset.tint = Vec3(1.0f, 1.0f, 1.0f);   // 兜底贴图自带明暗，不再叠材质底色
    }

    // 摆放规则：把模型「底面中心」对齐到 (x, 0, z)，再绕 Y 轴旋转、等比缩放
    const Vec3 c = model.center();
    const Mat4 pivot = Mat4::translation(Vec3(-c.x, -model.boundsMin.y, -c.z));

    struct Placement { float x, z, yawDeg, scale; };
    const Placement placements[3] = {
        {  7.0f,  4.0f,  25.0f, 0.85f },
        {  0.0f, -9.0f, 190.0f, 1.00f },
        { 15.0f, -7.0f, 300.0f, 1.15f },
    };

    m_models.push_back(std::move(asset));
    const int assetIndex = static_cast<int>(m_models.size()) - 1;

    const float kDeg2Rad = 3.14159265358979f / 180.0f;
    int collisionBoxes = 0;
    for (const Placement &p : placements) {
        PropInstance inst;
        inst.asset = assetIndex;
        inst.model = Mat4::translation(Vec3(p.x, 0.0f, p.z)) *
                     Mat4::rotationY(p.yawDeg * kDeg2Rad) *
                     Mat4::scaling(p.scale) * pivot;
        m_props.push_back(inst);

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
        ++collisionBoxes;
    }

    BT_INFO("props ready: %d model(s), %d instance(s), %d tris total, %d collision box(es)",
            static_cast<int>(m_models.size()), propCount(), propTriangles(), collisionBoxes);
    return true;
}

int Game::propTriangles() const {
    int total = 0;
    for (const PropInstance &p : m_props) {
        if (p.asset >= 0 && p.asset < static_cast<int>(m_models.size()))
            total += m_models[static_cast<size_t>(p.asset)].mesh.triangleCount();
    }
    return total;
}

void Game::shutdown() {
    m_props.clear();
    for (ModelAsset &a : m_models) {
        a.mesh.destroy();
        a.diffuse.destroy();
    }
    m_models.clear();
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

    // ---------------- 静态场景 ----------------
    for (const StaticBox &b : m_world.boxes()) {
        renderer.box(b.center, b.half, b.color);
    }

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
    for (const PropInstance &p : m_props) {
        if (p.asset < 0 || p.asset >= static_cast<int>(m_models.size())) continue;
        const ModelAsset &a = m_models[static_cast<size_t>(p.asset)];
        a.mesh.draw(renderer.viewProj(), p.model, &a.diffuse, a.tint,
                    renderer.brightness(), m_lightDir);
        renderer.addDrawStats(a.mesh.triangleCount());
    }
}

} // namespace bt
