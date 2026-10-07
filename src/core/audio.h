// ============================================================================
//  audio.h — 极简音频（界面提示音）
//
//  当前阶段只需要「点一下就响一声」，因此不引入任何音频库：
//  用 Windows 自带的波形输出接口播放一段**内存里合成**的 WAV，
//  音量通过直接缩放 PCM 幅度实现（不改系统音量，避免影响玩家其他程序）。
//
//  后续接入正式音频系统（3D 定位、音频资源包解密流式解码）时，本类会被替换，
//  但 playClick() 这个界面层调用点可以保持不变。
// ============================================================================
#pragma once
#include <vector>

namespace bt {

class Audio {
public:
    bool init();
    void shutdown();

    // 0.0 ~ 1.0
    void setVolume(float v);
    float volume() const { return m_volume; }

    // 界面点击音：按当前音量即时合成并播放（不阻塞）
    void playClick();

private:
    void buildClickWav(std::vector<unsigned char> &out) const;

    float m_volume = 0.70f;
    bool  m_ready  = false;
    // 播放中的数据必须一直有效（异步播放不复制缓冲区），故用轮转池兜住
    std::vector<unsigned char> m_pool[4];
    int m_next = 0;
};

} // namespace bt
