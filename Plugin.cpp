#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "BinaryData.h"
#include "Fx.h"
using namespace juce;

static const int OLDFX = 20; // effect count in v7/v8 presets
static const int defaultOrder[NFX] = { TIME, REVERSE, STUTTER, SHUFFLE, TAPE, SHATTER, COLLAPSE, PITCH, DRIVE, FOLD, CRUSH, WARP, CORRUPT,
    RING, ROBOT, FILTER, LIQUID, NOISE, CHOP, VOLUME, PAN, WIDTH, VERB };
static bool canKeepPitch(int e) { return e == TIME || e == REVERSE || e == SHATTER || e == COLLAPSE; }
static_assert(NFX == 23, "effect tables must match");
static const char* lenNames[] = {"1/4 beat","1/3 beat","1/2 beat","2/3 beat","1 beat","1/3 bar","1.5 beats","2 beats","2/3 bar","3 beats","1 bar","6 beats","2 bars","3 bars","4 bars"};
static const double lenBeats[] = {.25, 1.0/3, .5, 2.0/3, 1, 4.0/3, 1.5, 2, 8.0/3, 3, 4, 6, 8, 12, 16};
static const char* names[NFX] = {"Time","Pitch","Drive","Crush","Filter","Liquid","Noise","Volume","Pan","Width","Reverb",
    "Reverse","Fold distortion","Stutter","Shuffle","Tape stop","Chop","Ring mod","Robot","Bit warp",
    "Shatter","Collapse","Data corrupt"};
static const char* hints[NFX] = {"Middle is off. Other steps replay the last slice at that pitch","Middle is off. Semitones up or down",
 "Further from the middle is dirtier","Further from the middle is crunchier","Further from the middle closes the filter",
 "Further from the middle sweeps the flanger","Further from the middle is louder noise","Down ducks, middle is unchanged, up boosts","Down is left, up is right",
 "Down is mono, up is wide","Further from the middle sends more reverb","Middle is off. +12 or -12 reverses at original pitch","Further from the middle folds harder",
 "Further from the middle repeats faster","Picks which earlier slice plays","Further from the middle stops harder","Further from the middle chops finer",
 "Middle is off. Each step is a ring mod note","Middle is off. Each step is a metallic note","Further from the middle scrambles more",
 "Throws random grains around. Further from the middle is wilder","Stutter speeds up and falls apart. Up rises, down dives","Further from the middle breaks more of the signal"};

// Built-in presets: every effect folder holds these ten. len indexes lenNames, loops 2-4 add variations
struct Factory { const char* name; int len, loops; float amt; int step[16]; };
static const Factory factory[10] = {
    { "Gentle tap",        10, 1, .45f, { 0,0,0,0, 0,0,0,3, 0,0,0,0, 0,0,0,5 } },
    { "Offbeat bounce",    10, 1, .60f, { 0,0,5,0, 0,0,5,0, 0,0,7,0, 0,0,7,0 } },
    { "End of bar fill",   10, 1, .70f, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 5,7,10,12 } },
    { "Slow build",        12, 1, .70f, { 0,1,2,2, 3,4,4,5, 6,7,7,8, 9,10,11,12 } },
    { "Long fall",         12, 1, .65f, { 12,11,10,9, 8,7,6,5, 4,3,2,1, 0,0,0,0 } },
    { "Half and half",     10, 1, .60f, { 0,0,0,0, 0,0,0,0, -7,-7,-7,-7, -7,-7,-7,-7 } },
    { "CRAZY seesaw",       7, 1, 1.0f, { 12,-12,12,-12, 7,-7,12,-12, 12,-12,5,-5, 12,-12,12,-12 } },
    { "CRAZY machine gun",  4, 2, 1.0f, { 12,0,12,12, 0,12,0,12, -12,-12,0,12, 12,0,-12,12 } },
    { "CRAZY dice roll",    7, 4, .90f, { 9,-4,0,12, -11,2,7,0, -12,5,-8,11, 0,-2,12,-6 } },
    { "CRAZY total meltdown", 0, 4, 1.0f, { 12,-9,6,-12, 3,12,-12,8, -5,12,-7,10, -12,4,11,-12 } },
};

// Rhythm presets: a pulse every 4 steps, so the loop length sets the pulse (4 pulses per loop)
static const char* pulseNames[5] = { "1/4 beat", "1/3 beat", "1/2 beat", "2/3 beat", "1 beat" };
static const int pulseLens[5] = { 4, 5, 7, 8, 10 };
static const char* grooveNames[4] = { "bounce", "offbeat", "gallop", "ping pong" };
static const int grooves[4][16] = {
    { 12,5,0,0,  7,3,0,0,  9,4,0,0,  5,2,0,0 },
    { 0,0,7,7,   0,0,7,7,  0,0,9,9,  0,0,12,12 },
    { 9,0,5,7,   9,0,5,7,  12,0,7,9, 12,0,7,9 },
    { 12,5,0,0, -12,-5,0,0, 7,3,0,0, -7,-3,0,0 },
};

class Ecchifier : public AudioProcessor {
public:
    std::atomic<int> steps[NFX][4][16], lens[NFX][4], pages[NFX], playPos[NFX];
    std::atomic<float> playFine[NFX];
    std::atomic<bool> playing { false };
    std::atomic<float> beat { 0 };
    std::atomic<bool> loaded[NFX];
    std::atomic<int> picks[NFX]; // effect preset in use: 0 none, 1-10 base, 101-120 rhythmic
    SpinLock orderLock; int order[NFX];
    AudioProcessorValueTreeState params;

