// ============================================================================
//  enemy.h — 敌人实体（Alpha 0.1.x：基础追击行为）
//
//  设计取向：行为逻辑刻意做得简单，真正的 AI 将在后续阶段交由
//  行为树 + 嵌入 Lua 驱动（《技术架构设计文档》四、玩法 / 三、技术栈）。
//  这里的 _state 字段就是将来行为树输出节点的落地位置。
// ============================================================================
#pragma once
#include <vector>
#include "../core/math3d.h"
#include "../physics/physics.h"

namespace bt {

struct EnemyConfig {
    float radius    = 0.40f;
    float height    = 1.75f;
    float speed     = 3.2f;    // m/s
    float accel     = 16.0f;   // m/s^2
    float stopRange = 1.7f;    // 进入该距离后停步（攻击距离）
    float sightRange = 60.0f;  // Alpha 阶段不遮挡，直接全图索敌
};

enum class EnemyState { Idle, Chase, Attack };

class Enemy {
public:
    void spawn(const Vec3 &feetPos, int id);

    // separation：由 Game 计算出的「与其他敌人保持距离」的水平推力方向（已加权）
    void update(float dt, const Vec3 &targetFeet, const Vec3 &separation,
                const PhysicsWorld &physics);

    Vec3  feetPosition() const { return m_position; }
    Vec3  torsoCenter()  const {
        return Vec3(m_position.x, m_position.y + m_cfg.height * 0.6f, m_position.z);
    }
    float distanceTo(const Vec3 &p) const { return (m_position - p).length(); }

    int         id()      const { return m_id; }
    bool        grounded()const { return m_grounded; }
    EnemyState  state()   const { return m_state; }
    const EnemyConfig &config() const { return m_cfg; }

    void setSpeed(float s) { m_cfg.speed = s; }

private:
    EnemyConfig m_cfg;
    Vec3  m_position;
    Vec3  m_velocity;
    bool  m_grounded = false;
    int   m_id       = 0;
    EnemyState m_state = EnemyState::Idle;
};

const char *enemyStateName(EnemyState s);

} // namespace bt
