// jetz_engine.h - the Jetz DSP: one bucket-brigade flanger per channel.
//
// SPDX-License-Identifier: MIT
//
// SIGNAL FLOW (per channel)
//   in -> input stage (Drive: soft, at 4x with half-band filters plus anti-derivative anti-aliasing; the Mix control's
//         dry path goes through the same filters so the two stay in step) -> Low Keep split (lows go straight to the output)
//      -> (+ COLOR feedback) -> bucket input clip -> anti-alias low-pass -> delay line (the clock) -> rebuild
//         low-pass -> wet ----------------------------------------------------^ fed back through a 20 Hz high-pass
//      -> dry + wet (level-matched) -> Tone tilt -> level governor (the effect leg is never louder than what came in,
//         tails kept) -> Mix against the untouched input -> Level
//      -> Engage crossfade (off = the input, bit exact)
//
// THE SWEEP. A bucket line's delay is (stages) / (2 x clock), and it is the clock that the LFO moves in a straight
// line, so the delay follows 1 / triangle: it rushes through the long delays and lingers at the short ones. That is
// kept here: we move the clock (as 1 / delay) linearly, and only then turn it into a delay.
//   RANGE   how far up the clock goes from its slowest (the longest delay); the triangle runs between the two.
//   MANUAL  (ours) slides that whole window up or down.
//   FILTER MATRIX stops the LFO: RANGE sets the delay by hand (equal turns = equal ratios), with Matrix Glide.
// The delay line is read with 4-point cubic interpolation; the two filters' own delay is taken off the line's so
// the notches land where the clock says.
//
// Realtime: fixed buffers, no allocation; transcendentals only at control rate (every 16 samples).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace jetz {

constexpr int kCtrl = 16;
constexpr double kPi = 3.141592653589793;
constexpr int kLine = 8192;                          // samples; 12 ms at 192 kHz is 2304
constexpr double kZeroDry = 0.0015;                  // BENT "ZERO": the dry path's own delay, seconds

// ----- half-band polyphase allpass pairs (elliptic design; the standard closed formulas), as in our Picklez ----
template <int N> struct HalfBandCoefs
{
    float c[N];
    void design(double tbw)
    {
        double k = std::tan((1.0 - 2.0 * tbw) * kPi / 4.0);
        k *= k;
        const double kk = std::pow(1.0 - k * k, 0.25);
        const double e = 0.5 * (1.0 - kk) / (1.0 + kk), e4 = e * e * e * e;
        const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
        const int order = 2 * N + 1;
        for (int i = 0; i < N; ++i)
        {
            const int ci = i + 1;
            double num = 0.0, den = 0.0, sign = 1.0;
            for (int m = 0; m < 12; ++m) { num += sign * std::pow(q, m * (m + 1)) * std::sin((2 * m + 1) * ci * kPi / order); sign = -sign; }
            sign = -1.0;
            for (int m = 1; m < 12; ++m) { den += sign * std::pow(q, m * m) * std::cos(2 * m * ci * kPi / order); sign = -sign; }
            const double ww = num * std::pow(q, 0.25) / (den + 0.5);
            const double ww2 = ww * ww;
            const double x = std::sqrt((1.0 - ww2 * k) * (1.0 - ww2 / k)) / (1.0 + ww2);
            c[i] = (float)((1.0 - x) / (1.0 + x));
        }
    }
};

template <int N> struct HalfBand
{
    float x[N] = {}, y[N] = {};
    void reset() { std::memset(x, 0, sizeof x); std::memset(y, 0, sizeof y); }
    inline float run(const float* c, float in, int first)
    {
        for (int i = first; i < N; i += 2)
        {
            const float out = c[i] * (in - y[i]) + x[i];
            x[i] = in; y[i] = out; in = out;
        }
        return in;
    }
    void up(const float* c, float in, float& a, float& b) { a = run(c, in, 0); b = run(c, in, 1); }
    float down(const float* c, float a, float b) { return 0.5f * (run(c, b, 0) + run(c, a, 1)); }
};

