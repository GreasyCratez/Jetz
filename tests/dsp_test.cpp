// The Jetz engine measured: sweep, comb, feedback, stability, clicks, mono sum, alias, CPU. Every number that
// docs/DESIGN.md quotes is printed here.
#include "jetz_engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <vector>

using jetz::Engine;
using jetz::Settings;

static const double FS = 44100.0, PI = 3.141592653589793;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

typedef std::vector<float> V;

static std::unique_ptr<Engine> make() { auto e = std::make_unique<Engine>(); e->prepare(FS); return e; }

static V sine(double f, double amp, double sec)
{
    V v((size_t)(sec * FS));
    for (size_t i = 0; i < v.size(); ++i) v[i] = (float)(amp * std::sin(2 * PI * f * (double)i / FS));
    return v;
}
static V noise(double amp, double sec, uint32_t seed = 7u)
{
    V v((size_t)(sec * FS));
    uint32_t s = seed;
    for (float& x : v) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; x = (float)(amp * ((double)(s >> 8) / 8388608.0 - 1.0)); }
    return v;
}
static void render(Engine& e, const Settings& s, const V& inL, const V& inR, V& l, V& r, int block = 128)
{
    l.assign(inL.size(), 0.0f); r.assign(inL.size(), 0.0f);
    for (size_t p = 0; p < inL.size(); p += (size_t)block)
    {
        const int n = (int)std::min((size_t)block, inL.size() - p);
        e.process(s, inL.data() + p, inR.data() + p, l.data() + p, r.data() + p, n);
    }
}
// a chord of band-limited saws: what "level" means on music
static V saws(double amp, double sec)
{
    V v((size_t)(sec * FS), 0.0f);
    for (double f : { 110.0, 164.8, 277.2 })
        for (int h = 1; h * f < 9000.0; ++h)
            for (size_t i = 0; i < v.size(); ++i) v[i] += (float)(amp / 3.0 / h * std::sin(2 * PI * f * h * (double)i / FS + h * h));
    return v;
}
static double rms(const V& v, size_t a = 0)
{
    double s = 0;
    for (size_t i = a; i < v.size(); ++i) s += (double)v[i] * v[i];
    return std::sqrt(s / (double)std::max<size_t>(1, v.size() - a));
}
static double peakAbs(const V& v) { double p = 0; for (float x : v) p = std::max(p, (double)std::fabs(x)); return p; }
static double dB(double x) { return 20.0 * std::log10(x + 1e-12); }

// ---- 1. the sweep ------------------------------------------------------------------------------------------------
static void sweep()
{
    std::printf("-- delay sweep (Range 100, 0.5 Hz)\n");
    const char* nm[3] = { "'76", "Deluxe", "18V" };
    for (int era = 0; era < 3; ++era)
    {
        auto e = make();
        Settings s; s.era = era; s.range = 1.0f; s.rateHz = 0.5f;
        V z(16, 0.0f);
        std::vector<double> t;
        for (int b = 0; b < (int)(6 * FS / 16); ++b)
        {
            e->process(s, z.data(), z.data(), z.data(), z.data(), 16);
            if (b > (int)(2 * FS / 16)) t.push_back(e->delaySec(0));
        }
        const double lo = *std::min_element(t.begin(), t.end()), hi = *std::max_element(t.begin(), t.end());
        const double mid = 0.5 * (lo + hi);
        double below = 0; for (double x : t) below += x < mid;
        below /= (double)t.size();
        std::printf("   %-6s delay %.3f .. %.2f ms (%.0f : 1), %.0f %% of the time below the mid delay (triangle in delay would be 50)\n",
                    nm[era], lo * 1e3, hi * 1e3, hi / lo, below * 100);
        CHECK(std::fabs(lo - jetz::kEra[era].tauMin) < 0.1 * jetz::kEra[era].tauMin && std::fabs(hi - jetz::kEra[era].tauMax) < 0.03 * jetz::kEra[era].tauMax,
              "era %d sweep %.3f..%.2f ms", era, lo * 1e3, hi * 1e3);
        CHECK(below > 0.80, "the sweep must linger at short delays (%.2f)", below);
    }
}