    Ecchifier() : AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo()).withOutput("Out", AudioChannelSet::stereo())),
        params(*this, nullptr, "P", layout()) {
        for (int e = 0; e < NFX; ++e) {
            order[e] = defaultOrder[e]; loaded[e] = e == VOLUME; picks[e] = 0;
            for (int k = 0; k < NK; ++k) kRaw[e][k] = params.getRawParameterValue("k" + String(e) + "_" + String(k));
            modeRaw[e] = params.getRawParameterValue("mode" + String(e));
            pages[e] = 1; playPos[e] = 0; playFine[e] = 0;
            for (int p = 0; p < 4; ++p) { lens[e][p] = 10; for (int k = 0; k < 16; ++k) steps[e][p][k] = e == VOLUME ? jmin(0, -12 + (k % 4) * 6) : 0; }
        }
    }
    // Snap a semitone value to the chosen scale (0 chromatic, 1 major, 2 minor)
    static int snap(int n, int scale) {
        const int masks[] = { 0xfff, 0xab5, 0x5ad };
        n = jlimit(-12, 12, n);
        while (((masks[scale] >> ((n + 24) % 12)) & 1) == 0) --n;
        return n;
    }
    static AudioProcessorValueTreeState::ParameterLayout layout() {
        AudioProcessorValueTreeState::ParameterLayout l;
        for (int e = 0; e < NFX; ++e) {
            const String n = names[e];
            l.add(std::make_unique<AudioParameterBool>(ParameterID{"on" + String(e), 1}, n + " on", true));
            l.add(std::make_unique<AudioParameterFloat>(ParameterID{"amt" + String(e), 1}, n + " amount", 0.f, 1.f, .7f));
        }
        l.add(std::make_unique<AudioParameterChoice>(ParameterID{"scale", 1}, "Scale", StringArray{"Chromatic","Major","Minor"}, 0));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{"mix", 1}, "Mix", 0.f, 1.f, 1.f));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{"out", 1}, "Output dB", -24.f, 12.f, 0.f));
        for (int e = 0; e < NFX; ++e) if (canKeepPitch(e))
            l.add(std::make_unique<AudioParameterBool>(ParameterID{"keep" + String(e), 1}, String(names[e]) + " bypass pitch", false));
        for (int e = 0; e < NFX; ++e) if (e != VOLUME) {
            const auto& d = fxDef(e);
            for (int k = 0; k < NK; ++k) if (k == 3 || d.knob[k] != nullptr)
                l.add(std::make_unique<AudioParameterFloat>(ParameterID{"k" + String(e) + "_" + String(k), 1},
                    String(names[e]) + " " + (k == 3 ? "Blend" : d.knob[k]), 0.f, 1.f, d.presets[0].k[k]));
            if (d.modeLabel != nullptr) {
                StringArray choices; for (auto* m : d.modes) choices.add(m);
                l.add(std::make_unique<AudioParameterChoice>(ParameterID{"mode" + String(e), 1}, String(names[e]) + " " + d.modeLabel, choices, 0));
            }
        }
        return l;
    }
    // Move an effect one place among the loaded ones; earlier in the list is processed first
    void move(int e, int dir) {
        const SpinLock::ScopedLockType sl(orderLock);
        int at = 0; while (order[at] != e) ++at;
        for (int j = at + dir; j >= 0 && j < NFX; j += dir) if (loaded[order[j]]) {
            for (int k = at; k != j; k += dir) order[k] = order[k + dir];
            order[j] = e; return;
        }
    }
    float val(const String& id) const { return params.getRawParameterValue(id)->load(); }

    void prepareToPlay(double rate, int) override {
        sr = rate;
        engine.prepare(sr);
        engine.reverb.setSampleRate(sr); engine.reverb.reset();
        for (int e = 0; e < NFX; ++e) fx.order[e] = defaultOrder[e];
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        return b.getMainInputChannelSet() == AudioChannelSet::stereo() && b.getMainOutputChannelSet() == AudioChannelSet::stereo(); }

    void processBlock(AudioBuffer<float>& buf, MidiBuffer&) override {
        ScopedNoDenormals nd;
        double bpm = 120;
        bool hostStopped = false;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
            hostStopped = ! pos->getIsPlaying();
            bpm = pos->getBpm().orFallback(120.0);
            if (pos->getIsPlaying()) if (auto q = pos->getPpqPosition()) phase = jmax(0.0, *q);
        }
        const double inc = bpm / 60.0 / sr, spb = sr * 60.0 / jmax(40.0, bpm);
        for (int e = 0; e < NFX; ++e) {
            fx.on[e] = loaded[e] && val("on" + String(e)) > .5f; fx.amt[e] = val("amt" + String(e));
            fx.keep[e] = canKeepPitch(e) && val("keep" + String(e)) > .5f;
            for (int k = 0; k < NK; ++k)
                fx.k[e][k] = kRaw[e][k] != nullptr ? kRaw[e][k]->load() : fxDef(e).presets.empty() ? 1.f : fxDef(e).presets[0].k[k];
            fx.mode[e] = modeRaw[e] != nullptr ? (int)modeRaw[e]->load() : 0;
        }
        { const SpinLock::ScopedTryLockType sl(orderLock); if (sl.isLocked()) std::copy(order, order + NFX, fx.order); }
        engine.reverb.setParameters({ fx.k[VERB][0], fx.k[VERB][1], 1.f, 0.f, fx.k[VERB][2], 0.f });
        const int scale = (int)val("scale");
        const float mix = val("mix"), gain = Decibels::decibelsToGain(val("out"));
        const float glide = 1.f - std::exp(-1.f / (float)(.004 * sr));
        auto* L = buf.getWritePointer(0); auto* R = buf.getWritePointer(1);

        quiet = buf.getMagnitude(0, buf.getNumSamples()) > .001f ? 0.0 : jmin(quiet + buf.getNumSamples(), 1.0e9);
        if (hostStopped && ! wasStopped) engine.reverb.reset();
        wasStopped = hostStopped;
        const bool audible = ! hostStopped && quiet < sr * .4;
        playing = audible; beat = (float)std::fmod(phase, 1.0);
        for (int i = 0; i < buf.getNumSamples(); ++i) {
            int note[NFX]; float N[NFX], T[NFX];
            for (int e = 0; e < NFX; ++e) {
                const int np = pages[e]; double total = 0;
                for (int p = 0; p < np; ++p) total += lenBeats[lens[e][p]];
                double at = std::fmod(phase, total); int p = 0;
                while (p < np - 1 && at >= lenBeats[lens[e][p]]) at -= lenBeats[lens[e][p++]];
                const double len = lenBeats[lens[e][p]], q = at / len * 16.0;
                const int step = jlimit(0, 15, (int)q);
                N[e] = (float)(len / 16.0 * spb); T[e] = (float)(q - step) * N[e];
                engine.stepNo[e] = (int)std::floor(phase / len * 16.0);
                playPos[e] = p * 16 + step; if (audible) playFine[e] = (float)(p * 16 + q);
                note[e] = snap(steps[e][p][step].load(), scale);
            }
            const float dry[2] = { L[i], R[i] };
            float x[2] = { dry[0], dry[1] };
            engine.sample(x, note, N, T, phase, fx);
            run += glide * ((hostStopped ? 0.f : 1.f) - run); if (run < 1.0e-4f) run = 0;
            L[i] = (dry[0] + run * mix * (x[0] - dry[0])) * gain;
            R[i] = (dry[1] + run * mix * (x[1] - dry[1])) * gain;
            phase += inc;
        }
    }
    void getStateInformation(MemoryBlock& mb) override {
        auto t = params.copyState(); String s, l;
        for (int e = 0; e < NFX; ++e) {
            s << pages[e].load() << ' ';
            for (int p = 0; p < 4; ++p) { s << lens[e][p].load() << ' '; for (auto& v : steps[e][p]) s << v.load() << ' '; }
            l << (loaded[e] ? "1" : "0");
        }
        String o; { const SpinLock::ScopedLockType sl(orderLock); for (int e : order) o << e << ' '; }
        t.setProperty("order", o, nullptr); t.setProperty("loops", s, nullptr); t.setProperty("loaded", l, nullptr);
        String pk; for (auto& v : picks) pk << v.load() << ' '; t.setProperty("picks", pk, nullptr);
        if (auto xml = t.createXml()) copyXmlToBinary(*xml, mb);
    }
    void setStateInformation(const void* data, int size) override {
        if (auto xml = getXmlFromBinary(data, size)) {
            auto t = ValueTree::fromXml(*xml);
            auto a = StringArray::fromTokens(t.getProperty("loops").toString(), " ", "");
            const String l = t.getProperty("loaded").toString();
            const int count = l.length();
            if (count < OLDFX || count > NFX || a.size() < count * 69) return;
            auto o = StringArray::fromTokens(t.getProperty("order").toString().trim(), " ", "");
            {
                const SpinLock::ScopedLockType sl(orderLock);
                bool seen[NFX] {}; int n = 0;
                for (auto& v : o) { const int e = v.getIntValue(); if (e >= 0 && e < NFX && ! seen[e]) { order[n++] = e; seen[e] = true; } }
                if (n != NFX) std::copy(defaultOrder, defaultOrder + NFX, order);
            }
            for (int e = count; e < NFX; ++e) loaded[e] = false;
            int i = 0;
            for (int e = 0; e < count; ++e) {
                pages[e] = jlimit(1, 4, a[i++].getIntValue());
                for (int p = 0; p < 4; ++p) { lens[e][p] = jlimit(0, 14, a[i++].getIntValue()); for (auto& v : steps[e][p]) v = a[i++].getIntValue(); }
                loaded[e] = l[e] == '1';
            }
            auto pk = StringArray::fromTokens(t.getProperty("picks").toString(), " ", "");
            for (int e = 0; e < NFX; ++e) picks[e] = jlimit(0, 120, pk[e].getIntValue());
            const auto saved = t.createCopy();
            params.replaceState(t);
            // older presets have no tweak settings: put those back to the original sound
            for (int e = 0; e < NFX; ++e) {
                StringArray ids; ids.add("mode" + String(e));
                for (int k = 0; k < NK; ++k) ids.add("k" + String(e) + "_" + String(k));
                for (auto& id : ids) if (! saved.getChildWithProperty("id", id).isValid())
                    if (auto* q = params.getParameter(id)) q->setValueNotifyingHost(q->getDefaultValue());
            }
        }
    }
    void applyFactory(int e, int i) {
        const auto& f = factory[i];
        const int lengths[] = { f.len, jmax(0, f.len - 3), f.len, jmax(0, f.len - 6) };
        for (int q = 0; q < 4; ++q) {
            lens[e][q] = lengths[q];
            for (int k = 0; k < 16; ++k) { // later loops rotate and flip the shape
                const int v = f.step[(k + q * 5) % 16]; steps[e][q][k] = (q % 2) ? -v : v; }
        }
        pages[e] = f.loops; loaded[e] = true; picks[e] = 1 + i;
    }
    void applyRhythm(int e, int i) {
        lens[e][0] = pulseLens[i / 4];
        for (int k = 0; k < 16; ++k) { // for Volume the groove lifts out of silence
            const int v = grooves[i % 4][k]; steps[e][0][k] = e == VOLUME ? std::abs(v) - 12 : v; }
        pages[e] = 1; loaded[e] = true; picks[e] = 101 + i;
    }
    static File documentsDir() {
        auto d = File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("The Sound Manipulator/Presets");
        d.createDirectory(); return d;
    }
    // Presets folder inside the .vst3 bundle (no folder for the standalone app)
    static File pluginDir() {
        const auto contents = File::getSpecialLocation(File::currentExecutableFile).getParentDirectory().getParentDirectory();
        return contents.getFileName() == "Contents" ? contents.getChildFile("Resources/Presets") : File();
    }
    // Windows may protect Program Files, so only save into the plugin folder if a test write works
    static File presetDir() {
        const auto d = pluginDir();
        if (d != File() && d.createDirectory().wasOk()) {
            const auto probe = d.getNonexistentChildFile("write-test", ".tmp");
            if (probe.create().wasOk()) { probe.deleteFile(); return d; }
        }
        return documentsDir();
    }
    static File userDir() { const auto d = presetDir().getChildFile("User"); d.createDirectory(); return d; }
    // "Folder/Sub/Name" -> safe path below the User folder; empty File if nothing usable
    static File inUserDir(const String& text) {
        auto f = userDir(); bool any = false;
        for (auto& part : StringArray::fromTokens(text, "/\\", "")) {
            const auto n = File::createLegalFileName(part.trim());
            if (n.isNotEmpty() && ! n.containsOnly(".")) { f = f.getChildFile(n); any = true; }
        }
        return any ? f : File();
    }
    bool savePreset(const File& f) {
        MemoryBlock mb; getStateInformation(mb);
        auto x = getXmlFromBinary(mb.getData(), (int)mb.getSize());
        return x != nullptr && f.getParentDirectory().createDirectory().wasOk() && x->writeTo(f);
    }
    bool loadPreset(const File& f) {
        auto x = parseXML(f);
        if (x == nullptr || !x->hasTagName("P") || x->getStringAttribute("loaded").length() < OLDFX
            || StringArray::fromTokens(x->getStringAttribute("loops"), " ", "").size() < OLDFX * 69) return false;
        MemoryBlock mb; copyXmlToBinary(*x, mb); setStateInformation(mb.getData(), (int)mb.getSize()); return true;
    }
    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "The Sound Manipulator"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
