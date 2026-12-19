// Atmos DSP tests. JUCE-free; build with: g++ -std=c++17 -O2 AtmosTests.cpp -o AtmosTests
// Each test checks the engine against an independent reference (a definition or an
// exact identity), never against numbers produced by the engine itself.
#include "../Source/dsp/AtmosReverb.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
#include <xmmintrin.h>
static void flushDenormals() { _mm_setcsr(_mm_getcsr() | 0x8040); }
#else
static void flushDenormals() {}
#endif

static int failures = 0, passes = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    if (ok) { ++passes; std::printf("  ok   %s %s\n", name.c_str(), detail.c_str()); }
    else    { ++failures; std::printf("  FAIL %s %s\n", name.c_str(), detail.c_str()); }
}

using Buf = std::vector<float>;
struct Stereo { Buf l, r; };

static Stereo run(atmos::Parameters p, double sr, const Stereo& in, int block,
                  const std::function<void(atmos::Parameters&, std::size_t)>& automate = {}) {
    atmos::Reverb rv; rv.setParameters(p); rv.prepare(sr);
    Stereo out = in;
    for (std::size_t pos = 0; pos < in.l.size(); pos += static_cast<std::size_t>(block)) {
        const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), in.l.size() - pos));
        if (automate) { automate(p, pos); rv.setParameters(p); }
        rv.process(out.l.data() + pos, out.r.data() + pos, n);
    }
    return out;
}
static Stereo impulse(std::size_t n) { Stereo s{Buf(n, 0.0f), Buf(n, 0.0f)}; s.l[0] = s.r[0] = 1.0f; return s; }
static Stereo noise(std::size_t n, float amp, unsigned seed) {
    std::mt19937 g(seed); std::uniform_real_distribution<float> u(-amp, amp);
    Stereo s{Buf(n), Buf(n)}; for (std::size_t i = 0; i < n; ++i) { s.l[i] = u(g); s.r[i] = u(g); } return s;
}
static bool allFinite(const Stereo& s, float limit, float* peakOut = nullptr) {
    float pk = 0;
    for (std::size_t i = 0; i < s.l.size(); ++i) {
        if (!std::isfinite(s.l[i]) || !std::isfinite(s.r[i])) return false;
        pk = std::max(pk, std::max(std::fabs(s.l[i]), std::fabs(s.r[i])));
    }
    if (peakOut) *peakOut = pk;
    return pk < limit;
}

// RBJ band-pass (constant 0 dB peak gain), used to measure RT60 in the 1 kHz octave as in ISO 3382.
static Buf bandpass(const Buf& x, double sr, double f0, double q) {
    const double w = 2 * 3.14159265358979 * f0 / sr, al = std::sin(w) / (2 * q), a0 = 1 + al;
    const double b0 = al / a0, b2 = -al / a0, a1 = -2 * std::cos(w) / a0, a2 = (1 - al) / a0;
    Buf y(x.size()); double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double v = b0 * x[i] + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x[i]; y2 = y1; y1 = v; y[i] = float(v);
    }
    return y;
}

// RT60 from the Schroeder backward-integrated energy decay curve, fit between -5 and -25 dB (T20).
static double measureRt60(const Stereo& in, double sr) {
    const Stereo s{bandpass(in.l, sr, 1000, 1.41), bandpass(in.r, sr, 1000, 1.41)};
    const std::size_t n = s.l.size(); std::vector<double> edc(n);
    double acc = 0; for (std::size_t i = n; i-- > 0;) { acc += double(s.l[i]) * s.l[i] + double(s.r[i]) * s.r[i]; edc[i] = acc; }
    const double e0 = edc[0]; std::size_t i5 = 0, i25 = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double db = 10 * std::log10(edc[i] / e0 + 1e-300);
        if (!i5 && db <= -5) i5 = i;
        if (!i25 && db <= -25) { i25 = i; break; }
    }
    if (!i5 || !i25) return -1;
    return 60.0 / (20.0 / ((i25 - i5) / sr));
}

