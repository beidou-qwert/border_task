// ============================================================================
//  world.h — 场地边界 / 出生点
//  alpha0.2.6 起：场景改为草地 + 蓝花楹，World 仍只保留「四周空气墙 + 出生点」。
//  视觉由 Game::loadProps() 加载 normalized/models/grassland/ 下的资产。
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
    float m_groundHalf  = 30.0f;
    const char *m_name  = "alpha-0.2 grassland";
};

} // namespace bt
