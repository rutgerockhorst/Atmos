// Atmos reverb engine (v04). Header-only, JUCE-free, C++17.
// Builds and tests with plain g++ -std=c++17 -O2 (see tests/).
//
// Signal flow:
//   input -> pre-delay (fractional, smoothed)
//         -> early reflections: 12 taps per side, timing scaled by Size, low-passed
//         -> 4 series allpass diffusers per side (lengths scaled by Size)
//         -> [Ambient only] 2 long "bloom" allpasses per side (soft attack)
//         -> 8-line feedback delay network:
//              cubic modulated reads,
//              two-shelf damping per line (bass and treble decay set as ratios of Decay,
//              the mid gain corrected so the Decay readout holds at 1 kHz),
//              octave-up shimmer on 2 lines (replaces part of their feedback, so the loop
//              gain never rises), orthonormal 8x8 Hadamard mix
//   -> wet level compensation -> dry/wet mix, Power (input to the tank muted, tail rings on)
//
// Control values are updated every kChunk samples, independent of the host block size,
// so output is identical for any block size (tested). No transcendental functions per sample.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace atmos {

struct Parameters {   // defaults match AtmosParams.h (start-up preset "Hall")
    float mix        = 0.30f;  // 0..1 linear dry/wet
    float decay      = 0.55f;  // 0..1, mapped by decaySeconds()
    float size       = 0.60f;  // 0..1, scales delay lengths, reflections and diffusers (live, smoothed)
    float preDelayMs = 20.0f;  // 0..250 ms
    float tone       = 0.60f;  // 0..1 macro: treble decay ratio and bass decay ratio
    float diffusion  = 0.70f;  // 0..1, mapped per character by diffusionAmount()
    float modulation = 0.20f;  // 0..1, delay-line modulation depth
    float shimmer    = 0.0f;   // 0..1, octave-up share of the feedback on the shimmer lines
    int   character  = 0;      // 0 = Space, 1 = Ambient
    bool  freeze     = false;  // lossless loop, input muted
    bool  power      = true;   // false: input to the tank muted, dry passes at unity, tail rings out
};

// ---- Public mappings (also used by the editor and the tests) -------------------------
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
// Treble (top octaves) decay time as a fraction of Decay. Tone 0: 0.05, Tone 1: 1 (flat).
// The first-order shelf reaches this only at the top of the band (about x0.3 at 8 kHz for Tone 0).
inline float toneTrebleRatio(float tone01) {
    return 0.05f * std::pow(1.0f / 0.05f, std::clamp(tone01, 0.0f, 1.0f));
}
// Bass (below ~250 Hz) decay time as a fraction of Decay. Brighter settings thin the bass a little;
// Ambient always trims more, so long tails do not turn into a drone.
inline float toneBassRatio(float tone01, int character) {
    const float t = std::clamp(tone01, 0.0f, 1.0f);
    return character == 1 ? 0.90f - 0.40f * t : 1.00f - 0.25f * t;
}
// Internal diffusion amount 0..1 (document: Space 0-85 %, Ambient 50-100 %).
inline float diffusionAmount(float diff01, int character) {
    const float d = std::clamp(diff01, 0.0f, 1.0f);
    return character == 1 ? 0.5f + 0.5f * d : 0.85f * d;
}
// Knob 0..1 -> share of the shimmer lines' feedback that is pitch-shifted (100 % knob = 0.7, by ear).
inline float shimmerAmount(float shim01) { return 0.7f * std::clamp(shim01, 0.0f, 1.0f); }
inline const char* toneWord(float tone01) {
    return tone01 < 0.2f ? "Dark" : tone01 < 0.45f ? "Warm" : tone01 < 0.75f ? "Neutral" : "Bright";
}

class Reverb {
public:
    static constexpr std::size_t kLines = 8;
    static constexpr std::size_t kEr = 12;
    static constexpr int kChunk = 32;   // control-rate interval in samples