int main() {
    flushDenormals();
    const double rates[] = {44100.0, 48000.0, 96000.0, 192000.0};

    std::printf("Mixing matrix\n");
    {   // Orthonormality: H * H^T = I, checked column by column.
        double worst = 0;
        for (int c = 0; c < 8; ++c) {
            float e[8] = {}; e[c] = 1; atmos::Reverb::hadamard8(e);
            for (int d = 0; d < 8; ++d) { float f[8] = {}; f[d] = 1; atmos::Reverb::hadamard8(f);
                double dot = 0; for (int k = 0; k < 8; ++k) dot += double(e[k]) * f[k];
                worst = std::max(worst, std::fabs(dot - (c == d ? 1.0 : 0.0))); }
        }
        check(worst < 1e-6, "hadamard orthonormal", "max err " + std::to_string(worst));
    }

    std::printf("Silence and dry path\n");
    for (double sr : rates) {
        atmos::Parameters p; p.mix = 1.0f;
        Stereo z{Buf(8192, 0.0f), Buf(8192, 0.0f)};
        Stereo o = run(p, sr, z, 64); bool zero = true;
        for (std::size_t i = 0; i < o.l.size(); ++i) zero &= (o.l[i] == 0.0f && o.r[i] == 0.0f);
        check(zero, "silence in -> exact zero out from sample 0", "@" + std::to_string(int(sr)));
    }
    {
        atmos::Parameters p; p.mix = 0.0f; Stereo in = noise(48000, 0.5f, 1);
        Stereo o = run(p, 48000, in, 64);
        check(std::memcmp(o.l.data(), in.l.data(), in.l.size() * 4) == 0 &&
              std::memcmp(o.r.data(), in.r.data(), in.r.size() * 4) == 0, "mix 0 -> output bit-identical to input");
    }

    std::printf("Decay time (Schroeder T20 in the 1 kHz octave vs Decay setting; tone fully open)\n");
    for (int ch = 0; ch < 2; ++ch)
        for (float d : {0.2f, 0.5f}) {
            for (double sr : {48000.0, 96000.0}) {
                atmos::Parameters p; p.mix = 1; p.decay = d; p.tone = 1; p.character = ch; p.modulation = 0.0f;
                const double target = atmos::decaySeconds(d, ch);
                const std::size_t len = static_cast<std::size_t>(sr * std::min(12.0, target * 0.6 + 1.0));
                Stereo o = run(p, sr, impulse(len), 256);
                const double rt = measureRt60(o, sr), err = (rt - target) / target;
                char buf[128]; std::snprintf(buf, sizeof buf, "%s decay=%.1f @%d: target %.2fs measured %.2fs (%+.0f%%)",
                                             ch ? "Ambient" : "Space", d, int(sr), target, rt, err * 100);
                check(rt > 0 && std::fabs(err) < 0.10, "RT60", buf);
            }
        }

    std::printf("Block-size independence (bit-identical)\n");
    for (int ch = 0; ch < 2; ++ch) {
        atmos::Parameters p; p.mix = 0.7f; p.character = ch; p.modulation = 0.6f; p.decay = 0.6f;
        Stereo in = noise(48000, 0.3f, 7);
        Stereo ref = run(p, 48000, in, 64);
        for (int b : {1, 7, 4096}) {
            Stereo o = run(p, 48000, in, b);
            check(std::memcmp(o.l.data(), ref.l.data(), ref.l.size() * 4) == 0 &&
                  std::memcmp(o.r.data(), ref.r.data(), ref.r.size() * 4) == 0,
                  "block " + std::to_string(b) + " == block 64", ch ? "(Ambient)" : "(Space)");
        }
    }

    std::printf("Pre-delay\n");
    for (float ms : {0.0f, 50.0f, 250.0f}) {
        atmos::Parameters p; p.mix = 1; p.preDelayMs = ms;
        Stereo o = run(p, 48000, impulse(48000), 64);
        std::size_t first = 0; while (first < o.l.size() && std::fabs(o.l[first]) < 1e-7f && std::fabs(o.r[first]) < 1e-7f) ++first;
        const double expect = ms * 48.0, firstMs = first / 48.0;
        check(first >= expect && first <= expect + 48 * 8, "wet onset after pre-delay",
              std::to_string(ms) + " ms -> " + std::to_string(firstMs) + " ms");
    }

    std::printf("Freeze (lossless loop)\n");
    for (int ch = 0; ch < 2; ++ch) {
        atmos::Parameters p; p.mix = 1; p.character = ch; p.decay = 0.5f;
        const double sr = 48000; const std::size_t n = std::size_t(sr * 12);
        Stereo in = noise(n, 0.3f, 3);
        for (std::size_t i = std::size_t(sr * 1); i < n; ++i) in.l[i] = in.r[i] = 0;
        Stereo o = run(p, sr, in, 128, [&](atmos::Parameters& q, std::size_t pos) { q.freeze = pos >= std::size_t(sr * 0.9); });
        auto rms = [&](double t0, double t1) {
            double e = 0; const std::size_t a = std::size_t(t0 * sr), b = std::size_t(t1 * sr);
            for (std::size_t i = a; i < b; ++i) e += double(o.l[i]) * o.l[i] + double(o.r[i]) * o.r[i];
            return 10 * std::log10(e / double(b - a) + 1e-30);
        };
        const double a = rms(2, 3), b = rms(10, 11);
        char buf[96]; std::snprintf(buf, sizeof buf, "level 2-3 s %.1f dB, 10-11 s %.1f dB (diff %.2f dB)", a, b, b - a);
        check(std::fabs(b - a) < 1.5 && a > -60, ch ? "freeze holds (Ambient)" : "freeze holds (Space)", buf);
        // Release: after unfreezing, the tail decays again.
        Stereo o2 = run(p, sr, in, 128, [&](atmos::Parameters& q, std::size_t pos) { q.freeze = pos >= std::size_t(sr * 0.9) && pos < std::size_t(sr * 4); });
        double e1 = 0, e2 = 0;
        for (std::size_t i = std::size_t(sr * 3); i < std::size_t(sr * 3.5); ++i) e1 += o2.l[i] * o2.l[i];
        for (std::size_t i = std::size_t(sr * 11); i < std::size_t(sr * 11.5); ++i) e2 += o2.l[i] * o2.l[i];
        check(e2 < e1 * 1e-3, ch ? "unfreeze decays (Ambient)" : "unfreeze decays (Space)");
    }

    std::printf("Stability: hot input, longest decay, every sample rate\n");
    for (double sr : rates)
        for (int ch = 0; ch < 2; ++ch) {
            atmos::Parameters p; p.mix = 1; p.decay = 1; p.size = 1; p.modulation = 1; p.diffusion = 1; p.tone = 1; p.character = ch;
            Stereo in = noise(std::size_t(sr * 4), 4.0f, 11); // +12 dBFS noise
            float pk = 0; Stereo o = run(p, sr, in, 512);
            const bool okB = allFinite(o, 400.0f, &pk);
            check(okB, "bounded", (ch ? "Ambient @" : "Space @") + std::to_string(int(sr)) + " peak " + std::to_string(pk));
        }

    std::printf("Automation: every parameter moving every block (blocks 1, 7, 64)\n");
    for (int b : {1, 7, 64}) {
        std::mt19937 g(42); std::uniform_real_distribution<float> u(0, 1);
        atmos::Parameters p; p.mix = 0.5f;
        Stereo in = noise(48000 * 3, 0.5f, 5); float pk = 0;
        Stereo o = run(p, 48000, in, b, [&](atmos::Parameters& q, std::size_t pos) {
            if ((pos / std::size_t(b)) % 3 != 0) return;
            q.mix = u(g); q.decay = u(g); q.size = u(g); q.preDelayMs = 250 * u(g); q.tone = u(g);
            q.diffusion = u(g); q.modulation = u(g); q.character = u(g) > 0.97f ? 1 - q.character : q.character; q.freeze = u(g) > 0.98f; });
        const bool okA = allFinite(o, 100.0f, &pk);
        check(okA, "finite and bounded", "block " + std::to_string(b) + " peak " + std::to_string(pk));
    }

    std::printf("Click checks\n");
    {   // Size sweep: output of a sine through a full-wet reverb with size moving must not jump.
        atmos::Parameters p; p.mix = 1; p.modulation = 0; const double sr = 48000; const std::size_t n = std::size_t(sr * 3);
        Stereo in{Buf(n), Buf(n)}; for (std::size_t i = 0; i < n; ++i) in.l[i] = in.r[i] = 0.3f * float(std::sin(2 * 3.14159265 * 220 * i / sr));
        Stereo o = run(p, sr, in, 64, [&](atmos::Parameters& q, std::size_t pos) { q.size = (pos / 24000) % 2 ? 1.0f : 0.0f; });
        float maxStep = 0, pk = 0; for (std::size_t i = 1; i < n; ++i) { maxStep = std::max(maxStep, std::fabs(o.l[i] - o.l[i - 1])); pk = std::max(pk, std::fabs(o.l[i])); }
        // A 220 Hz sine of peak pk can step at most pk * 2*pi*220/sr per sample; allow 3x for reverb content.
        const float bound = 3.0f * pk * float(2 * 3.14159265 * 220 / sr) + 0.02f;
        check(maxStep < bound, "size jumps 0<->1 every 0.5 s: no step discontinuity",
              "max step " + std::to_string(maxStep) + " bound " + std::to_string(bound));
    }
    {   // Character switch: wet path fades out and in, no step larger than the signal allows.
        atmos::Parameters p; p.mix = 1; const double sr = 48000; const std::size_t n = std::size_t(sr * 2);
        Stereo in = noise(n, 0.2f, 9);
        Stereo o = run(p, sr, in, 64, [&](atmos::Parameters& q, std::size_t pos) { q.character = pos >= std::size_t(sr) ? 1 : 0; });
        float pkBefore = 0, around = 0;
        for (std::size_t i = std::size_t(sr * 0.5); i < std::size_t(sr * 0.99); ++i) pkBefore = std::max(pkBefore, std::fabs(o.l[i]));
        for (std::size_t i = std::size_t(sr); i < std::size_t(sr * 1.1); ++i) around = std::max(around, std::fabs(o.l[i]));
        check(around <= pkBefore * 1.5f + 1e-3f, "character switch: no burst", std::to_string(around) + " vs " + std::to_string(pkBefore));
    }

    std::printf("Stereo\n");
    {   // A left-only impulse must reach both outputs, and the two tails must be decorrelated.
        atmos::Parameters p; p.mix = 1; p.decay = 0.4f; Stereo in{Buf(96000, 0), Buf(96000, 0)}; in.l[0] = 1;
        Stereo o = run(p, 48000, in, 64); double ll = 0, rr = 0, lr = 0;
        for (std::size_t i = 4800; i < o.l.size(); ++i) { ll += o.l[i] * o.l[i]; rr += o.r[i] * o.r[i]; lr += o.l[i] * o.r[i]; }
        const double corr = lr / std::sqrt(ll * rr + 1e-30), bal = 10 * std::log10(rr / ll);
        check(std::fabs(corr) < 0.3 && std::fabs(bal) < 6, "L-only input spreads to both sides, decorrelated",
              "corr " + std::to_string(corr) + ", R/L " + std::to_string(bal) + " dB");
    }

    std::printf("CPU (informational)\n");
    for (int ch = 0; ch < 2; ++ch) {
        atmos::Parameters p; p.mix = 0.5f; p.character = ch; p.modulation = 0.5f;
        Stereo in = noise(48000 * 10, 0.3f, 1);
        atmos::Reverb rv; rv.setParameters(p); rv.prepare(48000);
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t pos = 0; pos < in.l.size(); pos += 256) rv.process(in.l.data() + pos, in.r.data() + pos, 256);
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / in.l.size();
        std::printf("  %s: %.0f ns per stereo frame = %.2f %% of one core at 48 kHz\n", ch ? "Ambient" : "Space", ns, ns * 48000 / 1e7);
    }

    std::printf("\n%d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
