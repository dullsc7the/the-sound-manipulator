// Sound processing and per-effect tweak tables. Plain C++ (no JUCE) so it can be tested on its own.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

enum { TIME, PITCH, DRIVE, CRUSH, FILTER, LIQUID, NOISE, VOLUME, PAN, WIDTH, VERB,
       REVERSE, FOLD, STUTTER, SHUFFLE, TAPE, CHOP, RING, ROBOT, WARP, SHATTER, COLLAPSE, CORRUPT, NFX };
constexpr int NK = 4; // knobs per effect; the last one is always Blend

struct FxPreset { const char* name; int mode; float k[NK]; };
struct FxDef {
    const char* modeLabel;            // nullptr = no type menu
    std::vector<const char*> modes;
    const char* knob[3];              // nullptr = unused
    std::vector<FxPreset> presets;    // first one is the default (the original sound)
};

inline const FxDef& fxDef(int e) {
    static const std::vector<FxDef> d = [] {
        std::vector<FxDef> d(NFX);
        const float F = .6316f, M = .8947f, B = .142857f, T = .333333f;
        d[TIME] = { "Slice", { "Full step", "Half step", "Quarter step" }, { "Smoothing", "Tone", nullptr },
            { {"Default",0,{0,1,0,1}}, {"Soft edges",0,{.5f,.8f,0,1}}, {"Tight half",1,{.1f,1,0,1}}, {"Quarter buzz",2,{0,1,0,1}}, {"Ghost echo",0,{.4f,.55f,0,.5f}} } };
        d[PITCH] = { nullptr, {}, { "Grain size", "Detune", "Tone" },
            { {"Default",0,{.5f,0,1,1}}, {"Tight grains",0,{.1f,0,1,1}}, {"Smooth wide",0,{.9f,0,.85f,1}}, {"Detuned double",0,{.5f,.25f,1,.5f}}, {"Dark shift",0,{.6f,0,.45f,1}} } };
        d[DRIVE] = { "Distortion", { "Warm", "Tube", "Hard clip", "Fuzz", "Foldback" }, { "Gain", "Tone", "Level" },
            { {"Default",0,{.5f,1,.5f,1}}, {"Tape warmth",0,{.25f,.75f,.55f,1}}, {"Tube amp",1,{.45f,.7f,.55f,1}}, {"Brick wall",2,{.7f,.9f,.45f,1}},
              {"Velcro fuzz",3,{.85f,.65f,.4f,1}}, {"Alien fold",4,{.6f,.85f,.45f,1}}, {"Parallel grit",2,{1,1,.5f,.4f}} } };
        d[CRUSH] = { nullptr, {}, { "Bit depth", "Rate reduce", "Jitter" },
            { {"Default",0,{B,.5f,0,1}}, {"12-bit sampler",0,{.714f,.1f,0,1}}, {"8-bit console",0,{.4286f,.2f,0,1}}, {"Phone line",0,{.3f,.35f,0,1}}, {"Destroyed",0,{0,.85f,.3f,1}} } };
        d[FILTER] = { "Type", { "Low pass", "High pass", "Band pass" }, { "Sweep depth", "Resonance", nullptr },
            { {"Default",0,{.5f,0,0,1}}, {"Underwater",0,{.8f,.3f,0,1}}, {"Acid squelch",0,{.6f,.85f,0,1}}, {"Thin radio",1,{.55f,.2f,0,1}}, {"Telephone",2,{.35f,.45f,0,1}} } };
        d[LIQUID] = { "Type", { "Flanger", "Chorus", "Comb" }, { "Delay", "Feedback", "Wobble" },
            { {"Default",0,{.5f,F,0,1}}, {"Jet",0,{.45f,.95f,.2f,1}}, {"Lush chorus",1,{.5f,.15f,.45f,.8f}}, {"Seasick",1,{.7f,.3f,1,1}}, {"Metal pipe",2,{.25f,.9f,0,1}} } };
        d[NOISE] = { "Colour", { "White", "Pink", "Brown", "Vinyl" }, { "Level", "Tone", "Stereo" },
            { {"Default",0,{.5f,1,0,1}}, {"Tape hiss",1,{.3f,.8f,.6f,1}}, {"Ocean rumble",2,{.6f,.6f,1,1}}, {"Old record",3,{.6f,.85f,.4f,1}}, {"Riser air",0,{.8f,1,1,1}} } };
        d[VOLUME] = { nullptr, {}, { nullptr, nullptr, nullptr }, {} };
        d[PAN] = { "Motion", { "Follow pattern", "Auto pan" }, { "Depth", "Auto speed", nullptr },
            { {"Default",0,{1,.5f,0,1}}, {"Gentle",0,{.5f,.5f,0,1}}, {"Slow drift",1,{.7f,0,0,1}}, {"Beat swirl",1,{1,.5f,0,1}}, {"Flutter",1,{.8f,1,0,1}} } };
        d[WIDTH] = { nullptr, {}, { "Strength", "Bass mono", nullptr },
            { {"Default",0,{.5f,0,0,1}}, {"Subtle",0,{.25f,0,0,1}}, {"Super wide",0,{1,.3f,0,1}}, {"Club safe",0,{.6f,.6f,0,1}} } };
        d[VERB] = { nullptr, {}, { "Room size", "Damping", "Stereo" },
            { {"Default",0,{.7f,.4f,1,1}}, {"Small room",0,{.3f,.6f,.7f,1}}, {"Plate",0,{.55f,.1f,1,1}}, {"Warm hall",0,{.82f,.7f,1,1}}, {"Cathedral",0,{.97f,.3f,1,1}} } };
        d[REVERSE] = { "Slice", { "Full step", "Half step", "Quarter step" }, { "Smoothing", "Tone", nullptr },
            { {"Default",0,{0,1,0,1}}, {"Soft swell",0,{.8f,.8f,0,1}}, {"Half flips",1,{.15f,1,0,1}}, {"Quarter chirps",2,{.05f,1,0,1}}, {"Shadow",0,{.5f,.5f,0,.5f}} } };
        d[FOLD] = { "Shape", { "Sine", "Triangle", "Wrap" }, { "Folds", "Bias", "Tone" },
            { {"Default",0,{.5f,0,1,1}}, {"Gentle bend",0,{.15f,0,.8f,1}}, {"Buzz saw",1,{.65f,.2f,.9f,1}}, {"Lopsided",0,{.55f,.8f,.75f,1}}, {"Digital wrap",2,{.4f,0,.85f,1}} } };
        d[STUTTER] = { "Rate", { "Normal", "Half speed", "Double", "Triplet" }, { "Gate", "Smoothing", "Tone" },
            { {"Default",0,{1,0,1,1}}, {"Choppy",0,{.55f,.05f,1,1}}, {"Lazy",1,{1,.3f,.8f,1}}, {"Hyper",2,{.8f,0,1,1}}, {"Triplet roll",3,{.85f,.1f,1,1}} } };
        d[SHUFFLE] = { "Picks", { "By pattern", "Last step", "Random" }, { "Smoothing", "Tone", nullptr },
            { {"Default",0,{0,1,0,1}}, {"Smooth swap",0,{.5f,.85f,0,1}}, {"Echo step",1,{.1f,.7f,0,.6f}}, {"Surprise me",2,{.1f,1,0,1}} } };
        d[TAPE] = { nullptr, {}, { "Curve", "Stop depth", "Tone" },
            { {"Default",0,{T,.5f,1,1}}, {"Gentle drag",0,{T,.25f,.9f,1}}, {"Late brake",0,{.9f,.7f,1,1}}, {"Vinyl stop",0,{.15f,.8f,.6f,1}}, {"Full halt",0,{T,1,.8f,1}} } };
        d[CHOP] = { "Shape", { "Hard gate", "Smooth", "Saw" }, { "Cut width", "Softness", "Speed" },
            { {"Default",0,{.5f,0,.5f,1}}, {"Trance gate",0,{.4f,.25f,.5f,1}}, {"Tremolo",1,{.5f,0,.5f,1}}, {"Pumping",2,{.5f,0,0,1}}, {"Needle",0,{.8f,.05f,1,1}} } };
        d[RING] = { "Wave", { "Sine", "Triangle", "Square" }, { "Base pitch", "Tone", nullptr },
            { {"Default",0,{.5f,1,0,1}}, {"Wobbly radio",0,{.05f,.8f,0,1}}, {"Bell",0,{.85f,1,0,.6f}}, {"Arcade",2,{.6f,.8f,0,1}}, {"Hollow",1,{.35f,.7f,0,1}} } };
        d[ROBOT] = { nullptr, {}, { "Base pitch", "Metal", "Tone" },
            { {"Default",0,{.5f,M,1,1}}, {"Deep android",0,{.2f,.8f,.7f,1}}, {"Tin can",0,{.85f,.7f,1,1}}, {"Vocoder-ish",0,{.55f,.97f,.85f,1}}, {"Subtle droid",0,{.5f,.5f,1,.5f}} } };
        d[WARP] = { "Maths", { "XOR", "Mask", "Shift" }, { "Scramble", "Resolution", "Tone" },
            { {"Default",0,{.5f,.6f,1,1}}, {"Light dust",0,{.15f,.8f,1,1}}, {"Chip glitch",0,{.8f,.2f,.9f,1}}, {"Gated bits",1,{1,.4f,.8f,1}}, {"Overflow",2,{.6f,.5f,.7f,.7f}} } };
        d[SHATTER] = { nullptr, {}, { "Grain size", "Reverse chance", "Smoothing" },
            { {"Default",0,{.5f,.5f,0,1}}, {"Fine dust",0,{.1f,.5f,.1f,1}}, {"Big shards",0,{.9f,.5f,.3f,1}}, {"All backwards",0,{.6f,1,.3f,1}}, {"Forward only",0,{.4f,0,.1f,1}} } };
        d[COLLAPSE] = { nullptr, {}, { "Pitch bend", "Shrink speed", "Smoothing" },
            { {"Default",0,{.5f,.5f,0,1}}, {"Slow melt",0,{.3f,.2f,.4f,1}}, {"Implode",0,{.8f,.9f,0,1}}, {"Steady loop",0,{0,.5f,.2f,1}} } };
        d[CORRUPT] = { "Glitch", { "Everything", "Freeze", "Bit flip", "Wrap", "Dropout" }, { "Chance", "Block speed", "Tone" },
            { {"Default",0,{.5f,.5f,1,1}}, {"Bad wifi",4,{.55f,.35f,1,1}}, {"Scratched CD",1,{.6f,.75f,1,1}}, {"Fried chip",2,{.7f,.5f,.8f,1}}, {"Total loss",0,{1,.8f,1,1}} } };
        return d;
    }();
    return d[(size_t)e];
}

