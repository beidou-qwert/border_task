// ============================================================================
//  enemy.cpp — 敌人追击行为实现
// ============================================================================
#include "enemy.h"

namespace bt {

const char *enemyStateName(EnemyState s) {
    switch (s) {
    case EnemyState::Idle:   return "idle";
    case EnemyState::Chase:  return "chase";
    case EnemyState::Attack: return "attack";
    }
    return "?";
}

void Enemy::spawn(const Vec3 &feetPos, int id) {
    m_position = feetPos;
    m_velocity = Vec3();
    m_grounded = false;
    m_id       = id;
    m_state    = EnemyState::Idle;
}

void Enemy::update(float dt, const Vec3 &targetFeet, const Vec3 &separation,
                   const PhysicsWorld &physics) {
    const Vec3 toTarget = targetFeet - m_position;
    const float distXZ = Vec3(toTarget.x, 0.0f, toTarget.z).length();

    // ---------------- 状态判定 ----------------
    if (distXZ > m_cfg.sightRange)      m_state = EnemyState::Idle;
    else if (distXZ <= m_cfg.stopRange) m_state = EnemyState::Attack;
    else                                m_state = EnemyState::Chase;

    // ---------------- 期望方向 ----------------
    Vec3 wish(0.0f, 0.0f, 0.0f);
    if (m_state == EnemyState::Chase) {
        Vec3 dir = Vec3(toTarget.x, 0.0f, toTarget.z);
        if (dir.lengthSq() > 1e-6f) dir = dir.normalized();
        wish = dir + separation;
        if (wish.lengthSq() > 1e-6f) wish = wish.normalized();
    } else if (m_state == EnemyState::Attack) {
        // 停步但保留分离推力，避免互相穿插
        wish = separation;
        if (wish.lengthSq() > 1e-6f) wish = wish.normalized();
    }

    // ---------------- 水平速度趋近 ----------------
    Vec3 hv(m_velocity.x, 0.0f, m_velocity.z);
    const Vec3 target = wish * m_cfg.speed;

    Vec3 dv = target - hv;
    const float dvLen = dv.length();
    if (dvLen > 1e-6f) {
        const float step = m_cfg.accel * dt;
        hv += (dvLen <= step) ? dv : dv * (step / dvLen);
    }

    m_velocity.x = hv.x;
    m_velocity.z = hv.z;

    // ---------------- 重力 ----------------
    m_velocity.y += physics.gravity() * dt;
    if (m_velocity.y < -60.0f) m_velocity.y = -60.0f;

    // ---------------- 物理解算 ----------------
    const Vec3 delta = m_velocity * dt;
    const MoveResult mr = physics.moveCharacter(m_position, m_cfg.radius, m_cfg.height, delta);

    m_position = mr.position;
    m_grounded = mr.grounded;

    if (mr.grounded && m_velocity.y < 0.0f) m_velocity.y = 0.0f;
    if (mr.hitCeil  && m_velocity.y > 0.0f) m_velocity.y = 0.0f;
    if (mr.hitWallX) m_velocity.x = 0.0f;
    if (mr.hitWallZ) m_velocity.z = 0.0f;
}

} // namespace bt
