// ============================================================================
//  world.h — 场地边界 / 出生点
//  alpha0.2.3 起：本文件只定义「四周外墙碰撞 + 出生点」，
//  场景视觉（厂房、货箱、机械）由 Game::loadProps() 用 Kenney 工厂套件摆放。
//  后续阶段改由资源包（自研 .TPK 格式）加载地图数据。
// ============================================================================
#pragma once
#include <vector>
#include "../core/math3d.h"
#include "../physics/physics.h"

namespace bt {

struct StaticBox {
    Vec3 center;
    Vec3 half;
    Vec3 color;
};

class World {
public:
    void build(PhysicsWorld &physics);

    const std::vector<StaticBox> &boxes() const { return m_boxes; }
    const std::vector<Vec3> &enemySpawns() const { return m_enemySpawns; }
    Vec3  playerSpawn() const { return m_playerSpawn; }
    float groundHalfSize() const { return m_groundHalf; }
    const char *name() const { return m_name; }

private:
    void addBox(PhysicsWorld &physics, const Vec3 &center, const Vec3 &half, const Vec3 &color);

    std::vector<StaticBox> m_boxes;
    std::vector<Vec3>      m_enemySpawns;
    Vec3  m_playerSpawn = Vec3(0.0f, 0.0f, 12.0f);
    float m_groundHalf  = 22.0f;
    const char *m_name  = "alpha-0.2 factory yard";
};

} // namespace bt