private:
    double quiet = 1.0e9, sr = 44100, phase = 0;
    float run = 1; bool wasStopped = false;
    Engine<Reverb> engine; FxParams fx {};
    std::atomic<float>* kRaw[NFX][NK] {}; std::atomic<float>* modeRaw[NFX] {};
};

static const Colour ink(0xff140b11), rose(0xffffc7dc), pink(0xffff9ec4), cream(0xfffff5f9), shade(0xbc3b2634), plum(0xf23b2634);

static void glow(Graphics& g, Rectangle<float> r, Colour c, float corner) {
    for (int k = 5; k > 0; --k) { g.setColour(c.withAlpha(.05f)); g.fillRoundedRectangle(r.expanded(k * 2.f), corner + k * 2.f); }
}
static void softPanel(Graphics& g, Rectangle<float> a, Colour col, float corner) {
    g.setColour(col); g.fillRoundedRectangle(a, corner);
    g.setColour(pink.withAlpha(.45f)); g.drawRoundedRectangle(a, corner, 1.f);
}
// animation values are kept on each component and advanced by the editor timer
static float anim(const Component& c, const char* id, float fallback = 0.f) { return (float) c.getProperties().getWithDefault(id, fallback); }

struct SoftLook : LookAndFeel_V4 {
    void drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s) override {
        const float cy = y + h * .5f, r = 7.f + 2.f * anim(s, "hov");
        const Rectangle<float> track((float)x, cy - 4, (float)w, 8);
        g.setColour(ink.withAlpha(.4f)); g.fillRoundedRectangle(track, 4);
        g.setColour(pink); g.fillRoundedRectangle(track.withRight(jmax(pos, x + 8.f)), 4);
        g.setColour(cream.withAlpha(.25f * anim(s, "hov") + .1f)); g.fillEllipse(pos - r - 4, cy - r - 4, r * 2 + 8, r * 2 + 8);
        g.setColour(cream); g.fillEllipse(pos - r, cy - r, r * 2, r * 2);
        g.setColour(pink); g.drawEllipse(pos - r, cy - r, r * 2, r * 2, 2);
    }
    void drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float from, float to, Slider& s) override {
        const float r = jmin(w, h) * .5f - 6.f, cx = x + w * .5f, cy = y + h * .5f, hov = anim(s, "hov"), angle = from + pos * (to - from);
        Path back, arc;
        back.addCentredArc(cx, cy, r, r, 0.f, from, to, true); arc.addCentredArc(cx, cy, r, r, 0.f, from, angle, true);
        const PathStrokeType stroke(5.f, PathStrokeType::curved, PathStrokeType::rounded);
        g.setColour(ink.withAlpha(.45f)); g.strokePath(back, stroke);
        g.setColour(pink.withAlpha(.25f * hov)); g.strokePath(arc, PathStrokeType(10.f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour(pink); g.strokePath(arc, stroke);
        const float k = r - 7.f;
        g.setGradientFill(ColourGradient(cream, cx, cy - k, rose.darker(.05f * (1 - hov)), cx, cy + k, false)); g.fillEllipse(cx - k, cy - k, k * 2, k * 2);
        const float px = cx + std::sin(angle) * (k - 5), py = cy - std::cos(angle) * (k - 5);
        g.setColour(ink); g.fillEllipse(px - 2.5f, py - 2.5f, 5, 5);
    }
    Label* createSliderTextBox(Slider& s) override {
        auto* l = LookAndFeel_V4::createSliderTextBox(s);
        l->getProperties().set("pill", true);
        l->setColour(Label::textColourId, ink); l->setColour(Label::outlineColourId, Colours::transparentBlack);
        l->setColour(Label::textWhenEditingColourId, ink); l->setColour(Label::backgroundWhenEditingColourId, cream);
        return l;
    }
    void drawLabel(Graphics& g, Label& l) override {
        if (! l.getProperties().contains("pill")) { LookAndFeel_V4::drawLabel(g, l); return; }
        const auto a = l.getLocalBounds().toFloat().reduced(1.f);
        g.setColour(rose); g.fillRoundedRectangle(a, a.getHeight() * .5f);
        if (! l.isBeingEdited()) { g.setColour(ink); g.setFont(Font(12.5f, Font::bold)); g.drawText(l.getText(), a, Justification::centred); }
    }
    void drawButtonBackground(Graphics& g, Button& b, const Colour&, bool, bool down) override {
        const float hov = anim(b, "hov"), tog = anim(b, "tog"), t = anim(b, "rip", 1.f);
        const auto a = b.getLocalBounds().toFloat().reduced(down ? 2.5f : 1.5f);
        const float corner = jmin(15.f, a.getHeight() * .5f);
        softPanel(g, a, shade.interpolatedWith(rose, tog).brighter(.25f * hov), corner);
        if (t < 1.f) { // soft ripple from where the click landed
            Graphics::ScopedSaveState save(g);
            Path clip; clip.addRoundedRectangle(a, corner); g.reduceClipRegion(clip);
            const float rad = 6.f + t * b.getWidth();
            g.setColour((tog > .5f ? pink : cream).withAlpha(.4f * (1.f - t)));
            g.fillEllipse(anim(b, "rx") - rad, anim(b, "ry") - rad, rad * 2, rad * 2);
        }
    }
    void drawButtonText(Graphics& g, TextButton& b, bool over, bool down) override {
        const Colour col = b.getToggleState() ? ink : rose;
        const float cx = b.getWidth() * .5f, cy = b.getHeight() * .5f;
        if (b.getProperties().contains("arrow")) {
            const int dir = (int) b.getProperties()["arrow"]; // 0 left, 1 right, 2 up, 3 down
            const float s = dir == 1 || dir == 3 ? 1.f : -1.f;
            Path p;
            if (dir < 2) p.addTriangle(cx + 5 * s, cy, cx - 4 * s, cy - 6, cx - 4 * s, cy + 6);
            else p.addTriangle(cx, cy + 5 * s, cx - 6, cy - 4 * s, cx + 6, cy - 4 * s);
            g.setColour(col.withMultipliedAlpha(b.isEnabled() ? 1.f : .35f)); g.fillPath(p); return;
        }
        if (b.getProperties().contains("icon")) {
            g.setColour(col.withMultipliedAlpha(b.isEnabled() ? 1.f : .35f));
            const PathStrokeType line(1.8f, PathStrokeType::curved, PathStrokeType::rounded);
            Path p;
            if ((int) b.getProperties()["icon"] == 1) { // trash can
                p.startNewSubPath(cx - 7, cy - 4); p.lineTo(cx + 7, cy - 4);
                p.startNewSubPath(cx - 3, cy - 4); p.lineTo(cx - 3, cy - 7); p.lineTo(cx + 3, cy - 7); p.lineTo(cx + 3, cy - 4);
                p.startNewSubPath(cx - 5, cy - 4); p.lineTo(cx - 4, cy + 8); p.lineTo(cx + 4, cy + 8); p.lineTo(cx + 5, cy - 4);
                p.startNewSubPath(cx - 1.5f, cy - 1); p.lineTo(cx - 1.5f, cy + 5);
                p.startNewSubPath(cx + 1.5f, cy - 1); p.lineTo(cx + 1.5f, cy + 5);
                g.strokePath(p, line);
            } else { // undo arrow
                p.addCentredArc(cx, cy + 1, 6.5f, 6.5f, 0.f, -1.2f, 2.9f, true);
                g.strokePath(p, line);
                Path head; head.addTriangle(cx - 7.8f, cy + 3.3f, cx - 10.2f, cy - 3.0f, cx - 1.9f, cy + .2f);
                g.fillPath(head);
            }
            return;
        }
        LookAndFeel_V4::drawButtonText(g, b, over, down);
    }
    void drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& c) override {
        const float hov = anim(c, "hov");
        softPanel(g, { 1.5f, 1.5f, w - 3.f, h - 3.f }, shade.brighter(.2f * hov), jmin(15.f, h * .5f));
        Path p; const float x = w - 15.f, y = h * .5f + hov;
        p.addTriangle(x - 5, y - 3, x + 5, y - 3, x, y + 4);
        g.setColour(pink); g.fillPath(p);
    }
};

