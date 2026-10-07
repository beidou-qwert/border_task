// ============================================================================
//  game.h — 游戏逻辑装配层
//  把 World / PhysicsWorld / Player / Enemy 组装成可运行的场景；
//  上层（main）只调用 init / update / render。
// ============================================================================
#pragma once
#include <string>
#include <vector>
#include "world.h"
#include "player.h"
#include "enemy.h"
#include "../render/renderer.h"
#include "../render/mesh.h"
#include "../render/texture.h"
#include "../resource/model_loader.h"

namespace bt {

// 一个导入的模型资产（几何 + 贴图 + 材质底色）
struct ModelAsset {
    Mesh        mesh;
    Texture2D   diffuse;
    Vec3        tint = Vec3(1.0f, 1.0f, 1.0f);
    std::string name;
    bool        textured = false;   // false = 用的是程序化兜底贴图

    // 模型局部包围盒（未摆放前的原始范围），摆放时据此推出世界空间碰撞盒
    Vec3        localMin;
    Vec3        localMax;
};

// 场景里的一次摆放（模型 + 世界变换）
struct PropInstance {
    int  asset = -1;
    Mat4 model;
};

struct GameStats {
    int   enemyCount      = 0;
    int   enemiesChasing  = 0;
    float nearestEnemyDist = 0.0f;
    Vec3  playerFeet;
    float playerSpeed = 0.0f;
    bool  playerGrounded = false;
};

class Game {
public:
    bool init();

    // 释放 GPU 资源（必须在 GL 上下文销毁之前调用）
    void shutdown();

    void update(float dt, const Input &input);
    void render(Renderer &renderer);

    // 把玩家送回出生点（调试/测试用：走飞了或卡住时一键复位）
    void resetPlayer();

    const Camera &camera() const { return m_player.camera(); }
    const World  &world()  const { return m_world;  }
    const std::vector<Enemy> &enemies() const { return m_enemies; }
    const Player &player() const { return m_player; }

    int propCount()     const { return static_cast<int>(m_props.size()); }
    int propTriangles() const;

    GameStats stats() const;

private:
    bool loadProps();

    World          m_world;
    PhysicsWorld   m_physics;
    Player         m_player;
    std::vector<Enemy> m_enemies;
    float          m_time = 0.0f;

    // ---- 导入模型（Assimp 封装层产出）----
    std::vector<ModelAsset>   m_models;
    std::vector<PropInstance> m_props;
    Vec3 m_lightDir = Vec3(0.42f, 0.80f, 0.43f);   // 主光方向（指向光源）
};

} // namespace bt