// ---- 2. the comb ----------------------------------------------------------------------------------------------
static V impulse(Settings s, size_t len = 16384)
{
    auto e = make(), q = make();           // the twin renders silence: its (identical) clock noise is taken away
    V z(8192, 0.0f), l, r, l0, r0;
    render(*e, s, z, z, l, r); render(*q, s, z, z, l0, r0);
    V in(len, 0.0f), none(len, 0.0f); in[0] = 0.02f;
    render(*e, s, in, in, l, r); render(*q, s, none, none, l0, r0);
    for (size_t i = 0; i < len; ++i) l[i] = (l[i] - l0[i]) * 50.0f;
    return l;
}
static double magAt(const V& h, double f)
{
    std::complex<double> z(1, 0), w = std::polar(1.0, -2 * PI * f / FS), a(0, 0);
    for (float x : h) { a += (double)x * z; z *= w; }
    return std::abs(a);
}
static void comb()
{
    std::printf("-- comb (Filter Matrix, Color 0, Drive 0)\n");
    for (int era = 0; era < 3; ++era)
        for (float range : { 0.25f, 0.55f })
        {
            Settings s; s.matrix = true; s.color = 0; s.drive = 0; s.range = range; s.era = era; s.glide = 0;
            const V h = impulse(s);
            const double tau = jetz::matrixDelay(jetz::kEra[era], range, 0);
            std::vector<double> notch, depth;
            double a = magAt(h, 20), b = magAt(h, 22), peakSeen = a;
            for (double f = 24; f < 6000; f += std::max(1.0, f * 0.004))
            {
                const double c = magAt(h, f);
                peakSeen = std::max(peakSeen, b);
                if (b < a && b <= c && dB(b) < dB(peakSeen) - 8) { notch.push_back(f); depth.push_back(dB(peakSeen) - dB(b)); peakSeen = 0; }
                a = b; b = c;
                if (notch.size() >= 3) break;
            }
            CHECK(notch.size() >= 2, "no comb at era %d range %.2f", era, range);
            if (notch.size() < 2) continue;
            const double first = 0.5 / tau, spacing = notch[1] - notch[0];
            std::printf("   era %d Range %.0f: delay %.2f ms, notches %.0f / %.0f Hz (theory %.0f / %.0f), spacing %.0f Hz, depth %.1f / %.1f dB\n",
                        era, range * 100, tau * 1e3, notch[0], notch[1], first, 3 * first, spacing, depth[0], depth[1]);
            CHECK(std::fabs(notch[0] - first) < 0.04 * first && std::fabs(spacing - 1.0 / tau) < 0.04 / tau, "notch place");
            CHECK(depth[0] > 18.0, "notch depth %.1f dB", depth[0]);
        }
}

// ---- 3. feedback --------------------------------------------------------------------------------------------------
static void feedback()
{
    std::printf("-- feedback: highest gain of the whole pedal, 100 Hz..5 kHz (Filter Matrix, Range 55)\n");
    double prev = -99;
    for (int inv = 0; inv < 2; ++inv)
        for (float c : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            Settings s; s.matrix = true; s.color = c; s.drive = 0; s.range = 0.55f; s.glide = 0; s.invert = inv;
            const V h = impulse(s, 65536);
            double best = 0, bf = 0;
            for (double f = 100; f < 5000; f += std::max(0.5, f * 0.001)) { const double m = magAt(h, f); if (m > best) { best = m; bf = f; } }
            double tail = 0; for (size_t i = h.size() - 4096; i < h.size(); ++i) tail = std::max(tail, (double)std::fabs(h[i]));
            std::printf("   %sColor %3.0f: peak %+5.1f dB at %4.0f Hz, ring after 1.4 s %.0f dB\n", inv ? "Invert, " : "", c * 100, dB(best), bf, dB(tail));
            if (!inv) { CHECK(dB(best) > prev, "Color must add resonance"); prev = dB(best); }
            CHECK(tail < 0.003, "Color %.0f whistles on its own (%.0f dB)", c * 100, dB(tail));
        }
    CHECK(prev > 12.0, "full Color peaks only %.1f dB", prev);
}

