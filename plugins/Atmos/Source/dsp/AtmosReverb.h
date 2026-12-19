// Atmos reverb engine. Header-only, JUCE-free, C++17.
// Builds and tests with plain g++ -std=c++17 -O2 (see tests/).
//
// Signal flow per channel pair:
//   input -> pre-delay (fractional, smoothed) -> 4 series allpass diffusers
//         -> 8-line feedback delay network (FDN):
//              cubic-interpolated modulated reads, one-pole damping in the loop,
//              per-line gain set exactly from RT60, orthonormal 8x8 Hadamard mix
//   + early reflections tapped from the pre-delay line
//   -> wet level compensation -> dry/wet mix
//
// Control values are updated every kChunk samples, independent of the host
// block size, so output is bit-identical for any block size (tested).
// No transcendental functions run per sample.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace atmos {

struct Parameters {
    float mix        = 0.30f;  // 0..1 linear dry/wet
    float decay      = 0.35f;  // 0..1, mapped by decaySeconds()
    float size       = 0.55f;  // 0..1, scales FDN delay lengths (live, smoothed)
    float preDelayMs = 18.0f;  // 0..250 ms
    float tone       = 0.65f;  // 0..1, loop damping cutoff 1 kHz .. 16 kHz
    float diffusion  = 0.75f;  // 0..1, input allpass gain and early-reflection level
    float modulation = 0.18f;  // 0..1, delay-line modulation depth
    int   character  = 0;      // 0 = Space, 1 = Ambient
    bool  freeze     = false;  // lossless loop, input muted
};

// ---- Public mappings (also used by the editor for value text) --------------
inline float decaySeconds(float decay01, int character) {
    const float d = std::clamp(decay01, 0.0f, 1.0f);
    return character == 1 ? 2.0f * std::pow(30.0f, d)          // Ambient: 2 .. 60 s
                          : 0.3f * std::pow(8.0f / 0.3f, d);   // Space:   0.3 .. 8 s
}
inline float sizeScale(float size01, int character) {
    const float s = std::clamp(size01, 0.0f, 1.0f);
    return character == 1 ? 0.9f + 0.8f * s    // Ambient
                          : 0.5f + 0.8f * s;   // Space
}
inline float toneCutoffHz(float tone01) {
    return 1000.0f * std::pow(16.0f, std::clamp(tone01, 0.0f, 1.0f));
}

class Reverb {
public:
    static constexpr std::size_t kLines = 8;
    static constexpr int kChunk = 32;   // control-rate interval in samples

    void setParameters(const Parameters& p) { params = p; }
    const Parameters& getParameters() const { return params; }

    // Allocates. Call from the message thread / prepareToPlay only.
    void prepare(double sr) {
        sampleRate = std::max(8000.0, sr);
        const double msToS = sampleRate / 1000.0;

        // FDN lines: max length at largest size scale + max modulation + interpolator margin.
        const double maxLineMs = kLineMs[kLines - 1] * 1.7 + kModDepthMs[1] + 1.0;
        for (auto& l : lines) l.allocate(static_cast<std::size_t>(maxLineMs * msToS) + 8);

        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t k = 0; k < 4; ++k) {
                const double maxMs = std::max(kDiffMs[0][c][k], kDiffMs[1][c][k]);
                diffusers[c][k].allocate(static_cast<std::size_t>(maxMs * msToS) + 4);
            }

        preL.allocate(static_cast<std::size_t>((250.0 + kErMs[kEr - 1] + 2.0) * msToS) + 8);
        preR.allocate(preL.buf.size());

        // LFO increments (sin/cos once here, recurrence per sample).
        for (std::size_t i = 0; i < kLines; ++i)
            for (std::size_t ch = 0; ch < 2; ++ch) {
                const double w = 2.0 * 3.14159265358979323846 * kLfoHz[i] * kLfoRateScale[ch] / sampleRate;
                lfoCos[ch][i] = static_cast<float>(std::cos(w));
                lfoSin[ch][i] = static_cast<float>(std::sin(w));
            }

        smoothCoeff = static_cast<float>(1.0 - std::exp(-kChunk / (0.05 * sampleRate))); // 50 ms
        fadeStep    = static_cast<float>(1.0 / (0.02 * sampleRate));                     // 20 ms

