// ============================================================================
//  physics.cpp — 静态 AABB 世界 + 逐轴分离求解
//
//  求解顺序 X -> Z -> Y：先处理水平面推出，再处理竖直面，这样站在盒顶时
//  不会被误判为水平碰撞，贴墙下滑也不会被卡住。
// ============================================================================
#include "physics.h"

namespace bt {

namespace {

const float kSkin = 0.0015f;   // 推出后的贴合间隙，避免浮点误差导致反复判定

void characterAABB(const Vec3 &feetPos, float radius, float height,
                   Vec3 &outMin, Vec3 &outMax) {
    outMin = Vec3(feetPos.x - radius, feetPos.y + kSkin, feetPos.z - radius);
    outMax = Vec3(feetPos.x + radius, feetPos.y + height, feetPos.z + radius);
}

bool overlaps(const Vec3 &amin, const Vec3 &amax, const Vec3 &bmin, const Vec3 &bmax) {
    return amin.x < bmax.x && amax.x > bmin.x &&
           amin.y < bmax.y && amax.y > bmin.y &&
           amin.z < bmax.z && amax.z > bmin.z;
}

} // namespace

void PhysicsWorld::clear() { m_boxes.clear(); }

int PhysicsWorld::addBox(const Vec3 &center, const Vec3 &halfExtents) {
    AABB b;
    b.min = center - halfExtents;
    b.max = center + halfExtents;
    m_boxes.push_back(b);
    return static_cast<int>(m_boxes.size()) - 1;
}

int PhysicsWorld::addBoxMinMax(const Vec3 &mn, const Vec3 &mx) {
    AABB b;
    b.min = mn;
    b.max = mx;
    m_boxes.push_back(b);
    return static_cast<int>(m_boxes.size()) - 1;
}

bool PhysicsWorld::positionFree(const Vec3 &position, float radius, float height) const {
    Vec3 amin, amax;
    characterAABB(position, radius, height, amin, amax);
    for (const AABB &b : m_boxes) {
        if (overlaps(amin, amax, b.min, b.max)) return false;
    }
    return true;
}

MoveResult PhysicsWorld::moveCharacter(const Vec3 &position, float radius, float height,
                                       const Vec3 &delta) const {
    MoveResult r;
    Vec3 p = position;
    Vec3 amin, amax;

    // ---------------- X 轴 ----------------
    if (delta.x != 0.0f) {
        p.x += delta.x;
        characterAABB(p, radius, height, amin, amax);

        if (delta.x > 0.0f) {
            float limit = 1e30f;
            for (const AABB &b : m_boxes)
                if (overlaps(amin, amax, b.min, b.max)) limit = (b.min.x - radius) < limit ? (b.min.x - radius) : limit;
            if (limit < 1e29f) { p.x = limit - kSkin; r.hitWallX = true; }
        } else {
            float limit = -1e30f;
            for (const AABB &b : m_boxes)
                if (overlaps(amin, amax, b.min, b.max)) limit = (b.max.x + radius) > limit ? (b.max.x + radius) : limit;
            if (limit > -1e29f) { p.x = limit + kSkin; r.hitWallX = true; }
        }
    }

    // ---------------- Z 轴 ----------------
    if (delta.z != 0.0f) {
        p.z += delta.z;
        characterAABB(p, radius, height, amin, amax);

        if (delta.z > 0.0f) {
            float limit = 1e30f;
            for (const AABB &b : m_boxes)
                if (overlaps(amin, amax, b.min, b.max)) limit = (b.min.z - radius) < limit ? (b.min.z - radius) : limit;
            if (limit < 1e29f) { p.z = limit - kSkin; r.hitWallZ = true; }
        } else {
            float limit = -1e30f;
            for (const AABB &b : m_boxes)
                if (overlaps(amin, amax, b.min, b.max)) limit = (b.max.z + radius) > limit ? (b.max.z + radius) : limit;
            if (limit > -1e29f) { p.z = limit + kSkin; r.hitWallZ = true; }
        }
    }

    // ---------------- Y 轴 ----------------
    if (delta.y != 0.0f) {
        p.y += delta.y;
        characterAABB(p, radius, height, amin, amax);

        float pushUp   = 0.0f;
        float pushDown = 0.0f;

        for (const AABB &b : m_boxes) {
            if (!overlaps(amin, amax, b.min, b.max)) continue;

            if (delta.y < 0.0f) {
                float d = b.max.y - p.y;                 // 抬到盒顶
                if (d > pushUp) pushUp = d;
            } else {
                float d = (b.min.y - height) - p.y;      // 压到盒底
                if (d < pushDown) pushDown = d;
            }
        }

        if (pushUp > 0.0f) { p.y += pushUp + kSkin; r.grounded = true; }
        if (pushDown < 0.0f) { p.y += pushDown - kSkin; r.hitCeil = true; }
    }

    // ---------------- 地面（y = 0 平面）----------------
    if (p.y <= 0.0f) {
        p.y = 0.0f;
        r.grounded = true;
    }

    r.position = p;
    return r;
}

} // namespace bt