// ---- 4. 60 s at full Color, and random settings ----------------------------------------------------------------------
static void bounded()
{
    double worst = 0, tailStock = 0;
    {
        auto e = make();
        Settings s; s.color = 1.0f; s.range = 1.0f; s.drive = 1.0f; s.rateHz = 0.2f;
        const V in = noise(0.7, 60.0);
        V l, r; render(*e, s, in, in, l, r);
        worst = peakAbs(l);
        V z((size_t)(3 * FS), 0.0f); render(*e, s, z, z, l, r);
        tailStock = dB(rms(l, l.size() / 2));
        std::printf("-- 60 s Color 100 on loud noise: peak %.3f; 2 s after silence %.0f dB\n", worst, tailStock);
        CHECK(worst < 0.9 && tailStock < -60, "stock Color 100: peak %.3f tail %.0f", worst, tailStock);
    }
    {
        auto e = make();
        Settings s; s.color = 1.0f; s.bend = true; s.limit = 1.0f; s.matrix = true; s.range = 0.5f;
        V in = sine(300, 0.3, 60.0); for (size_t i = (size_t)FS; i < in.size(); ++i) in[i] = 0;
        V l, r; render(*e, s, in, in, l, r);
        std::printf("   Bent Limit Off 100: self-oscillates at %.0f dB RMS after 60 s, peak %.3f\n", dB(rms(l, l.size() - (size_t)FS)), peakAbs(l));
        CHECK(peakAbs(l) < 0.9 && rms(l, l.size() - (size_t)FS) > 0.05, "runaway should ring and stay bounded");
    }
    uint32_t rs = 99;
    auto rnd = [&]() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (float)(rs >> 8) / 16777216.0f; };
    auto e = make();
    const V in = noise(0.5, 30.0, 3u);
    V l(in.size()), r(in.size());
    Settings s; size_t p = 0; bool finite = true; double pk = 0;
    while (p < in.size())
    {
        s.color = rnd(); s.range = rnd(); s.rateHz = 0.05f + rnd() * 10; s.matrix = rnd() < 0.4f; s.engage = rnd() < 0.85f;
        s.manual = rnd() * 2 - 1; s.mix = rnd(); s.stereo = rnd(); s.era = (int)(rnd() * 3); s.sync = rnd() < 0.3f; s.invert = rnd() < 0.3f;
        s.lowKeep = rnd(); s.drive = rnd(); s.tone = rnd() * 2 - 1; s.envelope = rnd() * 2 - 1; s.glide = rnd(); s.bend = rnd() < 0.5f;
        s.leak = rnd(); s.starve = rnd(); s.limit = rnd(); s.divide = rnd(); s.audio = rnd(); s.wobble = rnd(); s.wiring = (int)(rnd() * 3);
        const int n = (int)std::min<size_t>(1 + (size_t)(rnd() * 511), in.size() - p);
        const int hold = 1 + (int)(rnd() * 20);
        for (int k = 0; k < hold && p < in.size(); ++k)
        {
            const int m = (int)std::min<size_t>((size_t)n, in.size() - p);
            e->process(s, in.data() + p, in.data() + p, l.data() + p, r.data() + p, m);
            p += (size_t)m;
        }
    }
    for (size_t i = 0; i < l.size(); ++i) { finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]); pk = std::max({ pk, (double)std::fabs(l[i]), (double)std::fabs(r[i]) }); }
    std::printf("-- 30 s random settings: finite %d, peak %.3f\n", finite, pk);
    CHECK(finite && pk < 0.9, "random stress peak %.3f", pk);
    // a bad sample must not poison it
    V bad(512, 0.0f); bad[5] = NAN; bad[9] = INFINITY;
    V bl, br; auto f = make(); Settings d; render(*f, d, bad, bad, bl, br);
    const V good = sine(220, 0.2, 0.5); render(*f, d, good, good, bl, br);
    CHECK(std::isfinite(rms(bl)) && rms(bl) > 0.05, "no recovery after NaN");
}