static inline float clampf(float a, float b, float v) { return v < a ? a : v > b ? b : v; }
static inline uint32_t scramble(uint32_t v) { v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; return v ^ (v >> 16); }
static inline float toneHz(float k) { return 200.f * std::pow(100.f, k); }

struct Ring {
    std::vector<float> d; int w = 0;
    void prepare(int n) { d.assign((size_t)n, 0.f); w = 0; }
    void push(float x) { d[(size_t)w] = x; w = (w + 1) % (int)d.size(); }
    float read(float delay) const {
        const int n = (int)d.size(); float p = (float)w - 1.f - clampf(0.f, (float)n - 2.f, delay); if (p < 0) p += n;
        const int i = (int)p % n; const float f = p - std::floor(p);
        return d[(size_t)i] * (1 - f) + d[(size_t)((i + 1) % n)] * f; }
};

struct FxParams { bool on[NFX]; bool keep[NFX]; float amt[NFX]; float k[NFX][NK]; int mode[NFX]; int order[NFX]; };

template <class Reverb>
struct Engine {
    double sr = 44100, grain = 0, ringPhase = 0, lfo = 0;
    float smooth[NFX] {}, gate[NFX] {}, lp[2] {}, ic1[2] {}, ic2[2] {}, held[2] {}, rotHeld[2] {}, tone[NFX][2] {}, side = 0;
    float pink[2] {}, brown[2] {}; int hold[2] {}, rotHold[2] {}, stepNo[NFX] {};
    Ring slice[2][7], pitchBuf[2], flangeBuf[2], robotBuf[2];
    Reverb reverb; uint32_t seed = 0x1234567;