struct Drawer : Component {
    ComboBox preset, mode; Slider main, knob[3];
    String title, modeName, mainName, knobName[3];
    Drawer() {
        for (auto* c : std::initializer_list<Component*>{ &preset, &mode, &main, &knob[0], &knob[1], &knob[2] }) addAndMakeVisible(*c);
        main.setSliderStyle(Slider::LinearHorizontal); main.setTextBoxStyle(Slider::TextBoxRight, false, 70, 22);
        for (auto& k : knob) { k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag); k.setTextBoxStyle(Slider::TextBoxBelow, false, 72, 20); }
        preset.setTextWhenNothingSelected("Custom");
    }
    static constexpr int fullHeight = 176;
    void resized() override { // contents stick to the bottom edge, so they slide down with the drawer
        const int y = getHeight() - fullHeight;
        preset.setBounds(96, y + 46, 220, 30); mode.setBounds(96, y + 86, 220, 30);
        main.setBounds(96, y + 130, 330, 30);
        for (int i = 0; i < 3; ++i) knob[i].setBounds(448 + i * 104, y + 60, 96, 104);
    }
    void paint(Graphics& g) override {
        const int y = getHeight() - fullHeight;
        const auto a = getLocalBounds().toFloat().reduced(1.f);
        g.setColour(plum); g.fillRoundedRectangle(a, 14);
        g.setColour(pink); g.drawRoundedRectangle(a, 14, 1.4f);
        g.setColour(cream); g.setFont(Font(17.f, Font::bold | Font::italic)); g.drawText(title, 18, y + 12, 300, 24, Justification::centredLeft);
        g.setFont(Font(13.f, Font::bold)); g.setColour(rose);
        g.drawText("Preset", 18, y + 46, 74, 30, Justification::centredLeft);
        if (mode.isVisible()) g.drawText(modeName, 18, y + 86, 74, 30, Justification::centredLeft);
        if (main.isVisible()) g.drawText(mainName, 18, y + 130, 76, 30, Justification::centredLeft);
        for (int i = 0; i < 3; ++i) if (knob[i].isVisible()) g.drawText(knobName[i], 448 + i * 104, y + 38, 96, 20, Justification::centred);
    }
};