    Reverb() {
        for (std::size_t i = 0; i <= kWinTable; ++i)   // Hann window, built once (message thread)
            hann[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / kWinTable));
    }

    void setParameters(const Parameters& p) { params = p; }
    const Parameters& getParameters() const { return params; }

    // Allocates. Call from the message thread / prepareToPlay only.
    void prepare(double sr) {
        sampleRate = std::max(8000.0, sr);
        const double msToSamples = sampleRate / 1000.0;
        constexpr double maxScale = 1.7;

        const double maxLineMs = kLineMs[kLines - 1] * maxScale + kModDepthMs[1] + 1.0;
        for (auto& l : lines) l.allocate(static_cast<std::size_t>(maxLineMs * msToSamples) + 8);
        for (std::size_t c = 0; c < 2; ++c) {
            for (std::size_t k = 0; k < 4; ++k) diffusers[c][k].allocate(static_cast<std::size_t>(kDiffMs[c][k] * maxScale * msToSamples) + 8);
            for (std::size_t k = 0; k < 2; ++k) bloom[c][k].allocate(static_cast<std::size_t>(kBloomMs[c][k] * maxScale * msToSamples) + 8);
        }
        const double maxErMs = std::max(kErMs[0][kEr - 1], kErMs[1][kEr - 1]) * maxScale;
        preL.allocate(static_cast<std::size_t>((250.0 + maxErMs + 2.0) * msToSamples) + 8);
        preR.allocate(preL.buf.size());
        erInL.allocate(preL.buf.size()); erInR.allocate(preL.buf.size());
        for (std::size_t k = 0; k < kEr; ++k)
            erGain[k] = static_cast<float>(((k & 1) ? -0.9 : 0.9) / (1.0 + kErMs[0][k] / 12.0));
        for (auto& s : shifters) s.prepare(sampleRate);

        for (std::size_t i = 0; i < kLines; ++i)
            for (std::size_t ch = 0; ch < 2; ++ch) {
                const double w = 2.0 * kPi * kLfoHz[i] * kLfoRateScale[ch] / sampleRate;
                lfoCos[ch][i] = static_cast<float>(std::cos(w));
                lfoSin[ch][i] = static_cast<float>(std::sin(w));
            }

        // Damping shelves: fixed corner frequencies; per-line gains change at control rate.
        aTreble = onePole(kTrebleHz);
        aBass   = onePole(kBassHz);
        aEr     = onePole(std::min(6500.0, 0.4 * sampleRate));
        const double wMid = 2.0 * kPi * 1000.0 / sampleRate;
        const double wLow = 2.0 * kPi * kBassRefHz / sampleRate;
        hTrebleMid = onePoleResponse(aTreble, wMid);
        hBassMid   = onePoleResponse(aBass, wMid);
        hTrebleLow = onePoleResponse(aTreble, wLow);
        hBassLow   = onePoleResponse(aBass, wLow);

        smoothCoeff = static_cast<float>(1.0 - std::exp(-kChunk / (0.05 * sampleRate))); // 50 ms
        fadeStep    = static_cast<float>(1.0 / (0.02 * sampleRate));                     // 20 ms
        reset();
    }

    // Clears all state and snaps smoothed values to the current parameters.
    void reset() {
        clearTank();
        preL.clear(); preR.clear(); erInL.clear(); erInR.clear();
        erLp.fill(0.0f);
        for (std::size_t i = 0; i < kLines; ++i) {
            const double ph = 2.0 * kPi * (static_cast<double>(i) * 0.137);
            lfoC[i] = static_cast<float>(std::cos(ph));
            lfoS[i] = static_cast<float>(std::sin(ph));
        }
        activeCharacter = params.character;
        fadeGain = 1.0f; fadeDir = 0;
        targetsValid = false;
        computeTargets();
        cur = tgt;
        prevMix = cur.mix; prevPre = cur.preDelay; prevScale = cur.scale; prevPower = cur.power;
        chunkPos = 0;
    }

    // In-place stereo processing. Real-time safe.
    void process(float* left, float* right, int numSamples) {
        for (int n = 0; n < numSamples; ++n) {
            if (chunkPos == 0) controlUpdate();
            const float t = static_cast<float>(chunkPos + 1) * (1.0f / kChunk);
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
    static bool isShimmerLine(std::size_t i) { return i == 1 || i == 5; }

private:
    static constexpr double kPi = 3.14159265358979323846;

    // ---- Tables (estimates; see HANDOFF.md) ------------------------------------------
    static constexpr double kLineMs[kLines]   = {31.3, 37.9, 41.7, 47.3, 53.9, 59.3, 66.1, 71.9};
    static constexpr double kDiffMs[2][4]  = {{4.77, 3.59, 12.73, 9.30}, {5.13, 3.31, 11.89, 9.97}}; // [side][stage]
    static constexpr double kBloomMs[2][2] = {{37.3, 59.1}, {41.9, 53.7}};                    // [side][stage], Ambient
    static constexpr double kLfoHz[kLines] = {0.13, 0.17, 0.23, 0.29, 0.37, 0.41, 0.53, 0.61};
    static constexpr double kLfoRateScale[2] = {1.6, 1.0};    // [character]
    static constexpr double kModDepthMs[2] = {0.45, 2.5};      // [character] at modulation = 1
    static constexpr double kErMs[2][kEr] = {                  // [side][tap], at size scale 1
        {3.1, 5.9, 8.3, 11.7, 14.2, 17.9, 21.4, 26.1, 30.7, 35.3, 41.9, 47.6},
        {4.0, 6.7, 9.6, 12.4, 15.8, 19.3, 23.0, 27.4, 32.2, 37.9, 43.1, 49.8}};
    static constexpr float  kErLevel[2]  = {0.32f, 0.08f};     // [character]
    static constexpr float  kErCross     = 0.3f;               // share of the opposite side in each tap
    static constexpr float  kInSign[kLines]  = {1, 1, -1, 1, -1, 1, 1, -1};
    static constexpr float  kOutL[kLines] = {1, 1, -1, -1, 1, 1, -1, -1};
    static constexpr float  kOutR[kLines] = {1, -1, 1, -1, -1, 1, -1, 1};
    static constexpr double kTrebleHz = 4000.0, kBassHz = 250.0, kBassRefHz = 100.0;
    static constexpr std::size_t kWinTable = 1024;

    struct Line {
        std::vector<float> buf; std::size_t mask = 0, w = 0;
        void allocate(std::size_t minLen) {
            std::size_t n = 1; while (n < minLen) n <<= 1;
            buf.assign(n, 0.0f); mask = n - 1; w = 0;
        }
        void clear() { std::fill(buf.begin(), buf.end(), 0.0f); w = 0; }
        void push(float x) { buf[w] = x; w = (w + 1) & mask; }
        float at(std::size_t d) const { return buf[(w - d) & mask]; }           // written d samples ago, d >= 1
        float linear(float d) const {                                            // d >= 1
            const auto i = static_cast<std::size_t>(d); const float f = d - static_cast<float>(i);
            const float a = at(i), b = at(i + 1);
            return a + f * (b - a);
        }
        float cubic(float d) const {                                             // Hermite, d >= 2
            const auto i = static_cast<std::size_t>(d); const float f = d - static_cast<float>(i);
            const float ym1 = at(i - 1), y0 = at(i), y1 = at(i + 1), y2 = at(i + 2);
            const float c1 = 0.5f * (y1 - ym1);
            const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
            const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
            return ((c3 * f + c2) * f + c1) * f + y0;
        }
    };

    // Octave-up shifter: two Hann-windowed read heads crossing a 60 ms window at double speed.
    // The windows sum to 1, so the output never exceeds the largest input in the window.
    // Its input is band-limited (two-pole low-pass, one-pole high-pass): content above ~9 kHz would
    // fold back after the double-speed read, and octaves of rumble would pile up.
    struct Shifter {
        Line buf; float phase = 0, inc = 0, win = 0, lp1 = 0, lp2 = 0, hp = 0, aLp = 0, aHp = 0;
        void prepare(double sr) {
            win = static_cast<float>(0.060 * sr); inc = 1.0f / win;
            buf.allocate(static_cast<std::size_t>(win) + 8);
            aLp = static_cast<float>(1.0 - std::exp(-2.0 * kPi * std::min(9000.0, 0.19 * sr) / sr));
            aHp = static_cast<float>(1.0 - std::exp(-2.0 * kPi * 180.0 / sr));
        }
        void clear() { buf.clear(); phase = 0; lp1 = lp2 = hp = 0; }
    };

    struct Control {
        float mix = 0, preDelay = 0, scale = 1, inGain = 1, wetComp = 1, diff = 0.5f, er = 0, modDepth = 0,
              shim = 0, power = 1;
        std::array<float, kLines> g{}, rhoT{}, rhoB{};
    };

    float onePole(double hz) const { return static_cast<float>(1.0 - std::exp(-2.0 * kPi * hz / sampleRate)); }
    static std::complex<double> onePoleResponse(float a, double w) {
        return static_cast<double>(a) / (1.0 - (1.0 - static_cast<double>(a)) * std::polar(1.0, -w));
    }

    // x such that |1 + x*H| = m, the root nearest 0 (x <= 0 for m <= 1).
    static double solveShelf(std::complex<double> H, double m) {
        const double hr = H.real(), h2 = std::norm(H);
        const double disc = hr * hr - h2 * (1.0 - m * m);
        return disc <= 0.0 ? -hr / h2 : (-hr + std::sqrt(disc)) / h2;
    }

    void clearTank() {
        for (auto& l : lines) l.clear();
        for (auto& c : diffusers) for (auto& d : c) d.clear();
        for (auto& c : bloom) for (auto& d : c) d.clear();
        for (auto& s : shifters) s.clear();
        lpT.fill(0.0f); lpB.fill(0.0f);
    }

    static bool sameParams(const Parameters& a, const Parameters& b) {
        return a.mix == b.mix && a.decay == b.decay && a.size == b.size && a.preDelayMs == b.preDelayMs
            && a.tone == b.tone && a.diffusion == b.diffusion && a.modulation == b.modulation
            && a.shimmer == b.shimmer && a.character == b.character && a.freeze == b.freeze && a.power == b.power;
    }

    void computeTargets() {
        if (targetsValid && targetsChar == activeCharacter && sameParams(params, targetsFor)) return;  // nothing moved
        targetsValid = true; targetsChar = activeCharacter; targetsFor = params;
        const int chI = activeCharacter;
        const auto ch = static_cast<std::size_t>(chI);
        const float sr = static_cast<float>(sampleRate);
        const bool on = params.power;
        const bool frozen = params.freeze && on;   // Power off releases Freeze so the tail can end

        tgt.mix      = std::clamp(params.mix, 0.0f, 1.0f);
        tgt.power    = on ? 1.0f : 0.0f;
        tgt.preDelay = std::clamp(params.preDelayMs, 0.0f, 250.0f) * 0.001f * sr;
        tgt.scale    = sizeScale(params.size, chI);
        tgt.diff     = diffusionAmount(params.diffusion, chI);
        tgt.er       = kErLevel[ch];
        tgt.modDepth = frozen ? 0.0f : std::clamp(params.modulation, 0.0f, 1.0f) * static_cast<float>(kModDepthMs[ch]) * 0.001f * sr;
        tgt.shim     = frozen ? 0.0f : shimmerAmount(params.shimmer);
        tgt.inGain   = (frozen || !on) ? 0.0f : 1.0f;

        const double t60 = decaySeconds(params.decay, chI);
        const double rT = toneTrebleRatio(params.tone), rB = toneBassRatio(params.tone, chI);
        float gMean = 0.0f;
        for (std::size_t i = 0; i < kLines; ++i) {
            const double lenS = kLineMs[i] * tgt.scale / 1000.0;
            const double gMid = std::pow(10.0, -3.0 * lenS / t60);
            const double rhoT = std::pow(10.0, -3.0 * lenS * (1.0 / (rT * t60) - 1.0 / t60));  // <= 1
            const double gBass = std::pow(10.0, -3.0 * lenS / (rB * t60));
            // The first-order shelves leak some of their loss into 1 kHz. Solve, by a few fixed-point
            // steps, for the mid gain g and bass shelf rhoB that put the loop gain exactly on target at
            // 1 kHz (Decay) and at 100 Hz (bass ratio). Both shelves stay <= 1 and g < 1: stable.
            double rhoB = gBass / gMid, g = gMid;
            for (int it = 0; it < 3; ++it) {
                const double leak = std::abs((rhoT + (1.0 - rhoT) * hTrebleMid) * (1.0 + (rhoB - 1.0) * hBassMid));
                g = std::min(0.99995, gMid / std::max(1e-9, leak));
                const double m = gBass / (g * std::abs(rhoT + (1.0 - rhoT) * hTrebleLow));   // wanted |bass shelf| at 100 Hz
                rhoB = 1.0 + solveShelf(hBassLow, std::min(1.0, m));
            }
            rhoB = std::clamp(rhoB, 0.0, 1.0);
            tgt.g[i]    = frozen ? 1.0f : static_cast<float>(g);
            tgt.rhoT[i] = frozen ? 1.0f : static_cast<float>(rhoT);
            tgt.rhoB[i] = frozen ? 1.0f : static_cast<float>(rhoB);
            gMean += static_cast<float>(gMid) / static_cast<float>(kLines);
        }
        // Partial loudness compensation for long decays (estimate: exponent 0.25).
        tgt.wetComp = 1.6f * std::pow(std::max(1e-6f, 1.0f - gMean * gMean), 0.25f);
    }

    void controlUpdate() {
        // Character change: fade the wet path out, clear, switch, fade in.
        if (params.character != activeCharacter && fadeDir == 0) fadeDir = -1;
        if (fadeDir == -1 && fadeGain <= 0.0f) {
            clearTank();
            erLp.fill(0.0f);
            activeCharacter = params.character;
            computeTargets();
            cur.scale = tgt.scale; cur.modDepth = tgt.modDepth; cur.wetComp = tgt.wetComp;
            cur.g = tgt.g; cur.rhoT = tgt.rhoT; cur.rhoB = tgt.rhoB; cur.diff = tgt.diff; cur.er = tgt.er;
            prevScale = cur.scale;
            fadeDir = 1;
        }
        computeTargets();
        prevMix = cur.mix; prevPre = cur.preDelay; prevScale = cur.scale; prevPower = cur.power;
        const float a = smoothCoeff;
        // Snap when a step no longer changes the value (near 1.0 the increment rounds away, so a smoother
        // can stall short of its target) or when within a relative 1e-6. Freeze needs gains of exactly 1.
        auto sm = [a](float& c, float t) { const float o = c; c += a * (t - c); if (c == o || std::fabs(t - c) <= 1e-6f * std::max(1.0f, std::fabs(t))) c = t; };
        sm(cur.mix, tgt.mix); sm(cur.preDelay, tgt.preDelay); sm(cur.scale, tgt.scale);
        sm(cur.inGain, tgt.inGain); sm(cur.wetComp, tgt.wetComp); sm(cur.power, tgt.power);
        sm(cur.diff, tgt.diff); sm(cur.er, tgt.er); sm(cur.modDepth, tgt.modDepth); sm(cur.shim, tgt.shim);
        for (std::size_t i = 0; i < kLines; ++i) { sm(cur.g[i], tgt.g[i]); sm(cur.rhoT[i], tgt.rhoT[i]); sm(cur.rhoB[i], tgt.rhoB[i]); }

        // Frozen and settled: read every loop delay at whole samples, so no interpolation dulls the pad.
        exactLoop = params.freeze && params.power && cur.modDepth == 0.0f && cur.g[0] == 1.0f;
        msToS = static_cast<float>(sampleRate / 1000.0);
        diffG  = 0.80f * cur.diff;
        bloomG = 0.30f + 0.40f * cur.diff;

        for (std::size_t i = 0; i < kLines; ++i) {      // renormalise LFO phasors (recurrence drift)
            const float r = 1.5f - 0.5f * (lfoC[i] * lfoC[i] + lfoS[i] * lfoS[i]);
            lfoC[i] *= r; lfoS[i] *= r;
        }
    }

    static float allpass(Line& l, float len, float g, float x) {   // fractional length, len >= 1
        const float v = l.linear(len);
        const float w = x + g * v;
        l.push(w);
        return v - g * w;
    }

    float shift(Shifter& s, float x) {
        s.lp1 += s.aLp * (x - s.lp1); s.lp2 += s.aLp * (s.lp1 - s.lp2);
        s.hp  += s.aHp * (s.lp2 - s.hp);
        s.buf.push(s.lp2 - s.hp);
        float out = 0.0f;
        for (int h = 0; h < 2; ++h) {
            float p = s.phase + 0.5f * static_cast<float>(h); if (p >= 1.0f) p -= 1.0f;
            const float d = 2.0f + (1.0f - p) * s.win;           // delay shrinks 1 sample per sample: double speed
            const float wp = p * static_cast<float>(kWinTable);
            const auto wi = static_cast<std::size_t>(wp);
            const float wf = wp - static_cast<float>(wi);
            const float w = hann[wi] + wf * (hann[std::min(wi + 1, kWinTable)] - hann[wi]);
            out += w * s.buf.linear(d);
        }
        s.phase += s.inc; if (s.phase >= 1.0f) s.phase -= 1.0f;
        return out;
    }

    void processSample(float& left, float& right, float t) {
        const float inL = left, inR = right;
        const float mix   = prevMix + t * (cur.mix - prevMix);
        const float preD  = prevPre + t * (cur.preDelay - prevPre);
        const float scale = prevScale + t * (cur.scale - prevScale);
        const float pwr   = prevPower + t * (cur.power - prevPower);
        const bool ambient = activeCharacter == 1;

        // Stereo pre-delay.
        preL.push(inL); preR.push(inR);
        const float pd = 1.0f + preD;
        const float xL = preL.linear(pd) * cur.inGain;
        const float xR = preR.linear(pd) * cur.inGain;

        // Early reflections: own pattern per side, timing scaled by Size, low-passed.
        // Each side's taps read its own input plus kErCross of the other, mixed once into its own line.
        erInL.push(inL + kErCross * inR); erInR.push(inR + kErCross * inL);
        float erL = 0.0f, erR = 0.0f;
        const float erScale = scale * msToS;
        for (std::size_t k = 0; k < kEr; ++k) {
            erL += erGain[k] * erInL.linear(pd + static_cast<float>(kErMs[0][k]) * erScale);
            erR += erGain[k] * erInR.linear(pd + static_cast<float>(kErMs[1][k]) * erScale);
        }
        const float erG = cur.er * cur.inGain;
        erLp[0] += aEr * (erL * erG - erLp[0]);
        erLp[1] += aEr * (erR * erG - erLp[1]);

        // Input diffusion: two decorrelated allpass chains; then Ambient bloom.
        float dL = xL, dR = xR;
        for (std::size_t k = 0; k < 4; ++k) {
            dL = allpass(diffusers[0][k], static_cast<float>(kDiffMs[0][k]) * erScale, diffG, dL);
            dR = allpass(diffusers[1][k], static_cast<float>(kDiffMs[1][k]) * erScale, diffG, dR);
        }
        if (ambient)
            for (std::size_t k = 0; k < 2; ++k) {
                dL = allpass(bloom[0][k], static_cast<float>(kBloomMs[0][k]) * erScale, bloomG, dL);
                dR = allpass(bloom[1][k], static_cast<float>(kBloomMs[1][k]) * erScale, bloomG, dR);
            }

        // FDN.
        const auto ch = static_cast<std::size_t>(activeCharacter);
        std::array<float, kLines> d{}, y{};
        for (std::size_t i = 0; i < kLines; ++i) {
            const float c = lfoC[i], s = lfoS[i];
            lfoC[i] = c * lfoCos[ch][i] - s * lfoSin[ch][i];
            lfoS[i] = s * lfoCos[ch][i] + c * lfoSin[ch][i];
            const float len = static_cast<float>(kLineMs[i]) * erScale + cur.modDepth * lfoS[i];
            float v = exactLoop ? lines[i].at(static_cast<std::size_t>(len + 0.5f)) : lines[i].cubic(std::max(2.0f, len));
            d[i] = v;
            // Two shelves: treble (LF gain 1, HF gain rhoT), then bass (HF gain 1, LF gain rhoB).
            lpT[i] += aTreble * (v - lpT[i]);
            const float s1 = cur.rhoT[i] * v + (1.0f - cur.rhoT[i]) * lpT[i];
            lpB[i] += aBass * (s1 - lpB[i]);
            float s2 = s1 + (cur.rhoB[i] - 1.0f) * lpB[i];
            if (isShimmerLine(i) && (cur.shim > 0.0f || tgt.shim > 0.0f)) {
                const float sv = shift(shifters[i], s2);
                s2 += cur.shim * (sv - s2);                       // replace, not add: loop gain unchanged
            }
            y[i] = s2 * cur.g[i];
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
        wetL = (wetL * outScale + erLp[0]) * fadeGain;
        wetR = (wetR * outScale + erLp[1]) * fadeGain;

        if (fadeDir != 0) {
            fadeGain += static_cast<float>(fadeDir) * fadeStep;
            if (fadeGain >= 1.0f) { fadeGain = 1.0f; fadeDir = 0; }
            if (fadeGain <= 0.0f) { fadeGain = 0.0f; }
        }

        // Power on: dry*(1-mix) + wet*mix. Power off: dry at unity, the tail keeps its level and dies away.
        const float dryG = 1.0f - mix * pwr;
        left  = inL * dryG + wetL * mix;
        right = inR * dryG + wetR * mix;
    }

    double sampleRate = 48000.0;
    Parameters params{};
    int activeCharacter = 0;

    std::array<Line, kLines> lines{};
    std::array<std::array<Line, 4>, 2> diffusers{};
    std::array<std::array<Line, 2>, 2> bloom{};
    std::array<Shifter, kLines> shifters{};   // only the shimmer lines use theirs
    Line preL{}, preR{}, erInL{}, erInR{};
    std::array<float, kEr> erGain{};
    std::array<float, kLines> lpT{}, lpB{}, lfoC{}, lfoS{};
    std::array<float, 2> erLp{};
    float lfoCos[2][kLines]{}, lfoSin[2][kLines]{};
    float hann[kWinTable + 1]{};
    std::complex<double> hTrebleMid{1.0, 0.0}, hBassMid{1.0, 0.0}, hTrebleLow{1.0, 0.0}, hBassLow{1.0, 0.0};
    float aTreble = 0.3f, aBass = 0.03f, aEr = 0.5f;

    Control cur{}, tgt{};
    float prevMix = 0, prevPre = 0, prevScale = 1, prevPower = 1;
    float msToS = 48.0f, diffG = 0.5f, bloomG = 0.5f;
    bool exactLoop = false, targetsValid = false;
    int targetsChar = -1;
    Parameters targetsFor{};
    float smoothCoeff = 0.1f, fadeStep = 0.001f, fadeGain = 1.0f;
    int fadeDir = 0, chunkPos = 0;
};

} // namespace atmos
