// ============================================================================
//  game.h — 游戏逻辑装配层
//  把 World / PhysicsWorld / Player / Enemy 组装成可运行的场景；
//  上层（main）只调用 init / update / render。
// ============================================================================
#pragma once
#include <string>
#include <unordered_map>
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
    // 单模型网格：正常路径走静态合批，这份只作为合批失败时的回退
    Mesh        mesh;
    std::vector<ModelVertex>  vertices;
    std::vector<unsigned int> indices;

    int         texture = -1;       // m_textures 下标；-1 = 用程序化兜底贴图
    int         triangles = 0;
    Vec3        tint = Vec3(1.0f, 1.0f, 1.0f);
    bool        alphaTest = false;  // 树叶/草叶：alpha < 0.35 的像素丢弃
    std::string name;

    // 模型局部包围盒（未摆放前的原始范围），摆放时据此推出世界空间碰撞盒
    Vec3        localMin;
    Vec3        localMax;
};

// 场景里的一次摆放（模型 + 世界变换）
struct PropInstance {
    int  asset = -1;
    Mat4 model;
};

// 静态合批：把同贴图、同材质的摆放实例烘进一张网格，整帧一次 draw call。
// 场景是静态的（敌人另走图元批次），所以顶点可以一次性变换到世界空间。
struct StaticBatch {
    Mesh mesh;
    int  texture = -1;
    Vec3 tint = Vec3(1.0f, 1.0f, 1.0f);
    bool alphaTest = false;
    int  triangles = 0;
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
    // 场景装配：草地 + 树（工厂套件自 alpha0.2.6 起彻底不再加载）
    bool loadProps();

    // 载入一个模型资产（同一路径只载入一次），返回 m_models 下标；失败返回 -1
    // textureOverride 非空时覆盖模型自带贴图（树 GLB 只带几何，贴图在引擎侧指定）
    int addModelAsset(const std::string &relativePath,
                      const std::string &textureOverride = std::string(),
                      bool alphaTest = false);

    // 摆放一次模型：feet 为「底面中心」，scale 为等比/非等比缩放；
    // solid = true 时按变换后的包围盒自动注册碰撞盒（地板/屋顶/装饰件务必传 false）
    // alignFeet = false 时不按包围盒底部对齐（树的多个部件要共享同一个根变换）
    int placeProp(int assetIndex, const Vec3 &feet, float yawDeg,
                  const Vec3 &scale, bool solid, bool alignFeet = true);

    // 贴图按路径共享：16 个工厂模块共用一张 colormap.png，只解码/上传一次
    int  acquireTexture(const std::string &fullPath);
    bool ensureFallbackTexture();
    bool buildStaticBatches();

    World          m_world;
    PhysicsWorld   m_physics;
    Player         m_player;
    std::vector<Enemy> m_enemies;
    float          m_time = 0.0f;

    // ---- 导入模型（Assimp 封装层产出）----
    std::vector<ModelAsset>   m_models;
    std::vector<PropInstance> m_props;
    std::vector<StaticBatch>  m_batches;
    std::vector<Texture2D>    m_textures;
    std::unordered_map<std::string, int> m_textureCache;
    Texture2D m_fallbackTexture;
    Vec3 m_lightDir = Vec3(0.42f, 0.80f, 0.43f);   // 主光方向（指向光源）
};

} // namespace bt