class Editor : public AudioProcessorEditor, private Timer, private Button::Listener {
public:
    explicit Editor(Ecchifier& pr) : AudioProcessorEditor(pr), p(pr) {
        setLookAndFeel(&look); auto& lf = look;
        lf.setColour(TextButton::buttonColourId, shade); lf.setColour(TextButton::buttonOnColourId, cream);
        lf.setColour(TextButton::textColourOffId, rose); lf.setColour(TextButton::textColourOnId, ink);
        lf.setColour(Slider::textBoxTextColourId, cream); lf.setColour(Slider::textBoxBackgroundColourId, shade);
        lf.setColour(ComboBox::textColourId, cream); lf.setColour(PopupMenu::textColourId, cream);
        lf.setColour(PopupMenu::highlightedBackgroundColourId, pink); lf.setColour(PopupMenu::highlightedTextColourId, ink);
        lf.setColour(ComboBox::backgroundColourId, shade); lf.setColour(PopupMenu::backgroundColourId, plum);
        for (int e = 0; e < NFX; ++e) { addChildComponent(rows[e]); rows[e].onClick = [this, e] { select(e); }; }
        for (auto* c : std::initializer_list<Component*>{ &add, &up, &down, &power, &amount, &tweak, &options, &prev, &next, &addLoop, &delLoop,
                                                         &len, &scale, &mix, &out, &presets, &presetName, &save, &exportTo, &more, &undoButton, &trash }) addAndMakeVisible(*c);
        for (auto* c : std::initializer_list<Component*>{ &keepPitch, &pickPrev, &pickNext }) addChildComponent(*c);
        addChildComponent(drawer);

        add.setButtonText("+ Add effect"); power.setButtonText("Effect on"); power.setClickingTogglesState(true);
        keepPitch.setButtonText("Bypass pitch"); keepPitch.setClickingTogglesState(true);
        tweak.setButtonText("Tweak sound"); options.setButtonText("Options");
        addLoop.setButtonText("+"); delLoop.setButtonText("-");
        save.setButtonText("Save"); exportTo.setButtonText("Export"); more.setButtonText("More");
        up.getProperties().set("arrow", 2); down.getProperties().set("arrow", 3);
        for (auto* b : { &prev, &pickPrev }) b->getProperties().set("arrow", 0);
        for (auto* b : { &next, &pickNext }) b->getProperties().set("arrow", 1);

        trash.getProperties().set("icon", 1); undoButton.getProperties().set("icon", 2);
        trash.onClick = [this] { optionChosen(3); };
        undoButton.onClick = [this] { undo(); };
        up.onClick = [this] { if (cur >= 0) { p.move(cur, -1); resized(); } };
        down.onClick = [this] { if (cur >= 0) { p.move(cur, 1); resized(); } };
        prev.onClick = [this] { show(page - 1); }; next.onClick = [this] { show(page + 1); };
        pickPrev.onClick = [this] { stepPick(-1); }; pickNext.onClick = [this] { stepPick(1); };
        tweak.onClick = [this] { drawerWanted = ! drawerWanted; };
        addLoop.onClick = [this] {
            if (cur < 0 || p.pages[cur] >= 4) return;
            const int q = p.pages[cur];
            for (int k = 0; k < 16; ++k) p.steps[cur][q][k] = p.steps[cur][page][k].load();
            p.lens[cur][q] = p.lens[cur][page].load(); p.pages[cur] = q + 1; show(q);
        };
        delLoop.onClick = [this] {
            if (cur < 0 || p.pages[cur] <= 1) return;
            for (int q = page; q < p.pages[cur] - 1; ++q) { p.lens[cur][q] = p.lens[cur][q + 1].load(); for (int k = 0; k < 16; ++k) p.steps[cur][q][k] = p.steps[cur][q + 1][k].load(); }
            p.pages[cur] = p.pages[cur] - 1; show(page);
        };
        for (int k = 0; k < 15; ++k) len.addItem(lenNames[k], k + 1);
        len.onChange = [this] { if (cur >= 0) p.lens[cur][page] = len.getSelectedId() - 1; };
        add.onClick = [this] {
            PopupMenu m; m.setLookAndFeel(&look);
            for (int e = 0; e < NFX; ++e) m.addItem(e + 1, names[e], ! p.loaded[e]);
            m.showMenuAsync(PopupMenu::Options().withTargetComponent(add), [safe = self()](int id) {
                if (safe == nullptr || id == 0) return;
                safe->p.loaded[id - 1] = true; safe->set("on" + String(id - 1), 1.f); safe->select(id - 1); safe->resized(); });
        };
        options.onClick = [this] {
            PopupMenu m; m.setLookAndFeel(&look);
            m.addItem(1, "Reset this loop to 0", cur >= 0); m.addItem(2, "Randomise all loaded effects");
            m.showMenuAsync(PopupMenu::Options().withTargetComponent(options), [safe = self()](int id) {
                if (safe != nullptr && id > 0) safe->optionChosen(id); });
        };
        more.onClick = [this] {
            PopupMenu m; m.setLookAndFeel(&look);
            const int i = presets.getSelectedId() - 1;
            m.addItem(1, "Import preset...");
            m.addItem(2, "Delete selected preset", i >= 0 && i < files.size());
            m.addSeparator();
            m.addItem(3, "New folder (type its name first)"); m.addItem(4, "Open presets folder"); m.addItem(5, "Refresh list");
            m.showMenuAsync(PopupMenu::Options().withTargetComponent(more), [safe = self()](int id) {
                if (safe != nullptr && id > 0) safe->fileChosen(id); });
        };

        for (auto* s : { &amount, &mix, &out }) { s->setTextBoxStyle(Slider::TextBoxRight, false, 58, 22); s->sendLookAndFeelChange(); }
        for (auto* s : { &drawer.main, &drawer.knob[0], &drawer.knob[1], &drawer.knob[2] }) s->sendLookAndFeelChange();
        scale.addItemList({ "Chromatic", "Major", "Minor" }, 1);
        scaleA = std::make_unique<CA>(p.params, "scale", scale);
        mixA = std::make_unique<SA>(p.params, "mix", mix); outA = std::make_unique<SA>(p.params, "out", out);
        percent(mix);
        out.textFromValueFunction = [](double v) { return String(v, 1) + " dB"; };
        out.valueFromTextFunction = [](const String& t) { return t.getDoubleValue(); }; out.updateText();

        drawer.preset.onChange = [this] {
            const int i = drawer.preset.getSelectedId() - 1;
            if (cur < 0 || i < 0) return;
            const auto& pr2 = fxDef(cur).presets[(size_t)i];
            set("mode" + String(cur), (float)pr2.mode);
            for (int k = 0; k < NK; ++k) set("k" + String(cur) + "_" + String(k), pr2.k[k]);
        };

        presets.setTextWhenNothingSelected("Load preset"); presets.setTextWhenNoChoicesAvailable("No saved presets yet");
        presetName.setTextToShowWhenEmpty("Preset name", pink.withAlpha(.6f));
        presetName.setColour(TextEditor::backgroundColourId, shade); presetName.setColour(TextEditor::textColourId, cream);
        presetName.setColour(TextEditor::outlineColourId, pink.withAlpha(.45f));
        presetName.onTextChange = [this] { save.setButtonText("Save"); };
        listPresets({});
        presets.onChange = [this] {
            const int id = presets.getSelectedId(), i = id - 1;
            if (id >= 200000) loadRhythm((id - 200000) / 20, (id - 200000) % 20);
            else if (id >= 100000) loadFactory((id - 100000) / 10, (id - 100000) % 10);
            else if (i >= 0 && i < files.size()) load(files[i]);
        };
        save.onClick = [this] { // always saves inside the User folder
            auto typed = presetName.getText().trim().replaceCharacter('\\', '/');
            if (typed.startsWithIgnoreCase("User/")) typed = typed.substring(5);
            const auto base = Ecchifier::inUserDir(typed);
            if (base == File() || typed.endsWithChar('/')) { note("Type a preset name first"); return; }
            const auto f = base.getSiblingFile(base.getFileName() + ".smpreset");
            if (f.existsAsFile() && save.getButtonText() == "Save") { save.setButtonText("Replace?"); return; }
            save.setButtonText("Save");
            if (p.savePreset(f)) { listPresets(f); note("Saved to User: " + shortName(f)); } else note("Could not save the preset");
        };
        exportTo.onClick = [this] { // the file window starts in the presets folder, then shows the result there
            const auto name = File::createLegalFileName(presetName.getText().trim().fromLastOccurrenceOf("/", false, false));
            chooser = std::make_unique<FileChooser>("Export preset", Ecchifier::presetDir()
                .getChildFile((name.isEmpty() ? String("My preset") : name) + ".smpreset"), "*.smpreset");
            chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                [this](const FileChooser& fc) {
                    auto f = fc.getResult();
                    if (f == File()) return;
                    f = f.withFileExtension("smpreset");
                    if (p.savePreset(f)) { listPresets({}); f.revealToUser(); note("Preset exported"); }
                    else note("Could not export the preset");
                });
        };