constexpr int kN1 = 8, kN2 = 3;
struct Resampler4                                   // one signal, 4x up and back down
{
    HalfBand<kN1> u1, d1;
    HalfBand<kN2> u2, d2;
    void up(const float* c1, const float* c2, float in, float* o)
    {
        float a, b;
        u1.up(c1, in, a, b);
        u2.up(c2, a, o[0], o[1]);
        u2.up(c2, b, o[2], o[3]);
    }
    float down(const float* c1, const float* c2, const float* s)
    {
        const float a = d2.down(c2, s[0], s[1]);
        const float b = d2.down(c2, s[2], s[3]);
        return d1.down(c1, a, b);
    }
};

struct Era
{
    double tauMin, tauMax;       // seconds
    double aaHz;                 // both filters round the line
    float head;                  // where the buckets clip
    float wet;                   // wet against dry: decides how deep the notches go
};
// '76: deeper and softer; Deluxe: the standard (0.2 .. 8.8 ms, 44 : 1); 18V: cleaner, a little wider (our reading)
constexpr Era kEra[3] = {
    { 0.00022, 0.0120, 5600.0, 1.15f, 0.96f },
    { 0.00020, 0.0088, 8500.0, 1.50f, 0.90f },
    { 0.00015, 0.0088, 11500.0, 2.60f, 0.92f },
};
constexpr float kFbMax = 0.93f;                      // COLOR at full: the edge of whistling

struct Settings
{
    float color = 0.45f, range = 0.7f;               // 0..1
    float rateHz = 0.32f;
    bool matrix = false, engage = true;
    float manual = 0.0f;                             // -1..1
    float mix = 1.0f;                                // 0..1
    float stereo = 0.0f;                             // 0..1 -> right LFO 0..180 degrees behind
    int era = 1;
    bool sync = false;
    double divQuarters = 4.0;
    bool invert = false;
    float lowKeep = 0.0f;                            // 0..1 -> 5 .. 1200 Hz
    float drive = 0.2f;                              // 0..1
    float tone = 0.0f;                               // -1..1
    float envelope = 0.0f;                           // -1..1
    float glide = 0.2f;                              // 0..1
    float level = 1.0f;                              // gain
    double bpm = 120.0;
    bool playing = false;
    double ppq = 0.0;
    // BENT (all inert unless bend)
    bool bend = false;
    float leak = 0, starve = 0, limit = 0, divide = 0, audio = 0, wobble = 0;
    int wiring = 0;                                  // 0 stock, 1 cross, 2 zero
};

inline double glideSec(double g) { return 0.002 + g * g * 0.8; }

// the delay the clock gives at triangle position u (0 = slowest clock, 1 = fastest the Range allows)
inline double sweepDelay(const Era& e, double range, double manual, double u)
{
    const double cLo = 1.0 / e.tauMax, cTop = 1.0 / e.tauMin;
    const double cHi = cLo * std::pow(cTop / cLo, range);
    double c = cLo + u * (cHi - cLo);
    c *= std::pow(cTop / cLo, 0.5 * manual);
    return 1.0 / std::min(cTop, std::max(cLo, c));
}
// Filter Matrix: RANGE alone, equal turns = equal ratios
inline double matrixDelay(const Era& e, double range, double manual)
{
    const double r = e.tauMin / e.tauMax;
    return e.tauMax * std::pow(r, std::min(1.0, std::max(0.0, range + 0.5 * manual)));
}
inline float feedbackFor(float color) { return color <= 0.0f ? 0.0f : kFbMax * std::pow(color, 0.8f); }

class Engine
{
public:
    void prepare(double sampleRate)
    {
        fs_ = sampleRate > 1000.0 ? std::min(sampleRate, 384000.0) : 48000.0;
        c1_.design(0.04);
        c2_.design(0.24);
        smooth_ = (float)(1.0 - std::exp(-kCtrl / (0.012 * fs_)));
        engStep_ = (float)(1.0 / (0.008 * fs_));
        dcR_ = (float)std::exp(-2.0 * kPi * 20.0 / fs_);
        tiltA_ = (float)(1.0 - std::exp(-2.0 * kPi * 1000.0 / fs_));
        envUp_ = (float)(1.0 - std::exp(-1.0 / (0.004 * fs_)));
        envDn_ = (float)(1.0 - std::exp(-1.0 / (0.120 * fs_)));
        audA_ = (float)(1.0 - std::exp(-2.0 * kPi * 2500.0 / fs_));
        reset();
    }