        reset();
    }

    // Clears all state and snaps smoothed values to the current parameters.
    void reset() {
        for (auto& l : lines) l.clear();
        for (auto& ch : diffusers) for (auto& d : ch) d.clear();
        preL.clear(); preR.clear();
        damp.fill(0.0f);
        for (std::size_t i = 0; i < kLines; ++i) {
            const double ph = 2.0 * 3.14159265358979323846 * (static_cast<double>(i) * 0.137);
            lfoC[i] = static_cast<float>(std::cos(ph));
            lfoS[i] = static_cast<float>(std::sin(ph));
        }
        activeCharacter = params.character;
        fadeGain = 1.0f; fadeDir = 0;
        computeTargets();
        cur = tgt;
        prevMix = cur.mix; prevPre = cur.preDelay; prevScale = cur.scale;
        chunkPos = 0;
    }

    // In-place stereo processing. Real-time safe.
    void process(float* left, float* right, int numSamples) {
        for (int n = 0; n < numSamples; ++n) {
            if (chunkPos == 0) controlUpdate();
            const float t = static_cast<float>(chunkPos + 1) * (1.0f / kChunk);   // ramp position inside chunk
            processSample(left[n], right[n], t);
            chunkPos = (chunkPos + 1) & (kChunk - 1);
        }
    }

    // Exposed for tests.
    static void hadamard8(float* x) {
        for (std::size_t stride = 1; stride < kLines; stride *= 2)
            for (std::size_t i = 0; i < kLines; i += 2 * stride)
                for (std::size_t j = i; j < i + stride; ++j) {
                    const float a = x[j], b = x[j + stride];
                    x[j] = a + b; x[j + stride] = a - b;
                }
        constexpr float norm = 0.35355339059327373f; // 1/sqrt(8): orthonormal, lossless
        for (std::size_t i = 0; i < kLines; ++i) x[i] *= norm;
    }
    double lineLengthSamples(std::size_t i) const { return kLineMs[i] * cur.scale * sampleRate / 1000.0; }

