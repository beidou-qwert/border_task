// ============================================================================
//  world.cpp — 测试竞技场布局
//  坐标约定：右手系，Y 轴向上，1 单位 = 1 米；地面为 y = 0 平面。
// ============================================================================
#include "world.h"

namespace bt {

void World::addBox(PhysicsWorld &physics, const Vec3 &center, const Vec3 &half,
                   const Vec3 &color) {
    physics.addBox(center, half);
    StaticBox b;
    b.center = center;
    b.half   = half;
    b.color  = color;
    m_boxes.push_back(b);
}

void World::build(PhysicsWorld &physics) {
    physics.clear();
    m_boxes.clear();
    m_enemySpawns.clear();

    const Vec3 cWall  (0.30f, 0.33f, 0.38f);   // 外墙
    const Vec3 cCrate (0.48f, 0.34f, 0.22f);   // 木箱
    const Vec3 cPillar(0.22f, 0.40f, 0.42f);   // 立柱
    const Vec3 cLow   (0.40f, 0.40f, 0.44f);   // 矮墙

    const float H  = 3.0f;      // 外墙高
    const float T  = 0.5f;      // 外墙厚
    const float R  = m_groundHalf;

    // ---------------- 四面外墙 ----------------
    addBox(physics, Vec3(0.0f, H * 0.5f, -R), Vec3(R + T, H * 0.5f, T), cWall);
    addBox(physics, Vec3(0.0f, H * 0.5f,  R), Vec3(R + T, H * 0.5f, T), cWall);
    addBox(physics, Vec3(-R,  H * 0.5f, 0.0f), Vec3(T, H * 0.5f, R + T), cWall);
    addBox(physics, Vec3( R,  H * 0.5f, 0.0f), Vec3(T, H * 0.5f, R + T), cWall);

    // ---------------- 立柱（8 根，构成中庭轮廓）----------------
    const float px[4] = { -8.0f, 8.0f, -8.0f, 8.0f };
    const float pz[4] = { -6.0f, -6.0f, 8.0f, 8.0f };
    for (int i = 0; i < 4; ++i) {
        addBox(physics, Vec3(px[i], H * 0.5f, pz[i]), Vec3(0.55f, H * 0.5f, 0.55f), cPillar);
    }

    // ---------------- 矮墙掩体 ----------------
    addBox(physics, Vec3(0.0f, 0.55f, -2.0f), Vec3(3.2f, 0.55f, 0.35f), cLow);
    addBox(physics, Vec3(-12.0f, 0.55f, -14.0f), Vec3(0.35f, 0.55f, 3.2f), cLow);
    addBox(physics, Vec3( 12.0f, 0.55f,  2.0f), Vec3(0.35f, 0.55f, 3.2f), cLow);

    // ---------------- 货箱（可作攀爬参照，验证碰撞高度）----------------
    const float bx[8] = { -6.0f, -4.5f,  6.0f,  7.5f, -16.0f, -16.0f, 16.0f, -3.0f };
    const float bz[8] = { 14.0f, 14.0f, 14.0f, 14.0f,   4.0f,   5.5f,  2.0f, -16.0f };
    for (int i = 0; i < 8; ++i) {
        const float h = (i % 3 == 0) ? 0.9f : 0.65f;
        addBox(physics, Vec3(bx[i], h, bz[i]), Vec3(0.7f, h, 0.7f), cCrate);
    }

    // ---------------- 高处平台（验证台阶/落差）----------------
    addBox(physics, Vec3(-16.0f, 0.6f, -4.0f), Vec3(3.0f, 0.6f, 3.0f), cLow);
    addBox(physics, Vec3(-16.0f, 1.4f, -9.5f), Vec3(2.0f, 0.2f, 2.0f), cLow);

    // ---------------- 出生点 ----------------
    m_playerSpawn = Vec3(0.0f, 0.0f, 16.0f);   // 面向 -Z（中庭方向）

    m_enemySpawns.push_back(Vec3(  0.0f, 0.0f, -16.0f));
    m_enemySpawns.push_back(Vec3(-14.0f, 0.0f,   0.0f));
    m_enemySpawns.push_back(Vec3( 14.0f, 0.0f, -10.0f));
    m_enemySpawns.push_back(Vec3(  5.0f, 0.0f,  10.0f));
}

} // namespace bt
