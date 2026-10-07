// ============================================================================
//  physics.h — 物理层（Alpha 阶段的过渡实现）
//
//  战略说明（《技术架构设计文档》三、技术栈）：
//    最终物理交由 Bullet（确定性模式，保证联机一致）。
//    本模块在 Alpha 0.1.x 先提供「静态 AABB 世界 + 胶囊近似角色」的最小运动学解算，
//    对外接口刻意保持与 Bullet 的 character controller 同构，
//    后续替换时只需重写 .cpp，游戏层不受影响。
// ============================================================================
#pragma once
#include <vector>
#include "../core/math3d.h"

namespace bt {

struct AABB {
    Vec3 min;
    Vec3 max;

    Vec3 center() const { return (min + max) * 0.5f; }
    Vec3 half()   const { return (max - min) * 0.5f; }
};

struct MoveResult {
    Vec3 position;
    bool grounded = false;
    bool hitWallX = false;
    bool hitWallZ = false;
    bool hitCeil  = false;
};

class PhysicsWorld {
public:
    void clear();
    void setGravity(float g) { m_gravity = g; }
    float gravity() const { return m_gravity; }

    // 以「中心 + 半长」添加静态盒
    int addBox(const Vec3 &center, const Vec3 &halfExtents);
    // 以「最小点 + 最大点」添加静态盒
    int addBoxMinMax(const Vec3 &mn, const Vec3 &mx);

    int boxCount() const { return static_cast<int>(m_boxes.size()); }
    const AABB &box(int i) const { return m_boxes[static_cast<size_t>(i)]; }

    // 角色（半径 radius、身高 height）从 position 沿 delta 运动并解算碰撞。
    // position 为「脚底中心」，height 从脚底算到头顶。
    MoveResult moveCharacter(const Vec3 &position, float radius, float height,
                             const Vec3 &delta) const;

    bool positionFree(const Vec3 &position, float radius, float height) const;

private:
    std::vector<AABB> m_boxes;
    float m_gravity = -22.0f;    // m/s^2，比真实重力略重，手感更紧
};

} // namespace bt