private:
    // ---- Tables (estimates; see docs in HANDOFF) ----------------------------
    static constexpr double kLineMs[kLines] = {31.3, 37.9, 41.7, 47.3, 53.9, 59.3, 66.1, 71.9};
    static constexpr double kDiffMs[2][2][4] = {               // [character][channel][stage]
        {{4.77, 3.59, 12.73, 9.30}, {5.13, 3.31, 11.89, 9.97}},
        {{6.83, 4.97, 17.21, 13.11}, {7.29, 4.61, 16.43, 13.87}}};
    static constexpr double kLfoHz[kLines] = {0.13, 0.17, 0.23, 0.29, 0.37, 0.41, 0.53, 0.61};
    static constexpr double kLfoRateScale[2] = {1.6, 1.0};    // [character]: Space faster, smaller
    static constexpr double kModDepthMs[2] = {0.45, 2.5};      // [character] at modulation = 1
    static constexpr std::size_t kEr = 6;
    static constexpr double kErMs[kEr]   = {7.1, 11.3, 17.9, 23.5, 31.7, 38.3};
    static constexpr float  kErGain[kEr] = {0.85f, -0.70f, 0.60f, -0.48f, 0.40f, -0.30f};
    static constexpr float  kErLevel[2]  = {0.30f, 0.12f};     // [character]
    static constexpr float  kInSign[kLines]  = {1, 1, -1, 1, -1, 1, 1, -1};
    static constexpr float  kOutL[kLines] = {1, 1, -1, -1, 1, 1, -1, -1};
    static constexpr float  kOutR[kLines] = {1, -1, 1, -1, -1, 1, -1, 1};

    struct Line {
        std::vector<float> buf; std::size_t mask = 0, w = 0;
        void allocate(std::size_t minLen) {
            std::size_t n = 1; while (n < minLen) n <<= 1;
            buf.assign(n, 0.0f); mask = n - 1; w = 0;
        }
        void clear() { std::fill(buf.begin(), buf.end(), 0.0f); w = 0; }
        void push(float x) { buf[w] = x; w = (w + 1) & mask; }
        // Read the sample written `d` samples ago (d >= 1), integer.
        float at(std::size_t d) const { return buf[(w - d) & mask]; }
        // Linear interpolation, d >= 1.
        float linear(float d) const {
            const auto i = static_cast<std::size_t>(d); const float f = d - static_cast<float>(i);
            const float a = at(i), b = at(i + 1);
            return a + f * (b - a);
        }
        // Cubic Hermite, d >= 2.
        float cubic(float d) const {
            const auto i = static_cast<std::size_t>(d); const float f = d - static_cast<float>(i);
            const float ym1 = at(i - 1), y0 = at(i), y1 = at(i + 1), y2 = at(i + 2);
            const float c1 = 0.5f * (y1 - ym1);
            const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
            const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
            return ((c3 * f + c2) * f + c1) * f + y0;
        }
    };

    struct Control {
        float mix = 0, preDelay = 0, scale = 1, damp = 1, inGain = 1, wetComp = 1, diff = 0.5f, er = 0, modDepth = 0;
        std::array<float, kLines> g{};
    };

    void computeTargets() {
        const auto ch = static_cast<std::size_t>(activeCharacter);
        const float sr = static_cast<float>(sampleRate);
        tgt.mix      = std::clamp(params.mix, 0.0f, 1.0f);
        tgt.preDelay = std::clamp(params.preDelayMs, 0.0f, 250.0f) * 0.001f * sr;
        tgt.scale    = sizeScale(params.size, activeCharacter);
        tgt.diff     = 0.30f + 0.42f * std::clamp(params.diffusion, 0.0f, 1.0f);
        tgt.er       = kErLevel[ch] * (1.0f - 0.5f * std::clamp(params.diffusion, 0.0f, 1.0f));
        tgt.modDepth = std::clamp(params.modulation, 0.0f, 1.0f) * static_cast<float>(kModDepthMs[ch]) * 0.001f * sr;

        const float t60 = decaySeconds(params.decay, activeCharacter);
        float gMean = 0.0f;
        for (std::size_t i = 0; i < kLines; ++i) {
            // Exact per-line gain for -60 dB after t60 seconds, using the nominal line length.
            const double lenS = kLineMs[i] * tgt.scale / 1000.0;
            const float g = static_cast<float>(std::pow(10.0, -3.0 * lenS / t60));
            tgt.g[i] = params.freeze ? 1.0f : g;
            gMean += g / static_cast<float>(kLines);
        }
        // Partial loudness compensation for long decays (estimate: exponent 0.25).
        tgt.wetComp = 1.6f * std::pow(std::max(1e-6f, 1.0f - gMean * gMean), 0.25f);
        tgt.damp    = params.freeze ? 1.0f
                    : static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265358979323846 * toneCutoffHz(params.tone) / sampleRate));
        tgt.inGain  = params.freeze ? 0.0f : 1.0f;
    }

    void controlUpdate() {
        // Character change: fade the wet path out, clear, switch, fade in.
        if (params.character != activeCharacter && fadeDir == 0) fadeDir = -1;
        if (fadeDir == -1 && fadeGain <= 0.0f) {
            for (auto& l : lines) l.clear();
            for (auto& c : diffusers) for (auto& d : c) d.clear();
            damp.fill(0.0f);
            activeCharacter = params.character;
            computeTargets();
            cur.scale = tgt.scale; cur.modDepth = tgt.modDepth; cur.wetComp = tgt.wetComp;
            cur.g = tgt.g; cur.diff = tgt.diff; cur.er = tgt.er;
            prevScale = cur.scale;
            fadeDir = 1;
        }
        computeTargets();
        prevMix = cur.mix; prevPre = cur.preDelay; prevScale = cur.scale;
        const float a = smoothCoeff;
        auto sm = [a](float& c, float t) { c += a * (t - c); if (std::fabs(t - c) < 1e-7f) c = t; };
        sm(cur.mix, tgt.mix); sm(cur.preDelay, tgt.preDelay); sm(cur.scale, tgt.scale);
        sm(cur.damp, tgt.damp); sm(cur.inGain, tgt.inGain); sm(cur.wetComp, tgt.wetComp);
        sm(cur.diff, tgt.diff); sm(cur.er, tgt.er); sm(cur.modDepth, tgt.modDepth);
        for (std::size_t i = 0; i < kLines; ++i) sm(cur.g[i], tgt.g[i]);

        const float msToS = static_cast<float>(sampleRate / 1000.0);
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t k = 0; k < 4; ++k)
                diffLen[c][k] = std::max<std::size_t>(1, static_cast<std::size_t>(kDiffMs[static_cast<std::size_t>(activeCharacter)][c][k] * msToS));
        for (std::size_t k = 0; k < kEr; ++k) erOffset[k] = static_cast<float>(kErMs[k]) * msToS;

        // Renormalise LFO phasors (recurrence drift).
        for (std::size_t i = 0; i < kLines; ++i) {
            const float r = 1.5f - 0.5f * (lfoC[i] * lfoC[i] + lfoS[i] * lfoS[i]);
            lfoC[i] *= r; lfoS[i] *= r;
        }
    }

    void processSample(float& left, float& right, float t) {
        const float inL = left, inR = right;
        const float mix   = prevMix + t * (cur.mix - prevMix);
        const float preD  = prevPre + t * (cur.preDelay - prevPre);
        const float scale = prevScale + t * (cur.scale - prevScale);

        // Stereo pre-delay.
        preL.push(inL); preR.push(inR);
        const float pd = 1.0f + preD;
        const float xL = preL.linear(pd) * cur.inGain;
        const float xR = preR.linear(pd) * cur.inGain;

        // Early reflections from the pre-delay lines, alternating sides with a cross-feed.
        float erL = 0.0f, erR = 0.0f;
        for (std::size_t k = 0; k < kEr; ++k) {
            const float vL = preL.linear(pd + erOffset[k]) * kErGain[k];
            const float vR = preR.linear(pd + erOffset[k]) * kErGain[k];
            if (k & 1) { erR += vR; erL += 0.4f * vR; } else { erL += vL; erR += 0.4f * vL; }
        }
        erL *= cur.er * cur.inGain; erR *= cur.er * cur.inGain;

        // Input diffusion: two decorrelated allpass chains.
        float dL = xL, dR = xR;
        for (std::size_t k = 0; k < 4; ++k) { dL = allpass(diffusers[0][k], diffLen[0][k], dL); dR = allpass(diffusers[1][k], diffLen[1][k], dR); }

        // FDN.
        const auto ch = static_cast<std::size_t>(activeCharacter);
        const float sr = static_cast<float>(sampleRate);
        std::array<float, kLines> d{}, y{};
        for (std::size_t i = 0; i < kLines; ++i) {
            // LFO recurrence (rotation).
            const float c = lfoC[i], s = lfoS[i];
            lfoC[i] = c * lfoCos[ch][i] - s * lfoSin[ch][i];
            lfoS[i] = s * lfoCos[ch][i] + c * lfoSin[ch][i];
            const float len = static_cast<float>(kLineMs[i]) * 0.001f * sr * scale + cur.modDepth * lfoS[i];
            d[i] = lines[i].cubic(std::max(2.0f, len));
            damp[i] += cur.damp * (d[i] - damp[i]);
            y[i] = damp[i] * cur.g[i];
        }
        hadamard8(y.data());
        float wetL = 0.0f, wetR = 0.0f;
        for (std::size_t i = 0; i < kLines; ++i) {
            const float inj = ((i & 1) ? dR : dL) * kInSign[i] * 0.5f;
            lines[i].push(y[i] + inj);
            wetL += d[i] * kOutL[i];
            wetR += d[i] * kOutR[i];
        }
        const float outScale = cur.wetComp * 0.35355339f;
        wetL = (wetL * outScale + erL) * fadeGain;
        wetR = (wetR * outScale + erR) * fadeGain;

        if (fadeDir != 0) {
            fadeGain += static_cast<float>(fadeDir) * fadeStep;
            if (fadeGain >= 1.0f) { fadeGain = 1.0f; fadeDir = 0; }
            if (fadeGain <= 0.0f) { fadeGain = 0.0f; }
        }

        left  = inL * (1.0f - mix) + wetL * mix;
        right = inR * (1.0f - mix) + wetR * mix;
    }

    float allpass(Line& l, std::size_t len, float x) {
        const float g = cur.diff;
        const float v = l.at(len);
        const float w = x + g * v;
        l.push(w);
        return v - g * w;
    }

    double sampleRate = 48000.0;
    Parameters params{};
    int activeCharacter = 0;

    std::array<Line, kLines> lines{};
    std::array<std::array<Line, 4>, 2> diffusers{};
    std::array<std::array<std::size_t, 4>, 2> diffLen{};
    Line preL{}, preR{};
    std::array<float, kEr> erOffset{};
    std::array<float, kLines> damp{}, lfoC{}, lfoS{};
    float lfoCos[2][kLines]{}, lfoSin[2][kLines]{};

    Control cur{}, tgt{};
    float prevMix = 0, prevPre = 0, prevScale = 1;
    float smoothCoeff = 0.1f, fadeStep = 0.001f, fadeGain = 1.0f;
    int fadeDir = 0, chunkPos = 0;
};

} // namespace atmos