// ---- 5. clicks and zipper ---------------------------------------------------------------------------------------------
// the biggest third difference of the output, above the sine's own (a step or a zipper shows up here)
static double roughness(const V& v)
{
    double m = 0;
    for (size_t i = (size_t)(0.3 * FS); i + 3 < v.size(); ++i) m = std::max(m, std::fabs((double)v[i + 3] - 3.0 * v[i + 2] + 3.0 * v[i + 1] - v[i]));
    return m;
}
static double sweptRough(void (*change)(Settings&, int), Settings s)
{
    auto e = make();
    const V in = sine(220, 0.25, 4.0);
    V l(in.size()), r(in.size());
    int k = 0;
    for (size_t p = 0; p + 128 <= in.size(); p += 128, ++k)
    {
        change(s, k);
        e->process(s, in.data() + p, in.data() + p, l.data() + p, r.data() + p, 128);
    }
    l.resize((size_t)k * 128);
    return roughness(l);
}
static void clicks()
{
    Settings m; m.matrix = true; m.color = 0.6f; m.drive = 0.0f; m.range = 0.5f;
    const double still = sweptRough([](Settings&, int) {}, m);
    struct T { const char* n; void (*f)(Settings&, int); };
    const T tests[] = {
        { "Matrix: Range turned by hand", [](Settings& s, int k) { s.range = 0.5f + 0.45f * std::sin(k * 0.02f); } },
        { "Matrix: Range jumps every 0.4 s", [](Settings& s, int k) { s.range = (k / 140) & 1 ? 0.9f : 0.1f; } },
        { "Matrix switch on / off", [](Settings& s, int k) { s.matrix = (k / 100) & 1; } },
        { "Engage on / off", [](Settings& s, int k) { s.engage = (k / 100) & 1; } },
        { "Era switched", [](Settings& s, int k) { s.era = (k / 100) % 3; } },
        { "Color / Mix / Drive / Tone / Level", [](Settings& s, int k) { const float a = (k / 90) & 1 ? 0.9f : 0.2f; s.color = a; s.mix = a; s.drive = a; s.tone = a - 0.5f; s.level = 0.5f + 0.5f * a; } },
        { "Invert, Stereo, Manual", [](Settings& s, int k) { s.invert = (k / 120) & 1; s.stereo = (k / 90) & 1; s.manual = (k / 70) & 1 ? 0.6f : -0.6f; } },
        { "Low Keep", [](Settings& s, int k) { s.lowKeep = (k / 120) & 1 ? 0.8f : 0.0f; } },
    };
    std::printf("-- clicks: third difference on a 220 Hz sine, static = %.5f\n", still);
    for (const T& t : tests)
    {
        const double r = sweptRough(t.f, m);
        std::printf("   %-36s %.5f (%.0f dB against a full-scale step)\n", t.n, r, dB(r));
        CHECK(r < 0.03, "%s clicks: %.4f", t.n, r);
    }
}

// ---- 6. stereo and mono sum -------------------------------------------------------------------------------------------
static void monoSum()
{
    for (float st : { 0.0f, 0.5f, 1.0f })
    {
        auto e = make();
        Settings s; s.stereo = st; s.rateHz = 0.8f; s.range = 0.8f;
        const V in = noise(0.2, 8.0);
        V l, r; render(*e, s, in, in, l, r);
        V sum(l.size()), side(l.size());
        for (size_t i = 0; i < l.size(); ++i) { sum[i] = 0.5f * (l[i] + r[i]); side[i] = 0.5f * (l[i] - r[i]); }
        const double loss = dB(rms(sum, (size_t)FS)) - 0.5 * (dB(rms(l, (size_t)FS)) + dB(rms(r, (size_t)FS)));
        std::printf("-- Stereo %3.0f (%3.0f deg): mono sum %+.2f dB, side %.0f dB\n", st * 100, st * 180, loss, dB(rms(side, (size_t)FS)));
        CHECK(loss > -3.5, "mono sum loses %.1f dB", loss);
        if (st == 0) CHECK(rms(side) < 1e-4, "Stereo 0 must be mono");
    }
}

