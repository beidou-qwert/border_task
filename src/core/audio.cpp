// ============================================================================
//  audio.cpp — 极简音频实现
// ============================================================================
#include "audio.h"
#include "log.h"

#include <windows.h>
#include <mmsystem.h>

#include <cmath>
#include <cstring>

namespace bt {

namespace {

const int    kSampleRate = 22050;
const int    kBitsPerSample = 16;
const int    kChannels = 1;
const double kClickMs = 55.0;      // 提示音时长
const double kClickHz = 1180.0;    // 音高：短促、明亮，不刺耳
const double kDecay   = 68.0;      // 衰减系数，越大收得越快

void put16(std::vector<unsigned char> &b, size_t off, unsigned v) {
    b[off + 0] = static_cast<unsigned char>(v & 0xFF);
    b[off + 1] = static_cast<unsigned char>((v >> 8) & 0xFF);
}

void put32(std::vector<unsigned char> &b, size_t off, unsigned v) {
    b[off + 0] = static_cast<unsigned char>(v & 0xFF);
    b[off + 1] = static_cast<unsigned char>((v >> 8) & 0xFF);
    b[off + 2] = static_cast<unsigned char>((v >> 16) & 0xFF);
    b[off + 3] = static_cast<unsigned char>((v >> 24) & 0xFF);
}

} // namespace

bool Audio::init() {
    // 只做一次「设备能否打开」的探测：打开又立刻关掉，不留驻
    m_ready = (waveOutGetNumDevs() > 0);
    if (!m_ready) {
        BT_WARN("audio: no wave output device, UI sounds disabled");
    } else {
        BT_INFO("audio ready: %d wave-out device(s), %.0f Hz click synth", 
                static_cast<int>(waveOutGetNumDevs()), static_cast<double>(kSampleRate));
    }
    return m_ready;
}

void Audio::shutdown() {
    if (m_ready) {
        PlaySoundA(nullptr, nullptr, 0);     // 停止当前播放并释放内部缓冲引用
    }
    m_ready = false;
    for (auto &b : m_pool) { std::vector<unsigned char>().swap(b); }
}

void Audio::setVolume(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    m_volume = v;
}

void Audio::buildClickWav(std::vector<unsigned char> &out) const {
    const int frames = static_cast<int>(kSampleRate * kClickMs / 1000.0);
    const int dataBytes = frames * (kBitsPerSample / 8) * kChannels;
    const int byteRate = kSampleRate * kChannels * (kBitsPerSample / 8);

    out.assign(static_cast<size_t>(44 + dataBytes), 0);

    std::memcpy(&out[0], "RIFF", 4);
    put32(out, 4, static_cast<unsigned>(36 + dataBytes));
    std::memcpy(&out[8], "WAVE", 4);
    std::memcpy(&out[12], "fmt ", 4);
    put32(out, 16, 16);                                   // fmt 块长度
    put16(out, 20, 1);                                    // PCM
    put16(out, 22, static_cast<unsigned>(kChannels));
    put32(out, 24, static_cast<unsigned>(kSampleRate));
    put32(out, 28, static_cast<unsigned>(byteRate));
    put16(out, 32, static_cast<unsigned>(kChannels * kBitsPerSample / 8));
    put16(out, 34, static_cast<unsigned>(kBitsPerSample));
    std::memcpy(&out[36], "data", 4);
    put32(out, 40, static_cast<unsigned>(dataBytes));

    const double amp = 0.34 * static_cast<double>(m_volume);
    const double pi2 = 6.283185307179586;

    for (int i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / kSampleRate;
        double env = std::exp(-t * kDecay);
        if (t < 0.0015) env *= t / 0.0015;                // 极短淡入，去掉爆音

        const double s = std::sin(pi2 * kClickHz * t) * env * amp;
        int v = static_cast<int>(s * 32767.0);
        if (v > 32767)  v = 32767;
        if (v < -32768) v = -32768;

        const size_t off = 44 + static_cast<size_t>(i) * 2;
        out[off + 0] = static_cast<unsigned char>(static_cast<unsigned short>(v) & 0xFF);
        out[off + 1] = static_cast<unsigned char>((static_cast<unsigned short>(v) >> 8) & 0xFF);
    }
}

void Audio::playClick() {
    if (!m_ready || m_volume <= 0.001f) return;

    std::vector<unsigned char> &buf = m_pool[m_next];
    m_next = (m_next + 1) % 4;
    buildClickWav(buf);

    PlaySoundA(reinterpret_cast<LPCSTR>(buf.data()), nullptr,
               SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

} // namespace bt