    void reset()
    {
        for (auto& c : ch_) c = Chan{};
        std::memset(line_, 0, sizeof line_);
        std::memset(dry_, 0, sizeof dry_);
        w_ = 0; phase_ = 0.0; env_ = 0.0f; count_ = 0; first_ = true; rng_ = 0x2545F491u;
        wob_[0] = wob_[1] = wobT_[0] = wobT_[1] = 0.0; wobLeft_ = 0;
        engGain_ = -1.0f; lastMatrix_ = false; inSum_ = fxSum_ = inAvg_ = fxAvg_ = ref_ = 0.0f; gov_ = 1.0f; govSm_ = 1.0f; govStep_ = 0.0f; switchLeft_ = 0; leakPh_ = 0.0f; held_[0] = held_[1] = 0.0f;
    }

    // inL / inR and outL / outR may be the same buffers
    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        if (engGain_ < 0.0f) engGain_ = s.engage ? 1.0f : 0.0f;
        int done = 0;
        while (done < n)
        {
            if (count_ <= 0) { control(s, done); count_ = kCtrl; }
            const int m = std::min(count_, n - done);
            run(s, inL + done, inR + done, outL + done, outR + done, m);
            count_ -= m;
            done += m;
        }
    }

    // ----- for the tests -----------------------------------------------------------------------------------------
    double delaySec(int side) const { return tau_[side]; }
    double lfoPhase() const { return phase_; }