// ---- 7. level, bypass, Bend off, idle noise, Low Keep -----------------------------------------------------------------
static void housekeeping()
{
    const V in = saws(0.25, 6.0);
    V l, r, l2, r2;
    for (float c : { 0.0f, 0.45f, 1.0f })
    {
        auto e = make(); Settings s; s.color = c; render(*e, s, in, in, l, r);
        const double d = dB(rms(l, (size_t)FS) / rms(in, (size_t)FS));
        std::printf("-- level against bypass at Color %3.0f (saw chord): %+.1f dB\n", c * 100, d);
        if (c < 0.9f) CHECK(d > -2.0 && d < 2.0, "level %.1f dB", d);
    }
    { auto e = make(); Settings s; s.engage = false; render(*e, s, in, in, l, r); CHECK(l == in && r == in, "bypass is not bit exact"); }
    {
        auto a = make(), b = make(); Settings s; Settings t = s;
        t.leak = t.starve = t.limit = t.divide = t.audio = t.wobble = 1.0f; t.wiring = 2;
        render(*a, s, in, in, l, r); render(*b, t, in, in, l2, r2);
        CHECK(l == l2 && r == r2, "Bend off is not bit identical");
        t.bend = true; auto c = make(); render(*c, t, in, in, l2, r2); CHECK(l != l2, "Bend does nothing");
    }
    {
        auto e = make(); Settings s; s.color = 1.0f; s.drive = 1.0f; V z((size_t)(3 * FS), 0.0f); render(*e, s, z, z, l, r);
        std::printf("-- idle noise, Color and Drive 100: %.0f dBFS RMS\n", dB(rms(l, (size_t)FS)));
        CHECK(dB(rms(l, (size_t)FS)) < -80, "idle noise");
    }
    // Low Keep: how far a 60 Hz and a 2 kHz tone move under the sweep
    for (float k : { 0.0f, 0.7f })
        for (double f : { 60.0, 2000.0 })
        {
            auto e = make(); Settings s; s.lowKeep = k; s.rateHz = 0.5f; s.range = 1.0f; s.color = 0.7f; s.drive = 0;
            const V t = sine(f, 0.1, 6.0); render(*e, s, t, t, l, r);
            double lo = 1e9, hi = 0;
            for (size_t p = (size_t)FS; p + 1470 <= l.size(); p += 1470) { double q = 0; for (size_t i = 0; i < 1470; ++i) q += (double)l[p + i] * l[p + i]; lo = std::min(lo, q); hi = std::max(hi, q); }
            const double swing = 10 * std::log10(hi / (lo + 1e-20));
            std::printf("-- Low Keep %3.0f: a %4.0f Hz tone swings %.1f dB\n", k * 100, f, swing);
            if (k > 0.5f && f < 100) CHECK(swing < 3.0, "lows are still flanged");
            if (f > 1000) CHECK(swing > 8.0, "the highs must still flange");
        }
}

// ---- 8. alias -----------------------------------------------------------------------------------------------------------
// one limit for every Drive position: everything that is not a harmonic of the tone must be 55 dB under it
static void alias()
{
    const int N = 44100;
    for (double hz : { 2000.0, 5000.0 })
        for (float drv : { 0.2f, 0.5f, 0.75f, 1.0f })
        {
            auto e = make(); Settings s; s.matrix = true; s.range = 0.55f; s.color = 0.6f; s.drive = drv;
            const V in = sine(hz, 0.5, 2.0);
            V l, r; render(*e, s, in, in, l, r);
            auto tone = [&](double f) {
                double re = 0, im = 0, wsum = 0;
                for (int i = 0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * PI * i / N); const double p = 2 * PI * f * i / FS; re += w * l[(size_t)(N + i)] * std::cos(p); im += w * l[(size_t)(N + i)] * std::sin(p); wsum += w; }
                return 2 * std::sqrt(re * re + im * im) / wsum;
            };
            const double fund = tone(hz);
            double worst = 0, wf = 0;
            for (double f = 100; f < 21000; f += 100)
            {
                if (std::fmod(f, hz) == 0) continue;                  // true harmonics
                const double a = tone(f); if (a > worst) { worst = a; wf = f; }
            }
            std::printf("-- alias, %.0f Hz at -6 dBFS, Drive %3.0f: worst inharmonic %.0f dB below the tone (at %.0f Hz), peak out %.2f\n",
                        hz, drv * 100, dB(fund / worst), wf, peakAbs(l));
            CHECK(dB(fund / worst) > 55, "alias");
        }
}

static void cpu()
{
    double worst = 0;
    for (int bent = 0; bent < 2; ++bent)
    {
        auto e = make(); Settings s; s.stereo = 1; s.color = 0.9f; s.drive = 1; s.lowKeep = 0.5f; s.envelope = 0.5f;
        if (bent) { s.bend = true; s.leak = s.starve = s.limit = s.divide = s.audio = s.wobble = 1; s.wiring = 2; }
        const V in = noise(0.3, 4.0);
        V l, r;
        double best = 1e9;
        for (int k = 0; k < 3; ++k)
        {
            const auto t0 = std::chrono::steady_clock::now();
            render(*e, s, in, in, l, r);
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 4.0);
        }
        std::printf("-- CPU %s: %.2f %% of one PC core\n", bent ? "all bends" : "stock, everything on", best * 100);
        worst = std::max(worst, best);
    }
    CHECK(worst < 0.03, "CPU %.2f %%", worst * 100);
}

int main()
{
    sweep(); comb(); feedback(); bounded(); clicks(); monoSum(); housekeeping(); alias(); cpu();
    std::printf("memory: engine %zu KB\n", sizeof(Engine) / 1024);
    std::printf(fails ? "dsp_test: %d FAILURES\n" : "dsp_test: all passed\n", fails);
    return fails ? 1 : 0;
}