    void prepare(double rate) {
        sr = rate;
        for (int c = 0; c < 2; ++c) {
            for (auto& r : slice[c]) r.prepare((int)(sr * 13));
            pitchBuf[c].prepare((int)sr); flangeBuf[c].prepare((int)sr / 10); robotBuf[c].prepare((int)sr / 25);
            lp[c] = held[c] = ic1[c] = ic2[c] = pink[c] = brown[c] = 0; hold[c] = rotHold[c] = 0;
        }
        for (auto& s : smooth) s = 0; for (auto& g : gate) g = 0;
        for (auto& t : tone) t[0] = t[1] = 0;
        grain = ringPhase = lfo = 0; side = 0;
    }
    float rnd() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float)(seed >> 8) / 8388608.f - 1.f; }
    float pole(float& z, float in, float hz) const {
        z += (1.f - std::exp(-6.2831853f * std::min(hz, (float)sr * .45f) / (float)sr)) * (in - z); return z; }

    // one stereo sample. note/N/T describe each effect's current step, phase is in beats
    void sample(float* x, const int* note, const float* N, const float* T, double phase, const FxParams& P) {
        const float pi = 3.14159265f;
        const float glide = 1.f - std::exp(-1.f / (float)(.004 * sr));
        float mx[NFX];
        for (int e = 0; e < NFX; ++e) {
            const bool bipolar = e == VOLUME || e == PAN || e == WIDTH;
            smooth[e] += glide * ((bipolar ? (note[e] + 12) / 24.f : std::abs(note[e]) / 12.f) - smooth[e]);
            gate[e] += glide * ((note[e] != 0 ? 1.f : 0.f) - gate[e]);
            mx[e] = P.amt[e] * gate[e];
        }
        const bool* on = P.on;
        const float detune = P.k[PITCH][1];
        grain += (1.0 - std::pow(2.0, (note[PITCH] + detune) / 12.0)) / ((.02 + .08 * P.k[PITCH][0]) * sr);
        grain -= std::floor(grain);
        const float win = (float)(sr * (.02 + .08 * P.k[PITCH][0]));
        ringPhase += 27.5 * std::pow(16.0, (double)P.k[RING][0]) * std::pow(2.0, note[RING] / 12.0) / sr; ringPhase -= std::floor(ringPhase);
        lfo += .6 / sr; lfo -= std::floor(lfo);
        const float white[2] = { rnd(), rnd() };
        auto ratio = [&note](int e) { return std::pow(2.f, note[e] / 12.f); };
        auto fade = [](float pos, float size, float k) {
            const float len = k <= 0 ? 96.f : std::max(96.f, std::min(96.f + k * 1900.f, size * .45f));
            return clampf(0.f, 1.f, std::min(pos, size - pos) / len); };

        for (int n = 0; n < NFX; ++n) {
            const int fx = P.order[n];
            const float* k = P.k[fx];
            const float before[2] = { x[0], x[1] };
            if (fx == PAN) {
                if (on[PAN]) {
                    float p = (smooth[PAN] - .5f) * 2.f * P.amt[PAN] * k[0];
                    if (P.mode[PAN] == 1) {
                        const double rates[] = { .25, .5, 1, 2, 4 };
                        p = std::abs(p) * (float)std::sin(6.283185307 * phase * rates[(int)(k[1] * 4 + .5f)]);
                    }
                    x[0] *= std::min(1.f, 1.f - p); x[1] *= std::min(1.f, 1.f + p);
                }
            } else if (fx == WIDTH) {
                if (on[WIDTH]) {
                    const float m = (x[0] + x[1]) * .5f;
                    float sd = (x[0] - x[1]) * .5f * std::max(0.f, 1.f + (smooth[WIDTH] - .5f) * 4.f * P.amt[WIDTH] * k[0]);
                    const float low = pole(side, sd, 500.f * k[1]);
                    if (k[1] > 0) sd -= low;
                    x[0] = m + sd; x[1] = m - sd;
                }
            } else if (fx == VERB) {
                const float send = on[VERB] ? smooth[VERB] * mx[VERB] : 0.f;
                float wl = x[0] * send, wr = x[1] * send; reverb.processStereo(&wl, &wr, 1);
                x[0] += wl; x[1] += wr;
            } else for (int c = 0; c < 2; ++c) {
                float& s = x[c];
                auto play = [&](int e, int slot, float delay, float env) {
                    auto& r = slice[c][slot];
                    r.push(s);
                    if (on[e]) s += mx[e] * (r.read(delay) * env - s);
                };
                switch (fx) {
                case PITCH:
                    pitchBuf[c].push(s);
                    if (on[PITCH]) {
                        const float a = (float)grain, b = std::fmod(a + .5f, 1.f);
                        const float ga = std::sin(pi * a), gb = std::sin(pi * b);
                        s += mx[PITCH] * (pitchBuf[c].read(a * win) * ga * ga + pitchBuf[c].read(b * win) * gb * gb - s);
                    }
                    break;
                case DRIVE:
                    if (on[DRIVE]) {
                        const float g = 1.f + smooth[DRIVE] * P.amt[DRIVE] * 50.f * k[0], y = s * g;
                        float f;
                        switch (P.mode[DRIVE]) {
                            case 1: f = std::tanh(y + .4f) - std::tanh(.4f); break;
                            case 2: f = clampf(-1.f, 1.f, y) * .9f; break;
                            case 3: f = std::copysign(1.f - std::exp(-3.f * std::abs(y)), y) * .85f; break;
                            case 4: f = std::sin(y); break;
                            default: f = std::tanh(y);
                        }
                        s += gate[DRIVE] * (f / std::sqrt(g) * k[2] * 2.f - s);
                    }
                    break;
                case FOLD:
                    if (on[FOLD]) {
                        const float g = 1.f + smooth[FOLD] * 24.f * k[0];
                        auto f = [&](float v) {
                            if (P.mode[FOLD] == 1) return std::asin(std::sin(v)) * 2.f / pi;
                            if (P.mode[FOLD] == 2) return v - 2.f * std::floor((v + 1.f) * .5f);
                            return std::sin(v); };
                        const float b = k[1] * .8f;
                        s += mx[FOLD] * (.7f * (f((s + b) * g) - f(b * g)) - s);
                    }
                    break;
                case CRUSH:
                    if (on[CRUSH]) {
                        const float v = smooth[CRUSH] * P.amt[CRUSH], bits = 2.f + k[0] * 14.f;
                        if (--hold[c] <= 0) {
                            hold[c] = 1 + (int)(v * 60.f * k[1]) + (int)(std::abs(white[c]) * k[2] * 40.f * v);
                            const float q = std::pow(2.f, 15.f - v * (15.f - bits)); held[c] = std::round(s * q) / q; }
                        s += gate[CRUSH] * (held[c] - s);
                    }
                    break;
                case WARP:
                    if (on[WARP]) {
                        const float full = (float)((1 << (5 + (int)(k[1] * 10.f + .5f))) - 1);
                        const int amount = (int)(std::abs(note[WARP]) * 84.f * k[0] + .5f);
                        int q = (int)(clampf(-1.f, 1.f, s) * full);
                        if (P.mode[WARP] == 1) q &= ~amount;
                        else if (P.mode[WARP] == 2) q = (int)std::fmod(q + amount * 4.f, full);
                        else q ^= amount;
                        s += mx[WARP] * .6f * (clampf(-1.f, 1.f, q / full) - s);
                    }
                    break;
                case RING:
                    if (on[RING]) {
                        float w = (float)std::sin(6.283185307 * ringPhase);
                        if (P.mode[RING] == 1) w = std::asin(w) * 2.f / pi;
                        if (P.mode[RING] == 2) w = w >= 0 ? .7f : -.7f;
                        s += mx[RING] * (s * w - s);
                    }
                    break;
                case ROBOT: {
                    const float hz = 27.5f * std::pow(16.f, k[0]) * ratio(ROBOT);
                    const float robot = robotBuf[c].read((float)sr / hz - 1.f);
                    robotBuf[c].push(s + (on[ROBOT] ? robot * .95f * k[1] : 0.f));
                    if (on[ROBOT]) s += mx[ROBOT] * ((s + robot) * .5f - s);
                } break;
                case FILTER:
                    if (on[FILTER]) {
                        const int mode = P.mode[FILTER];
                        const float depth = std::pow(std::pow(.008f, 2.f * k[0]), (1.f - smooth[FILTER]) * P.amt[FILTER]);
                        const float hz = std::min(mode == 1 ? 20.f / depth : 20000.f * depth, (float)sr * .45f);
                        float y;
                        if (mode == 0 && k[1] <= 0) y = pole(lp[c], s, hz);
                        else {
                            const float g = std::tan(pi * hz / (float)sr), r = 2.f - 1.85f * k[1];
                            const float v1 = (ic1[c] + g * (s - ic2[c])) / (1.f + g * (g + r)), v2 = ic2[c] + g * v1;
                            ic1[c] = 2.f * v1 - ic1[c]; ic2[c] = 2.f * v2 - ic2[c];
                            y = (mode == 0 ? v2 : mode == 1 ? s - r * v1 - v2 : v1 * 1.5f) / (1.f + k[1]);
                        }
                        s += gate[FILTER] * (y - s);
                    }
                    break;
                case LIQUID: {
                    const int mode = P.mode[LIQUID];
                    float sec = mode == 1 ? .012f + .03f * k[0] * smooth[LIQUID] : (mode == 2 ? .001f : .0005f) + .014f * k[0] * smooth[LIQUID];
                    sec *= 1.f + .5f * k[2] * (float)std::sin(6.283185307 * (lfo + c * .25));
                    const float tap = flangeBuf[c].read((float)sr * sec);
                    flangeBuf[c].push(s + (on[LIQUID] ? tap * .95f * k[1] * P.amt[LIQUID] : 0.f));
                    if (on[LIQUID]) s = (s + tap * mx[LIQUID]) / (1.f + .5f * mx[LIQUID]);
                } break;
                case NOISE:
                    if (on[NOISE]) {
                        float w = white[0] + (white[c] - white[0]) * k[2], v = w;
                        if (P.mode[NOISE] == 1) v = pole(pink[c], w, 900.f) * 2.2f + w * .2f;
                        if (P.mode[NOISE] == 2) v = pole(brown[c], w, 150.f) * 7.f;
                        if (P.mode[NOISE] == 3) v = w * .12f + (std::abs(white[c]) > .9993f ? w * 3.f : 0.f);
                        if (k[1] < .999f) v = pole(tone[NOISE][c], v, toneHz(k[1]));
                        s += v * smooth[NOISE] * mx[NOISE] * .4f * k[0];
                    }
                    break;
                case CHOP:
                    if (on[CHOP]) {
                        const float speed = std::pow(2.f, (float)(int)(k[2] * 2.f + .5f) - 1.f);
                        const float m = N[CHOP] / ((float)(1 + (std::abs(note[CHOP]) + 2) / 3) * speed), o = std::fmod(T[CHOP], m);
                        float cut;
                        if (P.mode[CHOP] == 1) cut = .5f - .5f * std::cos(2.f * pi * o / m);
                        else if (P.mode[CHOP] == 2) cut = o / m;
                        else {
                            const float start = m * (1.f - k[0]), ramp = k[1] * m * .25f;
                            cut = ramp > 1.f ? clampf(0.f, 1.f, std::min(o - start, m - o) / ramp) : (o > start ? 1.f : 0.f);
                        }
                        s *= 1.f - mx[CHOP] * cut;
                    }
                    break;
                case VOLUME:
                    if (on[VOLUME]) { const float v = 2.f * smooth[VOLUME] - 1.f; s *= 1.f + P.amt[VOLUME] * v; }
                    break;
                case TIME: {
                    const float m = N[TIME] / (float)(1 << P.mode[TIME]);
                    const float o = std::fmod(T[TIME] * (P.keep[TIME] ? 1.f : ratio(TIME)), m);
                    play(TIME, 0, T[TIME] + m - o, fade(o, m, k[0]));
                } break;
                case REVERSE: {
                    const float m = N[REVERSE] / (float)(1 << P.mode[REVERSE]);
                    const float o = std::fmod(T[REVERSE] * (P.keep[REVERSE] ? 1.f : std::pow(2.f, (note[REVERSE] % 12) / 12.f)), m);
                    play(REVERSE, 1, T[REVERSE] + o, fade(o, m, k[0]));
                } break;
                case STUTTER: {
                    const float rates[] = { 1.f, .5f, 2.f, 1.5f };
                    const float m = N[STUTTER] / ((float)(2 << (std::max(0, std::abs(note[STUTTER]) - 1) / 4)) * rates[P.mode[STUTTER]]);
                    const float o = std::fmod(T[STUTTER], m);
                    play(STUTTER, 2, T[STUTTER] - o, fade(o, m * std::max(.05f, k[0]), k[1]));
                } break;
                case SHUFFLE: {
                    int back = 1 + std::max(0, std::abs(note[SHUFFLE]) - 1) % 8;
                    if (P.mode[SHUFFLE] == 1) back = 1;
                    if (P.mode[SHUFFLE] == 2) back = 1 + (int)(scramble((uint32_t)stepNo[SHUFFLE]) % 8);
                    play(SHUFFLE, 3, back * N[SHUFFLE], fade(T[SHUFFLE], N[SHUFFLE], k[0]));
                } break;
                case TAPE: {
                    const float p = 1.f + 3.f * k[0], u = std::max(0.f, T[TAPE] / N[TAPE]);
                    play(TAPE, 4, smooth[TAPE] * 2.f * k[1] * N[TAPE] * std::pow(u, p) / p, fade(T[TAPE], N[TAPE], 0));
                } break;
                case SHATTER: {
                    const float m = std::max(64.f, N[SHATTER] / (float)(2 + std::abs(note[SHATTER]) / 2) * std::pow(4.f, k[0] - .5f));
                    const float o = std::fmod(T[SHATTER], m);
                    const uint32_t h = scramble((uint32_t)(stepNo[SHATTER] * 131 + (int)(T[SHATTER] / m)));
                    const float speeds[] = { -1.f, 1.f, -2.f, 2.f, .5f, -.5f, 1.f, -1.f };
                    float v = P.keep[SHATTER] ? ((h & 8) ? 1.f : -1.f) : speeds[(h >> 4) % 8];
                    if (std::abs(k[1] - .5f) > .001f) v = std::abs(v) * ((float)((h >> 12) % 1000) < k[1] * 1000.f ? -1.f : 1.f);
                    play(SHATTER, 5, (float)(1 + (h >> 8) % 8) * m + o * (1.f - v), fade(o, m, k[2]));
                } break;
                case COLLAPSE: {
                    const float u = T[COLLAPSE] / N[COLLAPSE];
                    const float m = std::max(48.f, N[COLLAPSE] / (float)(2 << std::max(0, std::min(4, (int)(u * 10.f * k[1])))));
                    const float o = std::fmod(T[COLLAPSE], m), bend = 2.f * k[0];
                    const float v = P.keep[COLLAPSE] ? 1.f : note[COLLAPSE] > 0 ? 1.f + u * bend : 1.f - .8f * u * bend;
                    play(COLLAPSE, 6, T[COLLAPSE] + N[COLLAPSE] - o * v, fade(o, m, k[2]));
                } break;
                case CORRUPT:
                    if (on[CORRUPT]) {
                        const uint32_t h = scramble((uint32_t)(int64_t)(phase * 24.0 * std::pow(2.0, (k[1] - .5) * 4.0)));
                        float bad = s;
                        if ((float)(h % 100) < (25 + std::abs(note[CORRUPT]) * 6) * 2.f * k[0])
                            switch (P.mode[CORRUPT] == 0 ? (int)((h >> 8) % 4) : P.mode[CORRUPT] - 1) {
                                case 0: if (--rotHold[c] <= 0) { rotHold[c] = 24 + (int)((h >> 12) % 200); rotHeld[c] = s; } bad = rotHeld[c]; break;
                                case 1: bad = clampf(-1.f, 1.f, (float)((int)(clampf(-1.f, 1.f, s) * 32767.f) ^ (int)((h >> 10) & 0x3fff)) / 32767.f) * .7f; break;
                                case 2: { const float d = s * 9.f; bad = (d - 2.f * std::floor((d + 1.f) * .5f)) * .5f; break; }
                                default: bad = 0.f; break;
                            }
                        s += mx[CORRUPT] * (bad - s);
                    }
                    break;
                default: break;
                }
            }
            if (fx == VOLUME) continue;
            // shared Tone and Blend stages
            int t = -1;
            if (fx == TIME || fx == REVERSE || fx == SHUFFLE || fx == RING) t = 1;
            if (fx == PITCH || fx == FOLD || fx == STUTTER || fx == TAPE || fx == ROBOT || fx == WARP || fx == CORRUPT) t = 2;
            if (fx == DRIVE) t = 1;
            if (t >= 0 && on[fx] && k[t] < .999f) for (int c = 0; c < 2; ++c) {
                const float y = pole(tone[fx][c], x[c], toneHz(k[t])); x[c] += gate[fx] * (y - x[c]); }
            if (k[3] < .999f) for (int c = 0; c < 2; ++c) x[c] = before[c] + k[3] * (x[c] - before[c]);
        }
    }
};
