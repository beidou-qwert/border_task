// ============================================================================
//  world.cpp — 场地边界与出生点
//  坐标约定：右手系，Y 轴向上，1 单位 = 1 米；地面为 y = 0 平面。
//
//  2026-10-18（alpha0.2.3）：场景视觉改由 Kenney 工厂套件在 Game::loadProps()
//  里摆放；本文件只保留「四周外墙碰撞 + 出生点」，不再生成灰色的
//  StaticBox 房子/货箱/高台，避免出现看不见的碰撞体。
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

    const Vec3 cWall(0.30f, 0.33f, 0.38f);   // 外墙（仅碰撞，不绘制）

    const float H = 3.0f;      // 外墙高
    const float T = 0.5f;      // 外墙厚
    const float R = m_groundHalf;

    // ---------------- 四面外墙（视觉由工厂模块承担）----------------
    addBox(physics, Vec3(0.0f, H * 0.5f, -R), Vec3(R + T, H * 0.5f, T), cWall);
    addBox(physics, Vec3(0.0f, H * 0.5f,  R), Vec3(R + T, H * 0.5f, T), cWall);
    addBox(physics, Vec3(-R,  H * 0.5f, 0.0f), Vec3(T, H * 0.5f, R + T), cWall);
    addBox(physics, Vec3( R,  H * 0.5f, 0.0f), Vec3(T, H * 0.5f, R + T), cWall);

    // ---------------- 出生点 ----------------
    m_playerSpawn = Vec3(0.0f, 0.0f, 16.0f);   // 面向 -Z（厂房大门方向）

    m_enemySpawns.push_back(Vec3(  0.0f, 0.0f, -16.0f));
    m_enemySpawns.push_back(Vec3(-14.0f, 0.0f,   0.0f));
    m_enemySpawns.push_back(Vec3( 14.0f, 0.0f, -10.0f));
    m_enemySpawns.push_back(Vec3(  5.0f, 0.0f,  10.0f));
}

} // namespace bt
