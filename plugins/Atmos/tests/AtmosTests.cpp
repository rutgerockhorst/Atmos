// Atmos DSP tests. JUCE-free; build with: g++ -std=c++17 -O2 AtmosTests.cpp -o AtmosTests
// Each test checks the engine against an independent reference (a definition or an
// exact identity), never against numbers produced by the engine itself.
#include "../Source/dsp/AtmosReverb.h"
#include "../Source/AtmosParams.h"
#include "../Source/AtmosPresets.h"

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

// Octave band for decay measurement: three cascaded band-passes (6th order). A single 2nd-order
// band-pass lets slower-decaying energy from neighbouring octaves leak in and dominate the late
// part of the curve (it overstated bass decay by up to 1.7x on a single comb with a known answer).
static Buf octave(const Buf& x, double sr, double f0) { return bandpass(bandpass(bandpass(x, sr, f0, 1.41), sr, f0, 1.41), sr, f0, 1.41); }

// RT60 from the Schroeder backward-integrated energy decay curve, fit between -5 and -25 dB (T20).
static double measureRt60(const Stereo& in, double sr, double f0 = 1000) {
    const Stereo s{octave(in.l, sr, f0), octave(in.r, sr, f0)};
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
            q.diffusion = u(g); q.modulation = u(g); q.shimmer = u(g); q.power = u(g) > 0.05f; q.character = u(g) > 0.97f ? 1 - q.character : q.character; q.freeze = u(g) > 0.98f; });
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

    std::printf("Decay per band (v04 damping): Decay holds at 1 kHz for every Tone; bass and treble follow the Tone macro\n");
    for (int ch = 0; ch < 2; ++ch)
        for (float tone : {0.0f, 0.6f, 1.0f})
            for (double sr : {48000.0, 96000.0}) {
                atmos::Parameters p; p.mix = 1; p.decay = ch ? 0.35f : 0.6f; p.tone = tone; p.character = ch; p.modulation = 0.0f;
                const double target = atmos::decaySeconds(p.decay, ch);
                Stereo o = run(p, sr, impulse(std::size_t(sr * (target * 0.75 + 1.0))), 256);
                const double r1k = measureRt60(o, sr, 1000), r125 = measureRt60(o, sr, 125), r8k = measureRt60(o, sr, 8000);
                const double bass = r125 / r1k, wantBass = atmos::toneBassRatio(tone, ch), treble = r8k / r1k;
                char buf[200]; std::snprintf(buf, sizeof buf, "%s tone %.1f @%d: 1k %.2fs (set %.2fs), bass x%.2f (want x%.2f), 8k x%.2f",
                                             ch ? "Ambient" : "Space", tone, int(sr), r1k, target, bass, wantBass, treble);
                check(r1k > 0 && std::fabs(r1k - target) / target < 0.10, "RT60 at 1 kHz", buf);
                check(r125 > 0 && std::fabs(bass - wantBass) < 0.15, "bass decay ratio", buf);
                if (tone == 0.0f) check(treble < 0.35, "Tone 0: treble decays much faster", buf);
                if (tone == 1.0f && sr >= 96000) check(treble > 0.85, "Tone 1: treble close to flat", buf);
            }

    std::printf("Freeze over 60 s keeps its top end (v03 lost about 10 dB at 8 kHz)\n");
    for (int ch = 0; ch < 2; ++ch) {
        atmos::Parameters p; p.mix = 1; p.character = ch; p.decay = 0.5f; p.modulation = 1.0f; p.shimmer = 0.5f;
        const double sr = 48000; const std::size_t n = std::size_t(sr * 63);
        Stereo in = noise(n, 0.3f, 4);
        for (std::size_t i = std::size_t(sr * 2); i < n; ++i) in.l[i] = in.r[i] = 0;
        Stereo o = run(p, sr, in, 256, [&](atmos::Parameters& q, std::size_t pos) { q.freeze = pos >= std::size_t(sr * 1.9); });
        auto band = [&](double f0, double t0, double t1) {
            const Buf y = bandpass(o.l, sr, f0, 1.41); double e = 0;
            for (std::size_t i = std::size_t(t0 * sr); i < std::size_t(t1 * sr); ++i) e += double(y[i]) * y[i];
            return 10 * std::log10(e + 1e-30);
        };
        const double d1 = band(1000, 61, 62) - band(1000, 4, 5), d8 = band(8000, 61, 62) - band(8000, 4, 5);
        char buf[120]; std::snprintf(buf, sizeof buf, "4-5 s -> 61-62 s: 1 kHz %+.2f dB, 8 kHz %+.2f dB", d1, d8);
        check(std::fabs(d1) < 1.0 && std::fabs(d8) < 1.0, ch ? "freeze 60 s (Ambient, mod and shimmer on)" : "freeze 60 s (Space, mod and shimmer on)", buf);
    }

    std::printf("Diffusion has a useful range (normalised echo density, Abel & Huang)\n");
    {
        auto densityMs = [](float diff) {   // time at which the impulse response first looks Gaussian (NED >= 0.9)
            atmos::Parameters p; p.mix = 1; p.diffusion = diff; p.size = 0.8f; p.decay = 0.6f; p.modulation = 0;
            const double sr = 48000; Stereo o = run(p, sr, impulse(std::size_t(sr)), 256);
            const int w = int(0.02 * sr);
            for (std::size_t st = 0; st + std::size_t(w) < o.l.size(); st += std::size_t(w / 4)) {
                double m = 0; for (int i = 0; i < w; ++i) m += double(o.l[st + std::size_t(i)]) * o.l[st + std::size_t(i)];
                const double sd = std::sqrt(m / w); int c = 0;
                for (int i = 0; i < w; ++i) if (std::fabs(o.l[st + std::size_t(i)]) > sd) ++c;
                if (double(c) / w / 0.3173 >= 0.9) return (double(st) + w / 2.0) / sr * 1000.0;
            }
            return 1e9;
        };
        const double a = densityMs(0.0f), b = densityMs(0.5f), c = densityMs(1.0f);
        char buf[120]; std::snprintf(buf, sizeof buf, "Space: diffusion 0 %.0f ms, 0.5 %.0f ms, 1 %.0f ms", a, b, c);
        check(a > b * 1.3 && b > c * 1.1, "density builds faster as Diffusion rises, over the whole knob", buf);
    }

    std::printf("Shimmer\n");
    for (int ch = 0; ch < 2; ++ch) {   // octaves above a low noise band grow with the knob, averaged over three Sizes
        // Noise, not a sine: a reverb's steady response to one pure tone varies by about +-10 dB from
        // one frequency to the next (room-mode statistics), and a two-head shifter has crossfade
        // nulls on a 33 Hz grid, so single-tone results swing with Size. A band averages both out.
        double gain[2] = {};
        for (float size : {0.3f, 0.6f, 0.9f})
            for (int k = 0; k < 2; ++k) {
                atmos::Parameters p; p.mix = 1; p.character = ch; p.decay = ch ? 0.4f : 0.8f; p.modulation = 0.2f; p.tone = 1;
                p.size = size; p.shimmer = k ? 1.0f : 0.0f;
                const double sr = 48000; const std::size_t n = std::size_t(sr * 4);
                Stereo src = noise(n, 1.0f, 17);
                Buf band = bandpass(bandpass(src.l, sr, 300, 2.0), sr, 300, 2.0);
                Stereo in{Buf(n, 0), Buf(n, 0)};
                for (std::size_t i = 0; i < std::size_t(sr); ++i) in.l[i] = in.r[i] = 0.5f * band[i];
                Stereo o = run(p, sr, in, 256);
                // Octaves above relative to the band itself (shimmer also shortens the whole tail, so absolute
                // energy is not the measure).
                const Buf f = octave(o.l, sr, 300), u1 = octave(o.l, sr, 600), u2 = octave(o.l, sr, 1200), u3 = octave(o.l, sr, 2400);
                double ef = 0, eu = 0;
                for (std::size_t i = std::size_t(sr * 2); i < n; ++i) { ef += double(f[i]) * f[i]; eu += double(u1[i]) * u1[i] + double(u2[i]) * u2[i] + double(u3[i]) * u3[i]; }
                gain[k] += 10 * std::log10(eu / (ef + 1e-30) + 1e-30) / 3.0;
            }
        char buf[140]; std::snprintf(buf, sizeof buf, "%s: octaves above re the band, shimmer 1 vs 0: %+.1f dB (mean of Size 0.3/0.6/0.9)", ch ? "Ambient" : "Space", gain[1] - gain[0]);
        check(gain[1] > gain[0] + (ch ? 6.0 : 3.0), "shimmer adds octaves above (Space subtler, as approved by ear)", buf);
    }
    for (double sr : rates)
        for (int ch = 0; ch < 2; ++ch) {   // hot input, longest decay, full shimmer: bounded, and the tail still ends
            atmos::Parameters p; p.mix = 1; p.decay = 1; p.size = 1; p.modulation = 1; p.diffusion = 1; p.tone = 1; p.shimmer = 1; p.character = ch;
            const std::size_t n = std::size_t(sr * (ch ? 6.0 : 30.0));
            Stereo in = noise(n, 4.0f, 21); for (std::size_t i = std::size_t(sr * 2); i < n; ++i) in.l[i] = in.r[i] = 0;
            Stereo o = run(p, sr, in, 512);
            float pk = 0; const bool ok = allFinite(o, 400.0f, &pk);
            float late = 0; for (std::size_t i = n - std::size_t(sr); i < n; ++i) late = std::max(late, std::fabs(o.l[i]));
            char buf[120]; std::snprintf(buf, sizeof buf, "%s @%d: peak %.1f, last second peak %.2g", ch ? "Ambient" : "Space", int(sr), pk, late);
            check(ok && (ch == 1 || late < 1e-3f), "shimmer at maximum: bounded (Space: decays out within 30 s)", buf);
        }
    for (int ch = 0; ch < 2; ++ch) {   // shimmer replaces part of the feedback, never adds: the broadband tail cannot get longer
        double t[2] = {};
        for (int k = 0; k < 2; ++k) {
            atmos::Parameters p; p.mix = 1; p.character = ch; p.decay = ch ? 0.35f : 0.7f; p.modulation = 0; p.shimmer = k ? 1.0f : 0.0f;
            const double sr = 48000; const std::size_t n = std::size_t(sr * (atmos::decaySeconds(p.decay, ch) * 1.2 + 1));
            Stereo in = noise(n, 0.5f, 31); for (std::size_t i = std::size_t(sr * 0.5); i < n; ++i) in.l[i] = in.r[i] = 0;
            Stereo o = run(p, sr, in, 256);
            std::vector<double> e(n); double acc = 0;
            for (std::size_t i = n; i-- > std::size_t(sr * 0.5);) { acc += double(o.l[i]) * o.l[i]; e[i] = acc; }
            const std::size_t s0 = std::size_t(sr * 0.5); std::size_t a = 0, b = 0;
            for (std::size_t i = s0; i < n; ++i) { const double db = 10 * std::log10(e[i] / e[s0] + 1e-300); if (!a && db <= -5) a = i; if (!b && db <= -35) { b = i; break; } }
            t[k] = b ? 2.0 * double(b - a) / sr : 1e9;
        }
        char buf[120]; std::snprintf(buf, sizeof buf, "%s: broadband decay shimmer 0 %.2f s, shimmer 1 %.2f s", ch ? "Ambient" : "Space", t[0], t[1]);
        check(t[1] <= t[0] * 1.05, "shimmer never lengthens the tail (loop gain does not rise)", buf);
    }
    {   // Shimmer at 0 leaves the output untouched: identical to a run where the knob never moved.
        atmos::Parameters p; p.mix = 0.6f; p.character = 1;
        Stereo in = noise(48000 * 2, 0.3f, 8);
        Stereo a = run(p, 48000, in, 64);
        Stereo b = run(p, 48000, in, 64, [&](atmos::Parameters& q, std::size_t) { q.shimmer = 0.0f; });
        check(std::memcmp(a.l.data(), b.l.data(), a.l.size() * 4) == 0, "shimmer 0: no change to the signal");
    }

    std::printf("Power (bypass with trails)\n");
    {
        const double sr = 48000; const std::size_t n = std::size_t(sr * 3), off = std::size_t(sr * 1);
        atmos::Parameters p; p.mix = 0.5f; p.decay = 0.6f;
        Stereo base = noise(n, 0.3f, 12); for (std::size_t i = std::size_t(sr * 0.5); i < n; ++i) base.l[i] = base.r[i] = 0;
        Stereo withHit = base; const std::size_t hit = std::size_t(sr * 2); withHit.l[hit] = withHit.r[hit] = 0.5f;
        auto powerOff = [&](atmos::Parameters& q, std::size_t pos) { q.power = pos < off; };
        Stereo a = run(p, sr, base, 64, powerOff), b = run(p, sr, withHit, 64, powerOff);
        double tail = 0; for (std::size_t i = off + std::size_t(sr * 0.2); i < off + std::size_t(sr * 0.4); ++i) tail += double(a.l[i]) * a.l[i];
        float worst = 0;   // after Power off, new input reaches the output dry only: b - a is exactly the hit
        for (std::size_t i = hit; i < n; ++i) worst = std::max(worst, std::fabs((b.l[i] - a.l[i]) - (i == hit ? 0.5f : 0.0f)));
        check(tail > 1e-4, "power off: the tail keeps ringing");
        check(worst < 1e-6f, "power off: new input passes dry at unity and does not enter the reverb", "max error " + std::to_string(worst));
        Stereo c = run(p, sr, base, 64, [&](atmos::Parameters& q, std::size_t pos) { q.freeze = pos > std::size_t(sr * 0.4); q.power = pos < off; });
        double e1 = 0, e2 = 0;
        for (std::size_t i = off; i < off + 4800; ++i) e1 += double(c.l[i]) * c.l[i];
        for (std::size_t i = n - 4800; i < n; ++i) e2 += double(c.l[i]) * c.l[i];
        check(e2 < e1 * 0.05, "power off releases Freeze, so the tail can end");
    }

    std::printf("Parameter table and factory presets\n");
    {
        using namespace atmos;
        bool complete = true, inRange = true, unique = true;
        for (std::size_t a = 0; a < presets::factory.size(); ++a) {
            const auto& pr = presets::factory[a];
            for (std::size_t b = a + 1; b < presets::factory.size(); ++b) unique &= std::strcmp(pr.name, presets::factory[b].name) != 0;
            for (const auto& s : params::table) {
                int count = 0;
                for (const auto& v : pr.values)
                    if (std::strcmp(v.id, s.id) == 0) { ++count; inRange &= v.value >= s.min && v.value <= s.max; }
                complete &= s.inPreset ? count == 1 : count == 0;
            }
        }
        check(complete, "every factory preset sets each preset parameter exactly once, and never Freeze or Bypass");
        check(inRange && unique, "factory preset values in range; names unique");
        const auto* hall = presets::find(presets::startupPreset);
        bool defaults = hall != nullptr;
        if (hall) for (const auto& v : hall->values) defaults &= params::table[std::size_t(params::indexOf(v.id))].def == v.value;
        const Parameters engineDefaults;
        defaults &= engineDefaults.mix == params::table[std::size_t(params::indexOf("mix"))].def
                 && engineDefaults.decay == params::table[std::size_t(params::indexOf("decay"))].def
                 && engineDefaults.size == params::table[std::size_t(params::indexOf("size"))].def
                 && engineDefaults.preDelayMs == params::table[std::size_t(params::indexOf("predelay"))].def
                 && engineDefaults.tone == params::table[std::size_t(params::indexOf("tone"))].def
                 && engineDefaults.diffusion == params::table[std::size_t(params::indexOf("diffusion"))].def
                 && engineDefaults.modulation == params::table[std::size_t(params::indexOf("mod"))].def
                 && engineDefaults.shimmer == params::table[std::size_t(params::indexOf("shimmer"))].def;
        check(defaults, "parameter defaults = start-up preset = engine defaults");
        check(params::indexOf("character") >= 0 && params::table[std::size_t(params::indexOf("character"))].max == 1.0f,
              "Character stays a two-option choice (automation positions unchanged)");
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
