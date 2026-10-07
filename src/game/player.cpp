// ============================================================================
//  player.cpp — 第一人称控制器实现
// ============================================================================
#include "player.h"

namespace bt {

void Player::spawn(const Vec3 &feetPos) {
    m_position = feetPos;
    m_velocity = Vec3();
    m_grounded = false;
    m_camera.yaw   = 0.0f;     // 朝 -Z
    m_camera.pitch = 0.0f;
    syncCamera();
}

void Player::syncCamera() {
    m_camera.position = Vec3(m_position.x,
                             m_position.y + m_cfg.eyeHeight,
                             m_position.z);
}

void Player::update(float dt, const Input &input, const PhysicsWorld &physics) {
    // ---------------- 视角 ----------------
    m_camera.yaw   -= static_cast<float>(input.mouseDX()) * m_cfg.mouseSens;
    m_camera.pitch -= static_cast<float>(input.mouseDY()) * m_cfg.mouseSens;
    m_camera.clampPitch();

    // ---------------- 输入 -> 期望方向 ----------------
    float fwd  = 0.0f, side = 0.0f;
    if (input.keyDown(Key::W)) fwd  += 1.0f;
    if (input.keyDown(Key::S)) fwd  -= 1.0f;
    if (input.keyDown(Key::D)) side += 1.0f;
    if (input.keyDown(Key::A)) side -= 1.0f;

    Vec3 wish = m_camera.flatForward() * fwd + m_camera.right() * side;
    if (wish.lengthSq() > 1e-6f) wish = wish.normalized();

    const bool sprint = input.keyDown(Key::Shift);
    const float maxSpeed = sprint ? m_cfg.sprintSpeed : m_cfg.walkSpeed;

    // ---------------- 水平速度 ----------------
    Vec3 hv(m_velocity.x, 0.0f, m_velocity.z);
    const Vec3 target = wish * maxSpeed;

    const float accel = m_grounded ? m_cfg.accelGround : m_cfg.accelAir;
    Vec3 dv = target - hv;
    const float dvLen = dv.length();
    if (dvLen > 1e-6f) {
        const float step = accel * dt;
        hv += (dvLen <= step) ? dv : dv * (step / dvLen);
    }

    // 落地且无输入时施加摩擦
    if (m_grounded && wish.lengthSq() < 1e-6f) {
        const float damp = 1.0f - m_cfg.friction * dt;
        hv *= (damp > 0.0f) ? damp : 0.0f;
        if (hv.lengthSq() < 1e-4f) hv = Vec3();
    }

    m_velocity.x = hv.x;
    m_velocity.z = hv.z;

    // ---------------- 跳跃与重力 ----------------
    if (m_grounded && input.keyDown(Key::Space)) {
        m_velocity.y = m_cfg.jumpSpeed;
        m_grounded = false;
    }
    m_velocity.y += physics.gravity() * dt;
    if (m_velocity.y < -60.0f) m_velocity.y = -60.0f;   // 终端速度

    // ---------------- 交给物理层解算 ----------------
    const Vec3 delta = m_velocity * dt;
    const MoveResult mr = physics.moveCharacter(m_position, m_cfg.radius, m_cfg.height, delta);

    m_position = mr.position;
    m_grounded = mr.grounded;

    if (mr.grounded && m_velocity.y < 0.0f) m_velocity.y = 0.0f;
    if (mr.hitCeil  && m_velocity.y > 0.0f) m_velocity.y = 0.0f;
    // 撞墙时清掉该轴速度，避免贴墙持续累加
    if (mr.hitWallX) m_velocity.x = 0.0f;
    if (mr.hitWallZ) m_velocity.z = 0.0f;

    syncCamera();
}

} // namespace bt
