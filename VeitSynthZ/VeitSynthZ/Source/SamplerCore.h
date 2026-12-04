// Veit SynthZ sampler core (no JUCE dependency). Plays your tones unaltered, repitched by keyboard note.
#pragma once
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>

namespace veit {

struct Sample {
    std::vector<float> L, R;
    double sampleRate = 44100, root = 48; // root = MIDI note (fractional) of the recorded tone
    int loopStart = 0, loopEnd = 0;
    int frames() const { return (int)L.size(); }
};

// Parses a 16-bit PCM WAV (mono or stereo) from memory.
inline bool loadWav16(const unsigned char* d, size_t n, Sample& s) {
    if (n < 44 || std::memcmp(d, "RIFF", 4) || std::memcmp(d + 8, "WAVE", 4)) return false;
    size_t p = 12; int ch = 2, bits = 16; uint32_t sr = 44100;
    while (p + 8 <= n) {
        uint32_t sz; std::memcpy(&sz, d + p + 4, 4);
        if (!std::memcmp(d + p, "fmt ", 4)) {
            uint16_t c, b; std::memcpy(&c, d + p + 10, 2); std::memcpy(&sr, d + p + 12, 4); std::memcpy(&b, d + p + 22, 2); ch = c; bits = b;
        } else if (!std::memcmp(d + p, "data", 4)) {
            if (bits != 16 || ch < 1 || ch > 2) return false;
            size_t frames = std::min<size_t>(sz, n - p - 8) / (2 * ch);
            s.L.resize(frames); s.R.resize(frames); s.sampleRate = sr;
            const int16_t* q = (const int16_t*)(d + p + 8);
            for (size_t i = 0; i < frames; ++i) { s.L[i] = q[i*ch] / 32768.f; s.R[i] = q[i*ch + (ch - 1)] / 32768.f; }
            return true;
        }
        p += 8 + sz + (sz & 1);
    }
    return false;
}

// Scales a sample so its loudest point sits at targetPeak (level only; tone is untouched).
inline void normalize(Sample& s, float targetPeak = 0.7f) {
    float pk = 1e-9f; for (size_t i = 0; i < s.L.size(); ++i) pk = std::max({pk, std::fabs(s.L[i]), std::fabs(s.R[i])});
    float g = targetPeak / pk; for (auto& v : s.L) v *= g; for (auto& v : s.R) v *= g;
}

struct Params { float tuneCents = 0, attackMs = 4, releaseMs = 150; bool loop = true; };

class Voice {
public:
    void prepare(double hostRate) { host = hostRate; }
    bool active() const { return on || relEnv > 0.0001f; }
    int note() const { return midi; }
    void noteOn(const Sample* smp, int midiNote, float velocity, const Params& p) {
        s = smp; midi = midiNote; vel = velocity; pos = 0; on = true; env = 0; relEnv = 1;
        rate = (s->sampleRate / host) * std::pow(2.0, (midiNote - s->root + p.tuneCents / 100.0) / 12.0);
        attInc = 1.f / std::max(1.f, (float)(p.attackMs * 0.001 * host));
        relCoef = std::exp(-1.f / std::max(1.f, (float)(p.releaseMs * 0.001 * host) / 5.f));
        looping = p.loop && s->loopEnd > s->loopStart + 64;
    }
    void noteOff() { on = false; }
    void process(float& outL, float& outR) {
        outL = outR = 0; if (!s || !active()) return;
        const int N = s->frames(); const int xf = std::min(960, s->loopStart); // ~20 ms crossfade
        float l, r; fetch(pos, l, r);
        if (looping && xf > 0 && pos >= s->loopEnd - xf) {
            float t = (float)((pos - (s->loopEnd - xf)) / xf), l2, r2;
            fetch(pos - (s->loopEnd - s->loopStart), l2, r2);
            float a = std::cos(0.5f * 3.14159265f * t), b = std::sin(0.5f * 3.14159265f * t);
            l = l * a + l2 * b; r = r * a + r2 * b;
        }
        pos += rate;
        if (looping && pos >= s->loopEnd) pos -= (s->loopEnd - s->loopStart);
        if (pos >= N - 2) { on = false; relEnv = 0; }
        float g = vel;
        if (on) { env = std::min(1.f, env + attInc); g *= env; }
        else    { relEnv *= relCoef; g *= env * relEnv; if (relEnv < 0.0001f) relEnv = 0; }
        outL = l * g; outR = r * g;
    }
private:
    void fetch(double p, float& l, float& r) const { // 4-point Hermite
        int i = (int)p; float f = (float)(p - i); const int N = s->frames();
        auto at = [&](const std::vector<float>& v, int k) { return v[std::clamp(k, 0, N - 1)]; };
        auto h = [&](const std::vector<float>& v) {
            float y0 = at(v, i-1), y1 = at(v, i), y2 = at(v, i+1), y3 = at(v, i+2);
            float c0 = y1, c1 = .5f*(y2-y0), c2 = y0 - 2.5f*y1 + 2*y2 - .5f*y3, c3 = .5f*(y3-y0) + 1.5f*(y1-y2);
            return ((c3*f + c2)*f + c1)*f + c0; };
        l = h(s->L); r = h(s->R);
    }
    const Sample* s = nullptr; double host = 44100, pos = 0, rate = 1; int midi = -1;
    bool on = false, looping = true; float vel = 1, env = 0, relEnv = 0, attInc = 1, relCoef = .99f;
};
} // namespace veit