private:
    struct Svf                                      // 2-pole low-pass, TPT
    {
        float ic1 = 0, ic2 = 0;
        float run(float x, float a1, float a2, float a3)
        {
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
            return v2;
        }
    };
    struct Chan
    {
        Svf aa, rec;
        float u1 = 0.0f, f1 = 1.0f;                 // input stage ADAA memory
        float b1 = 0.0f, g1 = 1.0f;                 // bucket clip ADAA memory
        float low1 = 0.0f, low2 = 0.0f, hp1 = 0.0f, hp2 = 0.0f;   // Low Keep (Linkwitz-Riley pair)
        Resampler4 wetRs, dryRs;                     // the input stage, and its twin for the untouched signal
        float dcx = 0.0f, dcy = 0.0f, fbz = 0.0f;   // feedback
        float tilt = 0.0f, aud = 0.0f;
        float d = 0.0f, dd = 0.0f;                  // line delay in samples and its step
    };
    enum { kGain, kFb, kWet, kNorm, kLow, kTone, kMixSm, kOut, kA1, kA2, kA3, kHead, kNumSm };

    float rnd() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return (float)(rng_ >> 8) * (1.0f / 16777216.0f); }

    void control(const Settings& s, int offset)
    {
        const double dt = kCtrl / fs_;
        const Era& e = kEra[s.era < 0 ? 0 : (s.era > 2 ? 2 : s.era)];
        const bool bent = s.bend;
        // ---- LFO (dead in Filter Matrix) -------------------------------------------------------------------------
        if (!s.matrix)
        {
            if (s.sync)
            {
                const double bpm = s.bpm > 20.0 && s.bpm < 999.0 ? s.bpm : 120.0;
                if (s.playing) phase_ = (s.ppq + offset * bpm / (60.0 * fs_)) / s.divQuarters;
                else phase_ += bpm / 60.0 / s.divQuarters * dt;
            }
            else phase_ += std::min(20.0, std::max(0.0, (double)s.rateHz)) * dt;
            phase_ -= std::floor(phase_);
        }
        if (s.matrix != lastMatrix_) { if (!first_) switchLeft_ = (int)(0.12 * fs_ / kCtrl); lastMatrix_ = s.matrix; }
        if (bent && s.wobble > 0.0f)
        {
            if (--wobLeft_ <= 0) { wobT_[0] = rnd() * 2.0 - 1.0; wobT_[1] = rnd() * 2.0 - 1.0; wobLeft_ = 80 + (int)(rnd() * 500.0f); }
            for (int c = 0; c < 2; ++c) wob_[c] += (wobT_[c] - wob_[c]) * std::min(1.0, dt * 25.0);
        }
        double tc = s.matrix ? glideSec(s.glide) : 0.0004;
        if (switchLeft_ > 0) { --switchLeft_; tc = std::max(tc, 0.03); }
        const double kt = 1.0 - std::exp(-dt / tc);
        // ---- the two delays ---------------------------------------------------------------------------------------
        const double filt = 2.0 * 1.41421356 / (2.0 * kPi * e.aaHz);      // the two filters' own delay
        for (int c = 0; c < 2; ++c)
        {
            const double envAmt = (double)s.envelope * std::min(1.0, (double)env_ * 4.0);
            const double man = std::min(1.0, std::max(-1.0, (double)s.manual + envAmt));
            double t;
            if (s.matrix)
                t = matrixDelay(e, s.range, man + (c ? 0.35 * s.stereo : 0.0));
            else
            {
                double ph = phase_ - (c ? 0.5 * s.stereo : 0.0);
                ph -= std::floor(ph);
                const double u = ph < 0.5 ? 2.0 * ph : 2.0 - 2.0 * ph;
                t = sweepDelay(e, s.range, man, u);
            }
            if (bent && s.wobble > 0.0f) t *= std::exp(1.2 * s.wobble * wob_[c]);
            t = std::min(e.tauMax * 1.5, std::max(e.tauMin, t));
            if (first_) logTau_[c] = std::log(t);
            logTau_[c] += (std::log(t) - logTau_[c]) * kt;                // glides in equal ratios
            tau_[c] = std::exp(logTau_[c]);
            const float want = (float)std::max(2.0, (tau_[c] - filt) * fs_);
            if (first_) ch_[c].d = want;
            ch_[c].dd = (want - ch_[c].d) / (float)kCtrl;
        }
        // ---- the governor: resonance may not make the effect louder than what was played ----------------------------
        const float aw = (float)(dt / 0.4);
        inAvg_ += aw * (inSum_ / (2.0f * kCtrl) - inAvg_);
        fxAvg_ += aw * (fxSum_ / (2.0f * kCtrl) - fxAvg_);
        inSum_ = fxSum_ = 0.0f;
        ref_ = std::max(inAvg_, ref_ * (float)(1.0 - dt / 4.0));                    // held, so tails stay
        // under this nothing is touched. The howls get a floor to sing at: about -24 dB with Limit Off fully out
        const float lim2 = bent ? s.limit * s.limit : 0.0f;
        const float room = 1e-5f + 0.004f * lim2 * lim2 + (bent && s.leak > 0.0f ? 0.002f : 0.0f);
        const float want2 = std::min(1.0f, std::sqrt((0.9f * ref_ + room) / (fxAvg_ + room)));
        gov_ += (want2 - gov_) * (float)(dt / (want2 < gov_ ? 0.03 : 0.4));
        govStep_ = (gov_ - govSm_) / (float)kCtrl;
        // ---- smoothed controls -------------------------------------------------------------------------------------
        const float drive = std::max(0.0f, std::min(1.0f, s.drive));
        float fb = feedbackFor(std::max(0.0f, std::min(1.0f, s.color)));
        if (bent) fb += 0.22f * s.limit;
        const float wet = e.wet;
        const float norm = std::sqrt(std::max(0.2f, 1.0f - 0.72f * std::min(fb, kFbMax) * std::min(fb, kFbMax)) / (1.0f + wet * wet)) * 1.04f;
        const float lowHz = 5.0f * std::pow(240.0f, std::max(0.0f, std::min(1.0f, s.lowKeep)));
        const double g = std::tan(kPi * std::min(e.aaHz, 0.45 * fs_) / fs_), k = 1.41421356;
        const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float tg[kNumSm] = {
            0.25f + 2.25f * drive * drive, s.invert ? -fb : fb, wet, norm,
            (float)(1.0 - std::exp(-2.0 * kPi * lowHz / fs_)),
            s.tone, s.mix, s.level, (float)a1, (float)a2, (float)a3, e.head * (bent ? 1.0f - 0.88f * s.starve : 1.0f) };
        for (int i = 0; i < kNumSm; ++i)
        {
            const float prev = first_ ? tg[i] : smEnd_[i];
            smEnd_[i] = first_ ? tg[i] : prev + (tg[i] - prev) * smooth_;
            if (!first_ && std::fabs(smEnd_[i] - tg[i]) < 1e-6f) smEnd_[i] = tg[i];
            sm_[i] = prev;
            dsm_[i] = (smEnd_[i] - prev) / (float)kCtrl;
        }
        first_ = false;
    }

    // unity small-signal soft clip with first-order antiderivative anti-aliasing: s(u) = u / sqrt(1 + u^2)
    static float adaa(float u, float& u1, float& f1)
    {
        const float f = std::sqrt(1.0f + u * u);
        const float y = (u + u1) / (f + f1);
        u1 = u; f1 = f;
        return y;
    }

    float readLine(int c, float d) const
    {
        const int i = (int)d;
        const float f = d - (float)i;
        const float* b = line_[c];
        const float xm = b[(w_ - i + 1) & (kLine - 1)], x0 = b[(w_ - i) & (kLine - 1)];
        const float x1 = b[(w_ - i - 1) & (kLine - 1)], x2 = b[(w_ - i - 2) & (kLine - 1)];
        const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    void run(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const bool bent = s.bend;
        const float engTarget = s.engage ? 1.0f : 0.0f;
        const float zeroD = (float)std::min((double)(kLine - 4), kZeroDry * fs_);
        const bool zero = bent && s.wiring == 2, cross = bent && s.wiring == 1;
        const int holdN = bent ? 1 + (int)(s.divide * s.divide * 30.0f) : 1;
        for (int j = 0; j < n; ++j)
        {
            float v[kNumSm];
            for (int i = 0; i < kNumSm; ++i) { v[i] = sm_[i]; sm_[i] += dsm_[i]; }
            if (engGain_ < engTarget) engGain_ = std::min(engTarget, engGain_ + engStep_);
            else if (engGain_ > engTarget) engGain_ = std::max(engTarget, engGain_ - engStep_);
            govSm_ += govStep_;
            float in[2] = { inL[j], inR[j] };
            float out[2];
            const float gain = v[kGain];
            const float makeup = (1.0f + 0.12f * gain * gain / (1.0f + 0.1f * gain * gain)) / gain;
            const float head = v[kHead], rhead = 1.0f / head;
            const float fbIn[2] = { ch_[cross ? 1 : 0].fbz, ch_[cross ? 0 : 1].fbz };
            float peak = 0.0f;
            float clockTone = 0.0f;
            if (bent && s.leak > 0.0f)
            {
                leakPh_ += (float)std::min(0.4, 2.0 / (tau_[0] * fs_));
                leakPh_ -= std::floor(leakPh_);
                const float t = leakPh_ < 0.5f ? 4.0f * leakPh_ - 1.0f : 3.0f - 4.0f * leakPh_;
                clockTone = 0.07f * s.leak * t;
            }
            for (int c = 0; c < 2; ++c)
            {
                Chan& st = ch_[c];
                float x = in[c];
                if (!(x > -32.0f && x < 32.0f)) x = 0.0f;                 // NaN / runaway guard
                peak = std::max(peak, std::fabs(x));
                // the input stage at 4x; the untouched signal takes the same trip for the Mix control
                float up[4];
                st.wetRs.up(c1_.c, c2_.c, x, up);
                for (float& u : up) u = adaa(u * gain, st.u1, st.f1);
                const float pre = st.wetRs.down(c1_.c, c2_.c, up) * makeup;
                st.dryRs.up(c1_.c, c2_.c, x, up);
                const float straight = st.dryRs.down(c1_.c, c2_.c, up);
                // Low Keep: two one-pole low-passes and two high-passes; their difference is flat
                st.low1 += v[kLow] * (pre - st.low1);
                st.low2 += v[kLow] * (st.low1 - st.low2);
                st.hp1 += v[kLow] * (pre - st.hp1);
                const float h1 = pre - st.hp1;
                st.hp2 += v[kLow] * (h1 - st.hp2);
                const float low = -st.low2, high = h1 - st.hp2;
                // into the buckets: signal + feedback, clipped, filtered
                float b = high + fbIn[c] * v[kFb] + 1.2e-5f * (rnd() - 0.5f);
                if (bent) b += clockTone;
                const float bias = bent ? 0.45f * s.starve : 0.0f;
                b = (adaa(b * rhead + bias, st.b1, st.g1) - bias / std::sqrt(1.0f + bias * bias)) * head;
                line_[c][w_] = st.aa.run(b, v[kA1], v[kA2], v[kA3]);
                st.d += st.dd;
                float d = st.d;
                if (bent && s.audio > 0.0f)
                {
                    st.aud += audA_ * (x - st.aud);
                    d *= 1.0f + 1.4f * s.audio * std::max(-0.6f, std::min(0.6f, st.aud));
                }
                d = std::max(2.0f, std::min((float)(kLine - 4), d));
                float y = readLine(c, d);
                if (holdN > 1)                                             // BENT: a clock divided down
                {
                    if (w_ % holdN == 0) held_[c] = y;
                    y = held_[c];
                }
                const float wet = st.rec.run(y, v[kA1], v[kA2], v[kA3]);
                st.dcy = wet - st.dcx + dcR_ * st.dcy;
                st.dcx = wet;
                st.fbz = st.dcy;
                dry_[c][w_] = high;
                const float dry = zero ? dry_[c][(w_ - (int)zeroD) & (kLine - 1)] : high;
                float fx = low + v[kNorm] * (dry + v[kWet] * wet);
                st.tilt += tiltA_ * (fx - st.tilt);
                const float lo = st.tilt, hi = fx - lo, t = v[kTone];
                fx = lo * (1.0f - (t > 0.0f ? 0.45f * t : 0.0f)) + hi * (1.0f + (t > 0.0f ? 0.9f * t : 0.75f * t));
                inSum_ += x * x;
                fxSum_ += fx * fx;
                fx *= govSm_;
                float o = (straight + (fx - straight) * v[kMixSm]) * v[kOut];
                const float a = std::fabs(o);                              // nothing leaves above -1 dBFS
                if (a > 0.75f) o = std::copysign(0.75f + 0.14f * (a - 0.75f) / (a - 0.75f + 0.14f), o);
                out[c] = engGain_ <= 0.0f ? in[c] : x + (o - x) * engGain_;
            }
            env_ += (std::min(peak, 2.0f) - env_) * (peak > env_ ? envUp_ : envDn_);
            w_ = (w_ + 1) & (kLine - 1);
            outL[j] = out[0];
            outR[j] = out[1];
        }
    }

    double fs_ = 48000.0, phase_ = 0.0, tau_[2] = { 0.005, 0.005 }, logTau_[2] = { -5.3, -5.3 }, wob_[2] = {}, wobT_[2] = {};
    float smooth_ = 0.1f, engStep_ = 0.003f, dcR_ = 0.997f, tiltA_ = 0.1f, envUp_ = 0.01f, envDn_ = 0.001f, audA_ = 0.3f;
    float env_ = 0.0f, engGain_ = -1.0f, leakPh_ = 0.0f, held_[2] = {};
    float inSum_ = 0.0f, fxSum_ = 0.0f, inAvg_ = 0.0f, fxAvg_ = 0.0f, ref_ = 0.0f, gov_ = 1.0f, govSm_ = 1.0f, govStep_ = 0.0f;
    int count_ = 0, w_ = 0, wobLeft_ = 0, switchLeft_ = 0;
    bool first_ = true, lastMatrix_ = false;
    uint32_t rng_ = 0x2545F491u;
    Chan ch_[2];
    HalfBandCoefs<kN1> c1_;
    HalfBandCoefs<kN2> c2_;
    float sm_[kNumSm] = {}, dsm_[kNumSm] = {}, smEnd_[kNumSm] = {};
    float line_[2][kLine] = {};
    float dry_[2][kLine] = {};
};

}  // namespace jetz
