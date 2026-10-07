// ============================================================================
//  uigfx.h — 程序化界面纹理（Minecraft 风格底纹与控件）
//
//  为什么不放 PNG 资源：界面底纹只是噪声和渐变，用代码生成可以保证
//    - 零外部资源文件、零解码器依赖（不引 stb_image）
//    - 确定性输出：同一个 seed 在任何机器上都是同一张图，方便截图回归
//    - 天然可平铺：周期由算法保证，不用手工修接缝
//
//  纹理语义（配合 UIRenderer 的「直采模式」）：
//    fragColor = texel * 顶点色
//  因此顶点色同时充当染色与压暗系数，一张灰度纹理能画出普通/悬停/按下三态，
//  顶点色的 alpha 又可以直接当整块的不透明度用。
// ============================================================================
#pragma once

namespace bt {

struct UIGfx {
    unsigned int dirt   = 0;   // 16x16 泥土底纹（RGB 噪声，GL_REPEAT）
    unsigned int widget = 0;   // 8x32  控件底（灰度竖向渐变 + 抖动，GL_CLAMP）
    unsigned int fade   = 0;   // 8x64  不透明度渐变（顶不透明 -> 底全透，GL_CLAMP）

    bool init();
    void shutdown();
};

} // namespace bt
