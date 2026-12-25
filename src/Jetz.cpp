// Jetz.cpp - a sweet, metallic bucket-brigade flanger for standalone MPCs.
//
// SPDX-License-Identifier: MIT
//
// The DSP (and the signal-flow picture) lives in src/jetz_engine.h, the parameter list in src/jetz_params.h.
// This file only maps parameters and the MPC's transport to the engine.
//
// Threads: no worker threads, no host calls of our own (the one exception is gc_preset_report.h's short report
// after a preset pick). prepare() / reset() may come from the UI thread, so they only leave a note.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "jetz_engine.h"
#include "jetz_params.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

using namespace jetp;

class Jetz : public mpc::Plugin
{
public:
    Jetz() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        auto knob = [&](const char* id, const char* name, float def) { addParam(floatParam(id, name, 0.0f, 100.0f, def, "", 1)); };
        auto bi = [&](const char* id, const char* name) { addParam(floatParam(id, name, -100.0f, 100.0f, 0.0f, "", 0)); };
        addParam(floatParam("level", "Level", -24.0f, 12.0f, 0.0f, "", 1));
        // the pedal's face
        knob("color", "Color", 45.0f);
        knob("range", "Range", 70.0f);
        knob("rate", "Rate", 35.0f);
        addParam(boolParam("matrix", "Matrix", false));       // FILTER MATRIX: the LFO stops, Range sets the notch
        addParam(boolParam("engage", "Engage", true));
        // our deck
        bi("manual", "Manual");                               // slides the sweep window
        knob("mix", "Mix", 100.0f);
        knob("stereo", "Stereo", 0.0f);                       // right LFO behind the left, 0..180 degrees
        addParam(choiceParam("era", "Era", { "'76", "Deluxe", "18V" }, 1));
        addParam(boolParam("sync", "Sync", false));
        addParam(choiceParam("division", "Division", std::vector<std::string>(kDivName, kDivName + kNumDivs), 3));
        addParam(boolParam("invert", "Invert", false));       // negative feedback
        knob("low_keep", "Low Keep", 0.0f);                   // lows below this stay unflanged
        knob("drive", "Drive", 20.0f);
        bi("tone", "Tone");
        bi("envelope", "Envelope");                           // playing level pushes the sweep
        knob("glide", "Glide", 20.0f);                        // how smoothly a hand sweep moves in Matrix
        // BENT: every one is inert while Bend is down
        knob("b_leak", "Clock Leak", 0.0f);
        knob("b_starve", "Starve", 0.0f);
        knob("b_limit", "Limit Off", 0.0f);
        knob("b_divide", "Divide", 0.0f);
        knob("b_audio", "Audio Clock", 0.0f);
        knob("b_wobble", "Wobble", 0.0f);
        addParam(choiceParam("b_wiring", "Wiring", { "STOCK", "CROSS", "ZERO" }, 0));
        addParam(boolParam("b_bend", "Bend", false));
        if (numParams() != kNumParams) mpc::log("Jetz: parameter count mismatch");
        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 48000.0, std::memory_order_release);
    }

    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0) { engine_.prepare(newFs); resetPending_.store(false); ready_ = true; }
        if (!ready_) { engine_.prepare(ctx.sampleRate); ready_ = true; }
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_.reset();

        jetz::Settings s;
        s.color = get(kColor) * 0.01f;
        s.range = get(kRange) * 0.01f;
        s.rateHz = rateHz(get(kRate));
        s.matrix = getBool(kMatrix);
        s.engage = getBool(kEngage);
        s.manual = get(kManual) * 0.01f;
        s.mix = get(kMix) * 0.01f;
        s.stereo = get(kStereo) * 0.01f;
        s.era = getInt(kEra);
        s.sync = getBool(kSync);
        const int d = getInt(kDivision);
        s.divQuarters = kDivQuarters[d < 0 ? 0 : (d >= kNumDivs ? kNumDivs - 1 : d)];
        s.invert = getBool(kInvert);
        s.lowKeep = get(kLowKeep) * 0.01f;
        s.drive = get(kDrive) * 0.01f;
        s.tone = get(kTone) * 0.01f;
        s.envelope = get(kEnvelope) * 0.01f;
        s.glide = get(kGlide) * 0.01f;
        s.level = std::pow(10.0f, get(kLevel) * 0.05f);        // once per block
        const mpc::Transport& t = ctx.transport;
        if (t.valid && t.tempoValid) s.bpm = t.bpm;
        s.playing = t.valid && t.playing && t.ppqValid;
        s.ppq = t.ppqPos;
        s.bend = getBool(kBend);
        s.leak = get(kBLeak) * 0.01f;
        s.starve = get(kBStarve) * 0.01f;
        s.limit = get(kBLimit) * 0.01f;
        s.divide = get(kBDivide) * 0.01f;
        s.audio = get(kBAudio) * 0.01f;
        s.wobble = get(kBWobble) * 0.01f;
        s.wiring = getInt(kBWiring);

        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        engine_.process(s, inL, inR, outL, outR, ctx.numFrames);
    }

    static float rateHz(float v) { return 0.05f * std::pow(200.0f, v * 0.01f); }          // 0.05 .. 10 Hz

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[32];
        const int iv = (int)std::lround(v);
        switch (index)
        {
            case kLevel: std::snprintf(buf, sizeof buf, "%+.1f dB", (double)v); break;
            case kRate: std::snprintf(buf, sizeof buf, "%.2f Hz", (double)rateHz(v)); break;
            case kColor: case kRange: std::snprintf(buf, sizeof buf, "%.1f", (double)v * 0.1); break;
            case kMix: case kDrive: case kGlide: std::snprintf(buf, sizeof buf, "%d %%", iv); break;
            case kStereo: std::snprintf(buf, sizeof buf, "%d deg", (int)std::lround(v * 1.8f)); break;
            case kManual: case kEnvelope:
                if (iv == 0) { out = index == kManual ? "Centre" : "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%+d", iv); break;
            case kTone:
                if (iv == 0) { out = "Flat"; return true; }
                std::snprintf(buf, sizeof buf, "%s %d", iv < 0 ? "Dark" : "Bright", iv < 0 ? -iv : iv); break;
            case kLowKeep:
                if (v <= 0.0f) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%d Hz", (int)std::lround(5.0f * std::pow(240.0f, v * 0.01f))); break;
            case kBLeak: case kBStarve: case kBLimit: case kBDivide: case kBAudio: case kBWobble:
                if (iv <= 0) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%d %%", iv); break;
            default: return false;
        }
        out = buf;
        return true;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Jetz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('J', 'e', 't', 'z');   // == "uid" in plugin.json
        i.version = 1000;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.tailSamples = 0;
        return i;
    }

    void addPrograms()
    {
        std::vector<float> def((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) def[(size_t)i] = param(i).def;
        struct KV { int p; float v; };
        auto prog = [&](const char* name, std::initializer_list<KV> kv) {
            std::vector<float> v = def;
            for (const KV& x : kv) v[(size_t)x.p] = x.v;
            addProgram(name, v);
        };
        prog("Init", {});
        prog("Runway Sweep", { { kColor, 78 }, { kRange, 100 }, { kRate, 18 }, { kDrive, 35 } });
        prog("Liquid Chorus", { { kColor, 12 }, { kRange, 34 }, { kRate, 44 }, { kStereo, 60 }, { kEra, 2 }, { kMix, 90 } });
        prog("Glass Bell", { { kMatrix, 1 }, { kRange, 62 }, { kColor, 92 }, { kGlide, 45 }, { kEra, 2 } });
        prog("Drum Takeoff", { { kSync, 1 }, { kDivision, 2 }, { kColor, 65 }, { kRange, 85 }, { kLowKeep, 55 }, { kDrive, 40 } });
        prog("Bass Undertow", { { kLowKeep, 62 }, { kInvert, 1 }, { kColor, 60 }, { kRange, 75 }, { kRate, 26 } });
        prog("Wide Sky Keys", { { kEra, 0 }, { kStereo, 100 }, { kRate, 22 }, { kRange, 68 }, { kColor, 40 }, { kTone, 15 } });
        prog("Touch Quack", { { kEnvelope, 75 }, { kRange, 25 }, { kRate, 8 }, { kColor, 70 }, { kDrive, 30 } });
        prog("Hollow Pipe", { { kMatrix, 1 }, { kInvert, 1 }, { kRange, 48 }, { kColor, 86 }, { kTone, -15 } });
        prog("Seasick Tape", { { kColor, 0 }, { kRange, 30 }, { kRate, 72 }, { kMix, 100 }, { kManual, -30 }, { kTone, -30 } });
        prog("Eight Bar Ascent", { { kSync, 1 }, { kDivision, 0 }, { kColor, 70 }, { kRange, 100 }, { kStereo, 40 } });
        prog("Dusty Basement", { { kEra, 0 }, { kColor, 55 }, { kRange, 60 }, { kRate, 30 }, { kDrive, 65 }, { kTone, -35 } });
        prog("Eighth Note Zip", { { kSync, 1 }, { kDivision, 8 }, { kColor, 50 }, { kRange, 80 }, { kStereo, 50 }, { kEra, 2 } });
        prog("Bent: Clock Whistle", { { kBend, 1 }, { kBLeak, 70 }, { kColor, 70 }, { kRate, 30 } });
        prog("Bent: Runaway Jet", { { kBend, 1 }, { kBLimit, 85 }, { kColor, 100 }, { kRate, 15 }, { kRange, 90 } });
        prog("Bent: Through Zero", { { kBend, 1 }, { kBWiring, 2 }, { kColor, 20 }, { kRange, 62 }, { kRate, 28 }, { kInvert, 1 } });
        prog("Bent: Crushed Buckets", { { kBend, 1 }, { kBDivide, 60 }, { kBStarve, 65 }, { kBWobble, 45 }, { kColor, 60 } });
    }

    jetz::Engine engine_;
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ false };
    bool ready_ = false;
};

GC_PLUGIN_ENTRY(Jetz)
