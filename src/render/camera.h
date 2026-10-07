// ============================================================================
//  camera.h — 第一人称相机（视图 / 投影矩阵）
//  约定：右手系，Y 轴向上，1 单位 = 1 米（《技术架构设计文档》六、美术资源管线）
// ============================================================================
#pragma once
#include "../core/math3d.h"

namespace bt {

class Camera {
public:
    // 按「水平」视场角配置（符合玩家直觉：16:9 下 90° 水平 ≈ 58.7° 竖直）
    float fovDeg = 90.0f;
    float zNear  = 0.05f;
    float zFar   = 300.0f;

    Vec3  position;          // 眼睛位置（世界坐标，米）
    float yaw    = 0.0f;     // 绕 Y 轴，弧度。0 = 朝 -Z，向右为负增长
    float pitch  = 0.0f;     // 抬头为正，弧度

    static constexpr float kPi = 3.14159265358979f;
    static constexpr float kMaxPitch = 1.5533430f;   // 89°

    void clampPitch() {
        if (pitch >  kMaxPitch) pitch =  kMaxPitch;
        if (pitch < -kMaxPitch) pitch = -kMaxPitch;
    }

    Vec3 forward() const {
        float cp = std::cos(pitch);
        return Vec3(-std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp).normalized();
    }
    Vec3 flatForward() const { return Vec3(-std::sin(yaw), 0.0f, -std::cos(yaw)); }
    Vec3 right()       const { return Vec3( std::cos(yaw), 0.0f, -std::sin(yaw)); }

    Mat4 view() const {
        return Mat4::lookAt(position, position + forward(), Vec3(0.0f, 1.0f, 0.0f));
    }
    Mat4 projection(float aspect) const {
        // fovDeg 语义为水平视场角；投影矩阵需要的是竖直视场角，按宽高比换算
        const float hfov = fovDeg * kPi / 180.0f;
        const float vfov = 2.0f * std::atan(std::tan(hfov * 0.5f) / aspect);
        return Mat4::perspective(vfov, aspect, zNear, zFar);
    }
    Mat4 viewProjection(float aspect) const { return projection(aspect) * view(); }
};

} // namespace bt