        wire(*this);
        setSize(1000, 660);
        select(firstLoaded()); lastState = snapshot(); startTimerHz(60);
    }
    ~Editor() override { setLookAndFeel(nullptr); }

    void wire(Component& parent) { for (auto* c : parent.getChildren()) { if (auto* b = dynamic_cast<Button*>(c)) b->addListener(this); if (c == &drawer) wire(*c); } }
    void buttonClicked(Button* b) override {
        const auto m = b->getMouseXYRelative();
        b->getProperties().set("rip", 0.f); b->getProperties().set("rx", m.x); b->getProperties().set("ry", m.y);
    }
    void animate(Component& parent) {
        for (auto* c : parent.getChildren()) {
            auto& pr = c->getProperties();
            const float hov = anim(*c, "hov");
            const bool over = c->isEnabled() && c->isMouseOverOrDragging(true);
            pr.set("hov", hov + ((over ? 1.f : 0.f) - hov) * .16f);
            if (auto* b = dynamic_cast<Button*>(c)) {
                const float tog = anim(*c, "tog");
                pr.set("tog", tog + ((b->getToggleState() ? 1.f : 0.f) - tog) * .25f);
                pr.set("rip", jmin(1.f, anim(*c, "rip", 1.f) + .045f));
            }
            if (c->isVisible()) c->repaint();
            if (c == &drawer) animate(*c);
        }
    }
    Component::SafePointer<Editor> self() { return Component::SafePointer<Editor>(this); }
    MemoryBlock snapshot() { MemoryBlock mb; p.getStateInformation(mb); return mb; }
    void remember() { // stores the state from before the latest change
        auto now = snapshot();
        if (now != lastState) { history.push_back(lastState); if (history.size() > 60) history.erase(history.begin()); lastState = now; }
    }
    void undo() {
        remember();
        if (history.empty()) return;
        const auto old = history.back(); history.pop_back();
        p.setStateInformation(old.getData(), (int)old.getSize());
        lastState = snapshot();
        presets.setSelectedId(0, dontSendNotification);
        const int keepPage = page;
        select(cur >= 0 && p.loaded[cur] ? cur : firstLoaded()); show(keepPage);
        note("Undone");
    }
    // the box at the top follows the effect preset of the selected effect
    void syncTop() {
        const int v = cur < 0 ? 0 : p.picks[cur].load(), shown = presets.getSelectedId();
        if (shown > 0 && shown < 100000) return; // a saved preset is shown: leave it
        const int id = v > 100 ? 200000 + cur * 20 + v - 101 : v > 0 ? 100000 + cur * 10 + v - 1 : 0;
        if (id != shown) presets.setSelectedId(id, dontSendNotification);
    }
    int firstLoaded() const { for (int e = 0; e < NFX; ++e) if (p.loaded[e]) return e; return -1; }

    void optionChosen(int id) {
        if (id == 1 && cur >= 0) for (auto& v : p.steps[cur][page]) v = 0;
        if (id == 2) {
            auto& r = Random::getSystemRandom();
            for (int e = 0; e < NFX; ++e) if (p.loaded[e]) {
                for (auto& loop : p.steps[e]) for (auto& v : loop) v = Ecchifier::snap(r.nextInt(25) - 12, (int)p.val("scale"));
                set("amt" + String(e), .3f + .7f * r.nextFloat());
                set("on" + String(e), 1.f);
                p.picks[e] = 0;
            }
            presets.setSelectedId(0, dontSendNotification); syncTop();
        }
        if (id == 3 && cur >= 0) { p.loaded[cur] = false; p.picks[cur] = 0; select(firstLoaded()); resized(); }
    }
    void fileChosen(int id) {
        if (id == 1) {
            chooser = std::make_unique<FileChooser>("Import preset", File::getSpecialLocation(File::userDesktopDirectory), "*.smpreset");
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this](const FileChooser& fc) {
                const auto f = fc.getResult();
                if (f == File() || ! load(f)) return;
                auto to = Ecchifier::userDir().getChildFile(f.getFileName());
                if (f != to) { to = to.getNonexistentSibling(); f.copyFileTo(to); }
                listPresets(to);
            });
        } else if (id == 2) {
            const int i = presets.getSelectedId() - 1;
            if (i < 0 || i >= files.size()) return;
            const auto f = files[i];
            PopupMenu m; m.setLookAndFeel(&look);
            m.addSectionHeader("Delete " + f.getFileNameWithoutExtension() + "?"); m.addItem(1, "Yes, delete it"); m.addItem(2, "Cancel");
            m.showMenuAsync(PopupMenu::Options().withTargetComponent(more), [safe = self(), f](int r) {
                if (safe == nullptr || r != 1) return;
                if (f.moveToTrash() || f.deleteFile()) { safe->listPresets({}); safe->presetName.clear(); safe->note("Deleted " + f.getFileNameWithoutExtension()); }
                else safe->note("Could not delete the preset");
            });
        } else if (id == 3) {
            const auto d = Ecchifier::inUserDir(presetName.getText());
            if (d == File()) note("Type a folder name in the box first");
            else if (d.createDirectory().wasOk()) { presetName.setText(d.getRelativePathFrom(Ecchifier::userDir()).replaceCharacter('\\', '/') + "/", false); listPresets({}); note("Folder made. Add a preset name and Save"); }
            else note("Could not make the folder");
        } else if (id == 4) Ecchifier::presetDir().startAsProcess();
        else { listPresets({}); note("Preset list refreshed"); }
    }
    void listPresets(const File& current) {
        Ecchifier::userDir();
        files.clear();
        presets.clear(dontSendNotification);
        auto& menu = *presets.getRootMenu();
        const auto root = Ecchifier::presetDir();
        addFolder(menu, root, 0);
        for (auto other : { Ecchifier::documentsDir(), Ecchifier::pluginDir() })
            if (other != root && other.isDirectory() && other.getNumberOfChildFiles(File::findFilesAndDirectories) > 0) {
                PopupMenu sub; addFolder(sub, other, 0);
                menu.addSubMenu(other == Ecchifier::pluginDir() ? "Plugin folder presets" : "Documents presets", sub);
            }
        menu.addSeparator();
        menu.addSectionHeader("Effect presets");
        for (int e = 0; e < NFX; ++e) {
            PopupMenu folder;
            for (int i = 0; i < 10; ++i) folder.addItem(100000 + e * 10 + i, factory[i].name);
            PopupMenu rhythm;
            for (int i = 0; i < 20; ++i) rhythm.addItem(200000 + e * 20 + i, String(pulseNames[i / 4]) + " " + grooveNames[i % 4]);
            folder.addSubMenu("Rhythmic", rhythm);
            menu.addSubMenu(names[e], folder);
        }
        presets.setSelectedId(files.indexOf(current) + 1, dontSendNotification);
    }
    void addFolder(PopupMenu& menu, const File& dir, int depth) {
        auto dirs = dir.findChildFiles(File::findDirectories, false); dirs.sort();
        if (depth < 4) for (auto& d : dirs) { PopupMenu sub; addFolder(sub, d, depth + 1); menu.addSubMenu(d.getFileName(), sub); }
        auto found = dir.findChildFiles(File::findFiles, false, "*.smpreset"); found.sort();
        for (auto& f : found) { files.add(f); menu.addItem(files.size(), f.getFileNameWithoutExtension()); }
        if (depth > 0 && found.isEmpty() && dirs.isEmpty()) menu.addItem(900000, "(empty)", false);
    }
    // name shown in the box, including its folders inside User
    static String shortName(const File& f) {
        const auto user = Ecchifier::userDir();
        return f.isAChildOf(user) ? f.getRelativePathFrom(user).replaceCharacter('\\', '/').upToLastOccurrenceOf(".", false, false)
                                  : f.getFileNameWithoutExtension();
    }
    void note(const String& m) { message = m; messageUntil = tick + 180; repaint(); }
    bool load(const File& f) {
        if (! p.loadPreset(f)) { note("That file is not a preset for this version"); return false; }
        presetName.setText(shortName(f), false); save.setButtonText("Save");
        select(firstLoaded()); resized(); note("Loaded " + f.getFileNameWithoutExtension());
        return true;
    }
    void loadFactory(int e, int i) {
        presets.setSelectedId(100000 + e * 10 + i, dontSendNotification);
        p.applyFactory(e, i);
        set("on" + String(e), 1.f); set("amt" + String(e), factory[i].amt);
        if (canKeepPitch(e)) set("keep" + String(e), 0.f);
        select(e); resized(); note("Loaded " + String(names[e]) + ": " + factory[i].name);
    }
    void loadRhythm(int e, int i) {
        presets.setSelectedId(200000 + e * 20 + i, dontSendNotification);
        p.applyRhythm(e, i);
        set("on" + String(e), 1.f); set("amt" + String(e), .8f);
        if (canKeepPitch(e)) set("keep" + String(e), 0.f);
        select(e); resized(); note("Loaded " + String(names[e]) + ": " + pulseNames[i / 4] + " " + grooveNames[i % 4]);
    }
    void stepPick(int dir) { // arrows stay inside the folder the preset came from
        if (cur < 0) return;
        const int v = p.picks[cur];
        if (v > 100) loadRhythm(cur, (v - 101 + dir + 20) % 20);
        else if (v > 0) loadFactory(cur, (v - 1 + dir + 10) % 10);
    }
    String pickName() const {
        const int v = cur < 0 ? 0 : p.picks[cur].load();
        if (v > 100) return "Rhythmic: " + String(pulseNames[(v - 101) / 4]) + " " + grooveNames[(v - 101) % 4];
        return v > 0 ? String(factory[v - 1].name) : String();
    }
    void show(int q) {
        page = cur < 0 ? 0 : jlimit(0, p.pages[cur] - 1, q);
        if (cur >= 0) len.setSelectedId(p.lens[cur][page] + 1, dontSendNotification);
        fadeIn = 1; repaint();
    }
    void set(const String& id, float v) { if (auto* q = p.params.getParameter(id)) q->setValueNotifyingHost(q->convertTo0to1(v)); }
    static void percent(Slider& s) {
        s.textFromValueFunction = [](double v) { return String(roundToInt(v * 100)) + "%"; };
        s.valueFromTextFunction = [](const String& t) { return t.getDoubleValue() / 100.0; }; s.updateText();
    }
    static String knobText(int e, int k, double v) {
        const bool toneKnob = (k == 1 && (e == TIME || e == REVERSE || e == SHUFFLE || e == RING || e == DRIVE || e == NOISE))
            || (k == 2 && (e == PITCH || e == FOLD || e == STUTTER || e == TAPE || e == ROBOT || e == WARP || e == CORRUPT));
        if (toneKnob) return v >= .999 ? String("Open") : String(roundToInt(toneHz((float)v))) + " Hz";
        if (e == PITCH && k == 0) return String(roundToInt(20 + 80 * v)) + " ms";
        if (e == PITCH && k == 1) return String(roundToInt(100 * v)) + " ct";
        if (e == DRIVE && (k == 0 || k == 2)) return String(roundToInt(v * 200)) + "%";
        if (e == CRUSH && k == 0) return String(2.0 + 14.0 * v, 1) + " bit";
        if (e == CRUSH && k == 1) return String(1 + roundToInt(60 * v)) + "x";
        if ((e == RING || e == ROBOT) && k == 0) return String(roundToInt(27.5 * std::pow(16.0, v))) + " Hz";
        if (e == WARP && k == 1) return String(6 + (int)(v * 10 + .5)) + " bit";
        if (e == CHOP && k == 2) return v < .25 ? "Half" : v < .75 ? "Normal" : "Double";
        if (e == PAN && k == 1) { const char* r[] = { "4 beats", "2 beats", "1 beat", "1/2 beat", "1/4 beat" }; return r[(int)(v * 4 + .5)]; }
        return String(roundToInt(v * 100)) + "%";
    }
    void setupDrawer(int e) {
        modeA.reset(); for (auto& a : knobA) a.reset();
        drawer.preset.clear(dontSendNotification); drawer.mode.clear(dontSendNotification);
        if (e < 0 || e == VOLUME) return;
        const auto& d = fxDef(e);
        drawer.title = String(names[e]) + " settings";
        for (int i = 0; i < (int)d.presets.size(); ++i) drawer.preset.addItem(d.presets[(size_t)i].name, i + 1);
        drawer.mode.setVisible(d.modeLabel != nullptr);
        if (d.modeLabel != nullptr) {
            drawer.modeName = d.modeLabel;
            for (int i = 0; i < (int)d.modes.size(); ++i) drawer.mode.addItem(d.modes[(size_t)i], i + 1);
            modeA = std::make_unique<CA>(p.params, "mode" + String(e), drawer.mode);
        }
        // slot 0 is the wide slider, slots 1 and 2 are knobs, the last knob is Blend
        Slider* slot[NK] = { &drawer.main, &drawer.knob[0], &drawer.knob[1], &drawer.knob[2] };
        for (int k = 0; k < NK; ++k) {
            const bool used = k == 3 || d.knob[k] != nullptr;
            slot[k]->setVisible(used);
            if (! used) continue;
            const String label = k == 3 ? "Blend" : d.knob[k];
            if (k == 0) drawer.mainName = label; else drawer.knobName[k - 1] = label;
            knobA[k] = std::make_unique<SA>(p.params, "k" + String(e) + "_" + String(k), *slot[k]);
            slot[k]->textFromValueFunction = [e, k](double v) { return knobText(e, k, v); };
            slot[k]->valueFromTextFunction = nullptr;
            slot[k]->setDoubleClickReturnValue(true, d.presets[0].k[k]);
            slot[k]->updateText();
        }
        for (auto* s : slot) s->setTextBoxIsEditable(false);
        drawer.repaint();
    }
    void refreshDrawerPreset() { // shows which preset matches the current settings, or "Custom"
        if (cur < 0 || cur == VOLUME) return;
        const auto& d = fxDef(cur);
        int match = 0;
        for (int i = 0; i < (int)d.presets.size() && match == 0; ++i) {
            const auto& pr2 = d.presets[(size_t)i];
            bool same = d.modeLabel == nullptr || (int)p.val("mode" + String(cur)) == pr2.mode;
            for (int k = 0; k < NK; ++k) if (k == 3 || d.knob[k] != nullptr)
                same = same && std::abs(p.val("k" + String(cur) + "_" + String(k)) - pr2.k[k]) < .002f;
            if (same) match = i + 1;
        }
        if (! drawer.preset.isPopupActive() && drawer.preset.getSelectedId() != match) drawer.preset.setSelectedId(match, dontSendNotification);
    }
    void select(int e) {
        cur = e; powA.reset(); amtA.reset(); keepA.reset();
        keepPitch.setVisible(e >= 0 && canKeepPitch(e));
        if (keepPitch.isVisible()) keepA = std::make_unique<BA>(p.params, "keep" + String(e), keepPitch);
        for (auto* c : std::initializer_list<Component*>{ &power, &amount, &up, &down, &len, &prev, &next, &addLoop, &delLoop }) c->setEnabled(e >= 0);
        tweak.setEnabled(e >= 0 && e != VOLUME);
        if (e < 0 || e == VOLUME) drawerWanted = false;
        setupDrawer(e);
        if (e >= 0) {
            powA = std::make_unique<BA>(p.params, "on" + String(e), power);
            amtA = std::make_unique<SA>(p.params, "amt" + String(e), amount);
            percent(amount);
        }
        syncTop(); show(0); resized();
    }
    void resized() override {
        presets.setBounds(420, 46, 190, 30); presetName.setBounds(616, 46, 140, 30);
        save.setBounds(762, 46, 66, 30); exportTo.setBounds(832, 46, 72, 30); more.setBounds(908, 46, 72, 30);
        add.setBounds(20, 92, 100, 30); up.setBounds(124, 92, 32, 30); down.setBounds(158, 92, 32, 30);
        int y = 130, number = 0;
        for (int e : p.order) {
            rows[e].setVisible(p.loaded[e]);
            if (p.loaded[e]) { rows[e].setButtonText(String(++number) + ". " + names[e]); rows[e].setBounds(20, y, 170, 21); y += 22; }
        }
        power.setBounds(210, 90, 90, 32); amount.setBounds(370, 90, keepPitch.isVisible() ? 216 : 330, 32); tweak.setBounds(714, 90, 150, 32); options.setBounds(872, 90, 108, 32);
        prev.setBounds(210, 134, 30, 28); next.setBounds(330, 134, 30, 28); addLoop.setBounds(366, 134, 30, 28); delLoop.setBounds(398, 134, 30, 28);
        len.setBounds(440, 134, 112, 28);
        pickPrev.setBounds(568, 134, 30, 28); pickNext.setBounds(818, 134, 30, 28); keepPitch.setBounds(594, 90, 112, 32);
        undoButton.setBounds(906, 134, 34, 28); trash.setBounds(946, 134, 34, 28);
        scale.setBounds(260, 612, 122, 28); mix.setBounds(430, 612, 286, 28); out.setBounds(800, 612, 176, 28);
    }
    void paint(Graphics& g) override {
        g.setGradientFill(ColourGradient(Colour(0xffffe0ec), 500, 0, pink, 500, 660, false)); g.fillAll();
        const auto art = ImageCache::getFromMemory(BinaryData::character_png, BinaryData::character_pngSize);
        const auto art2 = ImageCache::getFromMemory(BinaryData::character2_png, BinaryData::character2_pngSize);
        g.drawImageWithin(art2, 190, 90, 450, 570, RectanglePlacement::centred);
        g.drawImageWithin(art, 640, 72, 340, 588, RectanglePlacement::centred);
        const float kick = std::exp(-3.f * p.beat) * energy;
        if (energy > .01f) { // gentle beat glow
            g.setGradientFill(ColourGradient(Colours::white.withAlpha(.1f * kick), 500, 330, Colours::white.withAlpha(0.f), 500, -80, true));
            g.fillAll();
        }
        for (int k = 0; k < 24; ++k) { // slowly drifting, swaying petals
            const float x = std::fmod(k * 137.f + tick * (.06f + (k % 3) * .03f), 1000.f) + 8.f * std::sin(tick * .015f + k),
                        y = std::fmod(k * 89.f + tick * (.12f + (k % 5) * .03f), 660.f);
            g.setColour(cream.withAlpha(.5f)); g.fillEllipse(x, y, 9 + kick * 2, 6 + kick * 1.5f);
        }
        g.setFont(Font(34.f, Font::bold | Font::italic));
        for (int k = 3; k > 0; --k) { g.setColour(Colours::white.withAlpha(.3f)); g.drawText("the sound manipulator", 24 + k, 18 + k, 400, 50, Justification::centredLeft); g.drawText("the sound manipulator", 24 - k, 18 - k, 400, 50, Justification::centredLeft); }
        g.setColour(ink); g.drawText("the sound manipulator", 24, 18, 400, 50, Justification::centredLeft);
        g.setFont(13.f);
        const bool fresh = tick < messageUntil;
        g.setColour(ink.withAlpha(fresh ? jmin(1.f, (messageUntil - tick) / 30.f) : .65f));
        g.drawText(fresh ? message : String(cur >= 0 ? hints[cur] : "Add an effect to begin"), 420, 12, 558, 26, Justification::centredRight);
        for (auto r : { Rectangle<float>(306, 90, keepPitch.isVisible() ? 284.f : 400.f, 32), Rectangle<float>(204, 610, 182, 32),
                        Rectangle<float>(392, 610, 330, 32), Rectangle<float>(742, 610, 240, 32) }) softPanel(g, r, shade, 15);
        g.setColour(cream); g.setFont(14.f);
        g.drawText("Amount", 316, 90, 60, 32, Justification::centredLeft);
        g.drawText("Snap", 216, 612, 45, 28, Justification::centredLeft);
        g.drawText("Mix", 402, 612, 30, 28, Justification::centredLeft); g.drawText("Output", 752, 612, 52, 28, Justification::centredLeft);
        softPanel(g, { 14, 84, 182, 560 }, shade, 14);
        if (cur >= 0) {
            softPanel(g, { 242, 134, 86, 28 }, shade, 14);
            g.setColour(cream); g.drawText("Loop " + String(page + 1) + " / " + String(p.pages[cur].load()), 242, 134, 86, 28, Justification::centred);
            const auto pick = pickName();
            if (pick.isNotEmpty()) {
                softPanel(g, { 601, 134, 214, 28 }, shade, 14);
                g.setColour(cream.withAlpha(1.f - .7f * fadeIn)); g.drawText(pick, 606, 134, 204, 28, Justification::centred);
            }
        }
        glow(g, grid, cream, 14); softPanel(g, grid, shade, 14);
        const float w = grid.getWidth() / 16, mid = grid.getCentreY(), unit = grid.getHeight() / 26;
        for (int n = -12; n <= 12; ++n) { g.setColour(cream.withAlpha(n == 0 ? .45f : n % 12 == 0 ? .16f : .045f)); g.fillRect(grid.getX() + 4, mid - n * unit, grid.getWidth() - 8, 1.f); }
        if (cur < 0) return;
        const bool on = p.val("on" + String(cur)) > .5f;
        const float head = p.playFine[cur] - page * 16.f; // 0..16 when this loop is playing
        {
            Graphics::ScopedSaveState clip(g);
            g.reduceClipRegion(grid.toNearestInt());
            for (int s = 0; s < 16; ++s) {
                const float x = grid.getX() + s * w + 5, bw = w - 10, goo = wob[s];
                const float tip = mid - height[s] * unit, d = height[s] >= 0 ? -1.f : 1.f;
                const float sway = std::sin(tick * .22f + s) * goo * 2;
                Path slime;
                slime.startNewSubPath(x - 3, mid);
                slime.quadraticTo(x + 3 + sway, (mid + tip) * .5f, x, tip);
                for (int i = 1; i <= 8; ++i) {
                    const float u = i / 8.f;
                    slime.lineTo(x + bw * u, tip + d * std::sin(MathConstants<float>::pi * u) * (5 + goo * 1.5f) + std::sin(u * 6 + tick * .22f + s) * goo * 1.8f);
                }
                slime.quadraticTo(x + bw - 3 + sway, (mid + tip) * .5f, x + bw + 3, mid);
                slime.quadraticTo(x + bw * .5f, mid - d * 7, x - 3, mid);
                const bool hit = p.playing && head >= s && head < s + 1;
                const Colour col = !on ? Colours::grey : hit ? cream : pink;
                g.setColour(col.withAlpha(.25f)); g.strokePath(slime, PathStrokeType(7, PathStrokeType::curved));
                g.setGradientFill(ColourGradient(col.brighter(.3f), x, tip, col.darker(.25f), x, mid + 1, false)); g.fillPath(slime);
                if (std::abs(height[s]) > .5f) { // drip and shine
                    const float rad = 3 + goo, dy = tip + d * (13 + goo * (3 + 2 * std::sin(tick * .14f + s)));
                    g.setColour(col); g.fillEllipse(x + bw * .5f + sway - rad, dy - rad, rad * 2, rad * 2);
                    g.setColour(Colours::white.withAlpha(.55f)); g.fillEllipse(x + 5 + sway * .5f, tip - d * 6 - 5, 5, 10);
                }
            }
            if (p.playing && head >= 0 && head < 16) { // gliding playhead with a fading trail
                const float hx = grid.getX() + head * w;
                g.setGradientFill(ColourGradient(cream.withAlpha(0.f), hx - 80, 0, cream.withAlpha(.14f), hx, 0, false));
                g.fillRect(hx - 80, grid.getY(), 80.f, grid.getHeight());
                g.beginTransparencyLayer(.4f);
                glow(g, { hx - 1.5f, grid.getY(), 3, grid.getHeight() }, cream, 2);
                g.setColour(Colours::white); g.fillRect(hx - 1.5f, grid.getY(), 3.f, grid.getHeight());
                const int under = jlimit(0, 15, (int)head);
                g.fillEllipse(hx - 7, mid - height[under] * unit - 7, 14, 14);
                g.endTransparencyLayer();
            }
                }
        if (fadeIn > .01f) { g.setColour(cream.withAlpha(.12f * fadeIn)); g.fillRoundedRectangle(grid, 14); }
        g.setColour(cream); g.setFont(13.f);
        for (int s = 0; s < 16; ++s) {
            const int v = Ecchifier::snap(p.steps[cur][page][s], (int)p.val("scale"));
            g.drawText((v > 0 ? "+" : "") + String(v), (int)(grid.getX() + s * w), (int)grid.getBottom() - 20, (int)w, 18, Justification::centred);
        }
    }
    void mouseDown(const MouseEvent& e) override { drawing = cur >= 0 && grid.contains(e.position); if (drawing) drawerWanted = false; draw(e); }
    void mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w) override { if (e.eventComponent == this && grid.contains(e.position) && w.deltaY != 0) show(page + (w.deltaY < 0 ? 1 : -1)); }
    void mouseDrag(const MouseEvent& e) override { draw(e); }
