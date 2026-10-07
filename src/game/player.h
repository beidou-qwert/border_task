// ============================================================================
//  player.h — 第一人称玩家控制器
//  移动模型：水平目标速度 + 加速趋近 + 落地摩擦；竖直用重力 + 跳跃冲量。
//  所有位移都交给 PhysicsWorld 解算，控制器本身不做碰撞判断。
// ============================================================================
#pragma once
#include "../core/input.h"
#include "../core/math3d.h"
#include "../physics/physics.h"
#include "../render/camera.h"

namespace bt {

struct PlayerConfig {
    float radius       = 0.35f;    // 碰撞半径（米）
    float height       = 1.80f;    // 碰撞身高（米）
    float eyeHeight    = 1.62f;    // 视点高度（米）
    float walkSpeed    = 4.6f;     // m/s
    float sprintSpeed  = 7.2f;     // m/s
    float jumpSpeed    = 6.6f;     // m/s
    float accelGround  = 55.0f;    // m/s^2
    float accelAir     = 9.0f;     // m/s^2
    float friction     = 11.0f;    // 1/s
    float mouseSens    = 0.0022f;  // 弧度 / 像素
};

class Player {
public:
    void spawn(const Vec3 &feetPos);
    void update(float dt, const Input &input, const PhysicsWorld &physics);

    void setConfig(const PlayerConfig &cfg) { m_cfg = cfg; m_camera.fovDeg = 90.0f; }

    Vec3  feetPosition() const { return m_position; }
    Vec3  velocity()     const { return m_velocity; }
    bool  grounded()     const { return m_grounded; }
    float speedXZ()      const { return Vec3(m_velocity.x, 0.0f, m_velocity.z).length(); }

    const Camera &camera() const { return m_camera; }
    Camera       &camera()       { return m_camera; }

    const PlayerConfig &config() const { return m_cfg; }

private:
    void syncCamera();

    PlayerConfig m_cfg;
    Vec3  m_position;                       // 脚底中心
    Vec3  m_velocity;
    bool  m_grounded = false;
    Camera m_camera;
};

} // namespace bt