private:
    using SA = AudioProcessorValueTreeState::SliderAttachment;
    using CA = AudioProcessorValueTreeState::ComboBoxAttachment;
    using BA = AudioProcessorValueTreeState::ButtonAttachment;
    void draw(const MouseEvent& e) {
        if (! drawing || cur < 0) return;
        const int s = jlimit(0, 15, (int)((e.position.x - grid.getX()) / grid.getWidth() * 16));
        const int n = e.mods.isRightButtonDown() ? 0 : roundToInt((grid.getCentreY() - e.position.y) / (grid.getHeight() / 26));
        p.steps[cur][page][s] = Ecchifier::snap(n, (int)p.val("scale"));
        repaint();
    }
    void timerCallback() override {
        for (int e = 0; e < NFX; ++e) rows[e].setToggleState(e == cur, dontSendNotification);
        tweak.setToggleState(drawerWanted, dontSendNotification);
        const bool hasPick = pickName().isNotEmpty();
        pickPrev.setVisible(hasPick); pickNext.setVisible(hasPick);
        trash.setEnabled(cur >= 0);
        if (tick % 15 == 0 && ! ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()) remember();
        ++tick; energy += ((p.playing ? 1.f : 0.f) - energy) * .08f; fadeIn *= .9f;
        open += ((drawerWanted ? 1.f : 0.f) - open) * .2f;
        drawer.setVisible(open > .02f);
        if (drawer.isVisible()) {
            drawer.setBounds(210, 170, 770, jmax(1, roundToInt(Drawer::fullHeight * jmin(1.f, open * 1.02f))));
            drawer.setAlpha(jmin(1.f, open * 1.3f));
            refreshDrawerPreset();
        }
        if (cur >= 0) {
            const float head = p.playFine[cur] - page * 16.f;
            const int now = p.playing && head >= 0 && head < 16 ? (int)head : -1;
            for (int s = 0; s < 16; ++s) { // springs make the bars bounce
                const float target = (float)Ecchifier::snap(p.steps[cur][page][s], (int)p.val("scale"));
                if (target != last[s]) { wob[s] = 1; if (s > 0) wob[s - 1] = jmax(wob[s - 1], .4f); if (s < 15) wob[s + 1] = jmax(wob[s + 1], .4f); last[s] = target; }
                if (s == now && now != lastStep) { wob[s] = 1; speed[s] += target >= 0 ? .5f : -.5f; }
                speed[s] = (speed[s] + (target - height[s]) * .12f) * .72f;
                height[s] += speed[s];
                wob[s] *= .91f;
            }
            lastStep = now;
        }
        animate(*this);
        repaint();
    }
    float energy = 0, fadeIn = 0, open = 0;
    float height[16] {}, speed[16] {}, wob[16] {}, last[16] {}; int lastStep = -1;
    SoftLook look; Ecchifier& p; int cur = -1, page = 0, tick = 0, messageUntil = 0; bool drawing = false, drawerWanted = false;
    Rectangle<float> grid { 210, 172, 770, 423 };
    TextButton up, down, keepPitch, rows[NFX], add, options, tweak, power, prev, next, addLoop, delLoop, pickPrev, pickNext, save, exportTo, more, undoButton, trash;
    MemoryBlock lastState; std::vector<MemoryBlock> history;
    Slider amount, mix, out; ComboBox len, scale, presets; TextEditor presetName; Drawer drawer;
    std::unique_ptr<SA> amtA, mixA, outA, knobA[NK];
    std::unique_ptr<BA> powA, keepA;
    std::unique_ptr<CA> scaleA, modeA;
    String message; Array<File> files; std::unique_ptr<FileChooser> chooser;
};
AudioProcessorEditor* Ecchifier::createEditor() { return new Editor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Ecchifier(); }

