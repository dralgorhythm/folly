#include "app/Binding.h"

#include <type_traits>

#include "app/CostBridge.h"
#include "app/Fmt.h"
#include "app/FxParams.h"
#include "app/KnobTravel.h"
#include "app/MidiMap.h"
#include "app/Mover.h"
#include "app/StepNote.h"
#include "app/Toasts.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

// The field bindings: the knobs that turn one number of the project, a lane or a step between two limits (Binding.h). Each row says the label, where the
// number is, its limits and how it is shown; the clamp-edit, the cell and the knob's place are written once, below the table. What a row cannot say
// (a sample folder, a pattern change, a preset's name) is a bespoke B binding in the mode controller that has it.
namespace app {

static const char* const kPrio[4] = {"LOW", "MID", "HIGH", "KEEP"};
static const char* const kRecChannels[3] = {"L+R", "LEFT", "RIGHT"};

// Does the Fld tag `f` agree with the field type `T` the row points at (size + signedness)? Bool and U8 are both one unsigned byte: the Bool
// vs U8 distinction is the row's to make (a turn right is "on"), so only the storage is checked here.
template <class T>
constexpr bool fldMatches(Fld f) {
    using U = std::remove_cv_t<std::remove_reference_t<T>>;
    switch (f) {
        case Fld::U16:  return sizeof(U) == 2 && !std::is_signed<U>::value;
        case Fld::I16:  return sizeof(U) == 2 && std::is_signed<U>::value;
        case Fld::I8:   return sizeof(U) == 1 && std::is_signed<U>::value;
        case Fld::U8:
        case Fld::Bool: return sizeof(U) == 1 && !std::is_signed<U>::value;
    }
    return false;
}

// REF(fld, expr): the Fld tag and a function returning &expr, with a compile-time guard that the tag matches the field's real type. The tag
// can no longer silently drift from the field (change a field's width or signedness and the build fails here, rather than load/store reading
// or writing the wrong bytes and corrupting the neighbour on a packed Step).
#define REF(fld, expr)                                                                      \
    Fld::fld, [](const BindCtx& x) -> void* {                                               \
        static_assert(fldMatches<decltype(expr)>(Fld::fld),                                 \
                      "Fld::" #fld " does not match the type of " #expr " (size/signedness)"); \
        (void)x;                                                                            \
        return &(expr);                                                                     \
    }

// ---- the rows' own words, for a value a number does not say
// what a knob that shows position v shows: the step's own note where it is on that position (it may have something above it), or the one a turn would write
static LaneNote noteAt(const BindCtx& x, int v) { return v == x.ex.note && lens::written(stepMarks(x.st)) ? ownNote(x.g, x.lane, x.st) : knobNote(x.pj, x.g, x.lane, v); }
static void showNote(const BindCtx& x, int v, Cell& c) { noteWords(x.pj, x.g, x.lane, noteAt(x, v), v, c); }
static void showGate(const BindCtx&, int v, Cell& c) { c.value.fixed(gateLen(v) / (double)kGatePerStep, gateLen(v) < kGateWhole ? 2 : 0); }
static void showArpMode(const BindCtx&, int v, Cell& c) { c.value.add(kArpModes[v]); }
static void showArpRate(const BindCtx&, int v, Cell& c) { c.value.ch('x').num(kArpRates[v]); }
static bool groundsChord(const BindCtx& x) { return x.ex.chord && Harmony::followOf(x.ln, x.pj.sounds[x.lane].role) == Follow::Chord; }   // a CHORD lane plays the Ground's, voiced on HARMONY
static void showChord(const BindCtx& x, int v, Cell& c) {
    Str<16> name;
    stepChordName(x.pj, x.g, x.lane, noteAt(x, x.ex.note), v, name);
    c.value.add(groundsChord(x) ? "ON" : name.c_str());
}
static void showVoicing(const BindCtx&, int v, Cell& c) { c.value.add(v ? "OPEN" : "CLOSE"); }
static void showStrum(const BindCtx&, int v, Cell& c) { c.value.num(v).add(" ms"); }
static void showKey(const BindCtx& x, int v, Cell& c) { c.value.add(spelt(v, v, x.pj.scale)); }
static void showScale(const BindCtx&, int v, Cell& c) { c.value.add(kScales[v].name); }
static void showMidiCh(const BindCtx&, int v, Cell& c) { if (v) c.value.add("CH ").num(v); else c.value.add("OFF"); }
static void showSendsTo(const BindCtx& x, int v, Cell& c) {   // left as it hears, it says which that is: a tune leaves the drums' channel
    if (!v) c.value.add("SAME, ");
    showMidiCh(x, v ? v : channelOut(x.pj, x.midiLane), c);
}
static void showAsNote(const BindCtx& x, int v, Cell& c) {
    if (!v) { c.value.add("AS PLAYED"); return; }
    c.value.num(v - 1).ch(' ');
    const Role role = (Role)x.pj.sounds[x.midiLane].role;
    const char* const drum = role >= Role::Kick && role <= Role::Tom ? drumName(v - 1) : nullptr;
    if (drum) c.value.add(drum); else noteName(c.value, v - 1, x.pj);
}
static void showPlays(const BindCtx&, int v, Cell& c) { static const char* const k[] = {"HERE + OUT", "OUT ONLY", "HERE ONLY"}; c.value.add(k[v]); }
static void showPatch(const BindCtx&, int v, Cell& c) { if (v) c.value.num(v); else c.value.add("LEAVE"); }
static void showMidiNote(const BindCtx& x, int v, Cell& c) {
    // what the note is for: on a shared channel the lane's own note; alone, a sampler lane's untransposed note; a synth lane
    // alone on its channel plays every note, so it has none
    const Sound& m = x.pj.sounds[x.midiLane];
    const bool shared = m.midiCh && lanesOnChannel(x.pj, m.midiCh) > 1, smp = m.engine == core::unit::Sampler;
    // (a synth lane alone keeps its note for when it shares the channel)
    c.label.add(smp && !shared ? "BASE NOTE" : "TRIG NOTE");
    c.value.num(v).ch(' ');
    noteName(c.value, v, x.pj);
}
static void showPan(const BindCtx&, int v, Cell& c) {   // COLOUR PAN, -1000..1000: L, the middle, R in percent
    if (v == 0) c.value.add("CENTRE");
    else c.value.ch(v < 0 ? 'L' : 'R').num((v < 0 ? -v : v) / 10);
}
static void showSend(const BindCtx& x, int slot, int v, Cell& c) {   // a sound's COLOUR send, 0..1000, named as everywhere by what its slot holds
    c.label.add(sendName(x.pj, slot)).ch(' ').num(x.arg + 1);
    c.col = kPartHex[x.arg];
    c.value.num(v / 10).ch('%');
}
static void showSendA(const BindCtx& x, int v, Cell& c) { showSend(x, 0, v, c); }
static void showSendB(const BindCtx& x, int v, Cell& c) { showSend(x, 1, v, c); }
static void showPump(const BindCtx&, int v, Cell& c) { c.value.num(v / 10).ch('%'); }
static void idlePump(const BindCtx& x, int, Cell& c) { c.idle = x.arg == x.pj.fx.comp[kFxDuckSource]; }   // the lane that pumps never pumps itself
static void showFilter(const BindCtx&, int v, Cell& c) { c.value.sgn(v / 10).ch('%'); }   // COLOUR FILTER, -1000..1000, as its own page says it
static void showLevel(const BindCtx&, int v, Cell& c) {   // COLOUR LEVEL, 0.1 dB; its floor is off
    if (v <= -600) c.value.add("OFF");
    else c.value.fixed(v / 10.0, 1).add(" dB");
}
static void showFreq(const BindCtx&, int v, Cell& c) { formatReal(c.value, FxUnit::Hz, v); }
static void showLowCut(const BindCtx&, int v, Cell& c) { if (v <= 20) c.value.add("OFF"); else formatReal(c.value, FxUnit::Hz, v); }   // count-ok: the foot of the knob
static void showPrio(const BindCtx&, int v, Cell& c) { c.value.add(kPrio[v]); }
static void showRecGain(const BindCtx&, int v, Cell& c) { c.value.add("+").fixed(v * 1.5, 1).add(" dB"); }
static void showRecCapture(const BindCtx&, int v, Cell& c) { c.value.add(v ? "AUTO" : "MANUAL"); }
static void showRecThreshold(const BindCtx&, int v, Cell& c) { c.value.num(v).add(" dB"); }
static void showRecChannel(const BindCtx&, int v, Cell& c) { c.value.add(kRecChannels[v]); }
static void showRecMonitor(const BindCtx&, int v, Cell& c) { c.value.num(v * 100 / 127).ch('%'); }
const char* energyName(int level) {
    static const char* const kLevels[] = {"BREAK", "GROUND", "LIFT", "PEAK"};
    return kLevels[level];
}
static void showEnergy(const BindCtx&, int v, Cell& c) { c.value.add(energyName(v)); }
static void showTempRelease(const BindCtx&, int v, Cell& c) { c.value.add(v == TEMP_GLIDE ? "GLIDE" : "PUNCH"); }
static void showTempLand(const BindCtx&, int v, Cell& c) { c.value.add(v == TEMP_LAND_BAR ? "BAR" : v == TEMP_LAND_BEAT ? "BEAT" : "16TH"); }
static void showStack(const BindCtx&, int v, Cell& c) { static const char* const k[] = {"TRIAD", "SEVENTH", "NINTH", "NINTH b9"}; c.value.add(k[v]); }
static void showSpread(const BindCtx&, int v, Cell& c) { static const char* const k[] = {"CLOSE", "OPEN", "WIDE"}; c.value.add(k[v]); }
static void showRate(const BindCtx&, int v, Cell& c) { c.value.num(v).add(v == 1 ? " BAR" : " BARS"); }
static void showLength(const BindCtx&, int v, Cell& c) { c.value.num(v).add(v == 1 ? " CHORD" : " CHORDS"); }
static void showRecStop(const BindCtx&, int v, Cell& c) { if (v == 0) c.value.add("OFF"); else c.value.fixed(kRecStops[v], 1).add(" s"); }
static void showRecBars(const BindCtx&, int v, Cell& c) { if (v == 0) c.value.add("FREE"); else c.value.num(kRecBars[v]); }

// ---- what a cell says besides its value
static void dimWithoutArp(const BindCtx& x, int, Cell& c) { c.dis = x.ln.arp.mode == 0; if (c.dis) c.why = Toast::NeedsArpMode; }
constexpr Toast kLedChord = Toast::BarsChordSets;
static void dimWithoutChord(const BindCtx& x, int, Cell& c) { c.dis = !x.ex.chord || groundsChord(x); if (c.dis) c.why = x.ex.chord ? kLedChord : Toast::NeedsChord; }
static void dimMidiNote(const BindCtx& x, int, Cell& c) { c.dis = !x.pj.sounds[x.midiLane].midiCh; if (c.dis) c.why = Toast::NeedsMidiChannel; }
static void dimHereOnly(const BindCtx& x, int, Cell& c) { c.dis = x.pj.sounds[x.midiLane].out.plays == PLAYS_HERE; if (c.dis) c.why = Toast::LaneStaysHere; }
static void dimOut(const BindCtx& x, int v, Cell& c) {
    dimHereOnly(x, v, c);
    if (!c.dis && !channelOut(x.pj, x.midiLane)) { c.dis = true; c.why = Toast::NeedsMidiChannel; }
}
// A lane that is the same left and right has nothing for WIDTH: its engine is one channel (engines::kMono; a sample is too), it sits in the middle, and no effect on it moves the sides apart
static void dimOneSided(const BindCtx& x, int, Cell& c) {
    const Sound& s = x.pj.sounds[x.arg];
    const engines::EngineDesc* const d = engines::find(s.engine);
    bool two = (d && !(d->flags & engines::kMono)) || s.colour[engines::colour::PAN] || moved(s.movers, cap::kMovers, MTGT_PAN);
    for (const auto& r : s.slots.rec) two = two || !fx::lane::keepsMono(r.effect);
    if (!two) { c.dis = true; c.why = Toast::NeedsTwoSides; }
}
static void warnVoices(const BindCtx& x, int, Cell& c) { c.warn = voiceTotal(x.pj) > kVoiceBudget; }
static void dimLineIn(const BindCtx& x, int, Cell& c) { c.dis = x.rec.source != 0; if (c.dis) c.why = Toast::LineInOnly; }
static void dimRate(const BindCtx& x, int, Cell& c) { c.dis = x.g.prog.advance == ADV_WORLD; if (c.dis) c.why = Toast::WorldMovesChords; }
static void dimInBars(const BindCtx& x, int, Cell& c) { c.dis = x.rec.need != 0; if (c.dis) c.why = Toast::BarsDoIt; }
static void idleThreshold(const BindCtx& x, int v, Cell& c) { c.idle = !x.rec.autoCapture && x.rec.stop == 0; dimInBars(x, v, c); }
static void idleBars(const BindCtx& x, int v, Cell& c) { c.idle = v && !x.rec.need; }   // (stopped)

// TEMPO and SWING on a Ground with its own: the label names the Ground ("TEMPO G3"), so the player sees whose value the knob turns.
static void ownPace(const BindCtx& x, int, Cell& c) {
    if (x.g.bpm != kFollowBpm || x.g.swing != kFollowSwing) c.label.add(" G").num((int)(&x.g - x.pj.grounds) + 1);
}

static int hiRotate(const BindCtx& x) { return x.ln.len - 1; }
static int hiVoices(const BindCtx& x) { return lim::voicesMax(x.pj.sounds[x.arg].engine == core::unit::Sampler); }

// {id, label, type, ref, lo, hi, flags, barDen, barLo, mul, hiFn, show, after}
static constexpr BindDesc kBindDescs[] = {
    // PLAY, PROJECT: the project's tempo and swing
    {BD::Tempo, "TEMPO", REF(U16, bpmHome(x.pj, x.g)), lim::kBpm.lo, lim::kBpm.hi, BF_FINE | BF_PLACE, 0.0f, 0, 1, nullptr, nullptr, ownPace},
    {BD::Swing, "SWING", REF(U8, swingHome(x.pj, x.g)), lim::kSwing.lo, lim::kSwing.hi, BF_FINE | BF_PLACE | BF_PCT, 0.0f, 0, 1, nullptr, nullptr, ownPace},
    // STEP: the lane's rotation and the cursor's step
    {BD::Rotate, "ROTATE", REF(U8, x.ln.euR), 0, kMaxSteps - 1, BF_WRAP | BF_PLACE, 0.0f, 0, 1, hiRotate},
    {BD::Note, nullptr, REF(I8, x.ex.note), lim::kNote.lo, lim::kNote.hi, BF_PLACE | BF_STEP_EDIT, 0.0f, 0, 1, nullptr, showNote},
    {BD::Pitch, "PITCH", REF(I8, x.ex.note), lim::kNote.lo, lim::kNote.hi, BF_PLACE | BF_SGN | BF_STEP_EDIT},
    {BD::Velocity, "VELOCITY", REF(U8, x.st.vel), lim::kVel.lo, lim::kVel.hi, BF_FINE | BF_STEP_EDIT, 127.0f},
    {BD::Gate, "GATE", REF(U8, x.st.gate), lim::kGate.lo, lim::kGate.hi, BF_FINE | BF_STEP_EDIT, (float)lim::kGate.hi, 0, 1, nullptr, showGate},
    {BD::Prob, "PROB", REF(U8, x.st.prob), lim::kProb.lo, lim::kProb.hi, BF_FINE | BF_STEP_EDIT | BF_PCT, 100.0f},
    // NOTES: the lane's arpeggio, a step's chord
    {BD::ArpMode, "ARP", REF(U8, x.ln.arp.mode), 0, kArpModeCount - 1, BF_PLACE, 0.0f, 0, 1, nullptr, showArpMode},
    {BD::ArpRate, "ARP RATE", REF(U8, x.ln.arp.rate), 0, kArpRateCount - 1, BF_PLACE, 0.0f, 0, 1, nullptr, showArpRate, dimWithoutArp},
    {BD::ArpOct, "ARP OCT", REF(U8, x.ln.arp.oct), lim::kArpOct.lo, lim::kArpOct.hi, BF_PLACE, 0.0f, 0, 1, nullptr, nullptr, dimWithoutArp},
    {BD::ArpGate, "ARP GATE", REF(U8, x.ln.arp.gate), lim::kArpGate.lo, lim::kArpGate.hi, BF_FINE | BF_PCT, 100.0f, 0, 1, nullptr, nullptr, dimWithoutArp},
    {BD::Chord, "CHORD", REF(U8, x.ex.chord), 0, kChordCount - 1, BF_PLACE | BF_STEP_EDIT, 0.0f, 0, 1, nullptr, showChord},
    {BD::Inversion, "INVERSION", REF(U8, x.ex.inv), lim::kInv.lo, lim::kInv.hi, BF_PLACE | BF_STEP_EDIT, 0.0f, 0, 1, nullptr, nullptr, dimWithoutChord},
    {BD::Voicing, "VOICING", REF(Bool, x.ex.spread), 0, 1, BF_PLACE, 0.0f, 0, 1, nullptr, showVoicing, dimWithoutChord},
    {BD::Strum, "STRUM", REF(U8, x.ex.strum), lim::kStrum.lo, lim::kStrum.hi, 0, 120.0f, 0, 4, nullptr, showStrum},
    // PROJECT: the key and scale, a lane's MIDI
    {BD::Key, "KEY", REF(U8, x.pj.key), lim::kKey.lo, lim::kKey.hi, BF_WRAP | BF_PLACE, 0.0f, 0, 1, nullptr, showKey},
    {BD::Scale, "SCALE", REF(U8, x.pj.scale), 0, kScaleCount - 1, BF_PLACE, 0.0f, 0, 1, nullptr, showScale},
    {BD::MidiCh, "HEARS", REF(U8, x.pj.sounds[x.midiLane].midiCh), lim::kMidiCh.lo, lim::kMidiCh.hi, BF_PLACE, 0.0f, 0, 1, nullptr, showMidiCh},
    {BD::MidiNote, nullptr, REF(U8, x.pj.sounds[x.midiLane].midiNote), lim::kMidiNote.lo, lim::kMidiNote.hi, BF_FINE | BF_PLACE, 0.0f, 0, 1, nullptr, showMidiNote, dimMidiNote},
    // MIXER: the selected sound's (arg)
    {BD::PartPrio, "PRIO ", REF(U8, x.pj.sounds[x.arg].priority), lim::kPrio.lo, lim::kPrio.hi, BF_PLACE | BF_PART | BF_STOPS, 3.0f, 0, 1, nullptr, showPrio},
    {BD::PartLevel, "LEVEL ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::LEVEL]), -600, 60, BF_FINE | BF_PART, 660.0f, -600, 5, nullptr, showLevel},
    {BD::Master, "MAIN", REF(U8, x.pj.master), lim::kLevel.lo, lim::kLevel.hi, BF_FINE, 127.0f},
    {BD::PartVoices, "VOICES ", REF(U8, x.pj.sounds[x.arg].voices), 1, 8, BF_PLACE | BF_PART, 0.0f, 0, 1, hiVoices, nullptr, warnVoices},
    // REC: the take's settings
    {BD::RecGain, "GAIN", REF(U8, x.rec.gain), 0, 15, BF_RELISTEN, 15.0f, 0, 1, nullptr, showRecGain, dimLineIn},
    {BD::RecCapture, "CAPTURE", REF(Bool, x.rec.autoCapture), 0, 1, 0, 0.0f, 0, 1, nullptr, showRecCapture, dimInBars},
    {BD::RecThreshold, "THRESHOLD", REF(I8, x.rec.thresholdDb), -60, -6, 0, 54.0f, -60, 1, nullptr, showRecThreshold, idleThreshold},
    {BD::RecChannel, "INPUT", REF(U8, x.rec.channel), 0, 2, 0, 0.0f, 0, 1, nullptr, showRecChannel},
    {BD::RecMonitor, "MONITOR", REF(U8, x.rec.monitor), 0, 127, BF_FINE | BF_RELISTEN, 127.0f, 0, 1, nullptr, showRecMonitor, dimLineIn},
    {BD::RecStop, "AUTO STOP", REF(U8, x.rec.stop), 0, kRecStopChoices - 1, 0, 0.0f, 0, 1, nullptr, showRecStop, dimInBars},
    {BD::RecBars, "BARS", REF(U8, x.rec.bars), 0, kRecBarChoices - 1, 0, 0.0f, 0, 1, nullptr, showRecBars, idleBars},
    // HOME (design §5, L21): the Ground's Energy rest level, what FILL lifts from and SHIFT + FILL drains from. Placed by the panel map (U01)
    {BD::Energy, "ENERGY", REF(U8, x.g.rest), EN_BREAK, EN_PEAK, BF_PLACE, 0.0f, 0, 1, nullptr, showEnergy},
    // INFO, PROJECT: what TEMP's release does and where it lands (design L12)
    {BD::TempRelease, "TEMP RELEASE", REF(U8, x.pj.tempRelease), 0, kTempReleases - 1, BF_PLACE, 0.0f, 0, 1, nullptr, showTempRelease},
    {BD::TempLand, "TEMP LAND", REF(U8, x.pj.tempLand), 0, kTempLands - 1, BF_PLACE, 0.0f, 0, 1, nullptr, showTempLand},
    // MIX's top row (design 5): the selected lane's COLOUR pan and its two sends (send A feeds slot A: COLOUR's DELAY column; B: REVERB, app::sendOf)
    {BD::LanePan, "PAN ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::PAN]), -1000, 1000, BF_FINE | BF_PART, 2000.0f, -1000, 20, nullptr, showPan},
    {BD::SendA, nullptr, REF(I16, x.pj.sounds[x.arg].colour[engines::colour::DELAY]), 0, 1000, BF_FINE | BF_PART, 1000.0f, 0, 10, nullptr, showSendA},
    {BD::SendB, nullptr, REF(I16, x.pj.sounds[x.arg].colour[engines::colour::REVERB]), 0, 1000, BF_FINE | BF_PART, 1000.0f, 0, 10, nullptr, showSendB},
    // INFO, HARMONY (H04a, design 14.5): every chord lane's chord, then the Ground's progression
    {BD::ProgStack, "STACK", REF(U8, x.g.prog.stack), lim::kStack.lo, lim::kStack.hi, BF_PLACE, 0.0f, 0, 1, nullptr, showStack},
    {BD::ProgSpread, "SPREAD", REF(U8, x.g.prog.spread), lim::kSpread.lo, lim::kSpread.hi, BF_PLACE, 0.0f, 0, 1, nullptr, showSpread},
    {BD::ProgRate, "RATE", REF(U8, x.g.prog.rate), lim::kChordRate.lo, lim::kChordRate.hi, BF_PLACE, 0.0f, 0, 1, nullptr, showRate, dimRate},
    {BD::ProgLength, "LENGTH", REF(U8, x.g.prog.length), 1, cap::kPhraseChords, BF_PLACE, 0.0f, 0, 1, nullptr, showLength},
    {BD::ProgWander, "WANDER", REF(U8, x.g.prog.wander), lim::kWander.lo, lim::kWander.hi, BF_FINE | BF_PCT, 100.0f},
    // HOME: the selected lane's COLOUR filter, LEVEL's neighbour: left closes a low pass, right a high pass, the middle is open
    {BD::LaneFilter, "FILTER ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::FILTER]), -1000, 1000, BF_FINE | BF_PART, 2000.0f, -1000, 20, nullptr, showFilter},
    // MIX's PUMP page: how far the lane goes down at each hit of the lane that pumps (its COLOUR DUCK)
    {BD::LanePump, "PUMP ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::DUCK]), 0, 1000, BF_FINE | BF_PART, 1000.0f, 0, 10, nullptr, showPump, idlePump},
    // MIX and its EQ page: the lane's own tone and COMP (fx/lane/LaneStrip.h)
    {BD::LaneLow, "LOW ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::LOW]), -120, 120, BF_FINE | BF_PART, 240.0f, -120, 2, nullptr, showLevel},
    {BD::LaneMid, "MID ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::MID]), -120, 120, BF_FINE | BF_PART, 240.0f, -120, 2, nullptr, showLevel},
    {BD::LaneHigh, "HIGH ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::HIGH]), -120, 120, BF_FINE | BF_PART, 240.0f, -120, 2, nullptr, showLevel},
    {BD::LaneComp, "COMP ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::COMP]), 0, 1000, BF_FINE | BF_PART, 1000.0f, 0, 10, nullptr, showPump},
    {BD::LaneLowFreq, "LOW FREQ ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::LOW_FREQ]), 60, 790, BF_FINE | BF_PART | BF_RATIO, 1.0f, 0, 1, nullptr, showFreq},
    {BD::LaneHighFreq, "HIGH FREQ ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::HIGH_FREQ]), 1200, 8000, BF_FINE | BF_PART | BF_RATIO, 1.0f, 0, 1, nullptr, showFreq},
    {BD::LaneLowCut, "LOW CUT ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::LOW_CUT]), 20, 1000, BF_FINE | BF_PART | BF_RATIO, 1.0f, 0, 1, nullptr, showLowCut},
    {BD::LaneTilt, "TILT ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::TILT]), -60, 60, BF_FINE | BF_PART, 120.0f, -60, 1, nullptr, showLevel},
    {BD::LaneWidth, "WIDTH ", REF(I16, x.pj.sounds[x.arg].colour[engines::colour::WIDTH]), 0, 200, BF_FINE | BF_PART | BF_PCT, 200.0f, 0, 2, nullptr, nullptr, dimOneSided},
    // MIDI's LANES: where a lane's notes go (LaneOut)
    {BD::SendsTo, "SENDS TO", REF(U8, x.pj.sounds[x.midiLane].out.ch), lim::kMidiCh.lo, lim::kMidiCh.hi, BF_PLACE, 0.0f, 0, 1, nullptr, showSendsTo, dimHereOnly},
    {BD::AsNote, "AS NOTE", REF(U8, x.pj.sounds[x.midiLane].out.note), lim::kOutNote.lo, lim::kOutNote.hi, BF_FINE | BF_PLACE, 0.0f, 0, 1, nullptr, showAsNote, dimOut},
    {BD::Plays, "PLAYS", REF(U8, x.pj.sounds[x.midiLane].out.plays), 0, kLanePlays - 1, BF_PLACE, 0.0f, 0, 1, nullptr, showPlays},
    {BD::Patch, "PATCH", REF(U8, x.pj.sounds[x.midiLane].out.patch), lim::kPatch.lo, lim::kPatch.hi, BF_FINE | BF_PLACE, 0.0f, 0, 1, nullptr, showPatch, dimOut},
};

constexpr bool tableInOrder() {
    for (int i = 0; i < (int)BD::Count; ++i) if ((int)kBindDescs[i].id != i) return false;
    return true;
}
static_assert(sizeof(kBindDescs) / sizeof(kBindDescs[0]) == (size_t)BD::Count, "a row for each BD");
static_assert(tableInOrder(), "kBindDescs is in the order of BD");

const BindDesc& bindDesc(BD bd) { return kBindDescs[(int)bd]; }

int bindHi(const BindDesc& e, const BindCtx& x) { return e.hiFn ? e.hiFn(x) : e.hi; }

static int load(Fld t, const void* p) {
    switch (t) {
        case Fld::I8: return *(const int8_t*)p;
        case Fld::U16: return *(const uint16_t*)p;
        case Fld::I16: return *(const int16_t*)p;
        case Fld::Bool: return *(const uint8_t*)p ? 1 : 0;
        default: return *(const uint8_t*)p;
    }
}

static void store(Fld t, void* p, int v) {
    switch (t) {
        case Fld::I8: *(int8_t*)p = (int8_t)v; break;
        case Fld::U16: *(uint16_t*)p = (uint16_t)v; break;
        case Fld::I16: *(int16_t*)p = (int16_t)v; break;
        default: *(uint8_t*)p = (uint8_t)v; break;
    }
}

// A BF_RATIO row as the travel reads it, and where any row's value is on its bar
static core::ParamDef ratioOf(const BindDesc& e) { return {e.label, e.lo, e.hi, e.lo, core::Display::Hz, 0, nullptr}; }
static float barOf(const BindDesc& e, int v) { return e.flags & BF_RATIO ? travelOf(ratioOf(e), e.hi, v) : (float)(v - e.barLo) / e.barDen; }

void bindDescribe(const BindDesc& e, const BindCtx& x, Cell& c) {
    if (e.label) {
        c.label.add(e.label);
        if (e.flags & BF_PART) { c.label.num(x.arg + 1); c.col = kPartHex[x.arg]; }   // the lane's number: a lane owns its sound
    }
    const void* p = e.ref(x);
    if (!p) { c.value.add(GLYPH_ENDASH); c.dis = true; c.why = Toast::NothingToTurn; return; }   // (nothing to turn)
    const int v = load(e.type, p);
    if (e.show) e.show(x, v, c);
    else if (e.flags & BF_SGN) c.value.sgn(v);
    else c.value.num(v);
    if (e.flags & BF_PCT) c.value.ch('%');
    if (e.barDen > 0.0f) c.bar = barOf(e, v);
    if (e.after) e.after(x, v, c);
}

// the one step/clamp the field table and SoundMode's Param knob share (Binding.h): fine-vs-coarse, times the unit, clamped or wrapped into [lo, hi]
int stepClamp(int v, int d, int lo, int hi, uint16_t flags, int mul) {
    const int step = ((flags & BF_FINE) ? d : signOf(d)) * mul;
    return (flags & BF_WRAP) ? lo + mod(v + step - lo, hi - lo + 1) : clampi(v + step, lo, hi);
}

// the clamp-edit every field was written out as by hand
void bindApply(const BindDesc& e, const BindCtx& x, int d) {
    void* p = e.ref(x);
    if (!p) return;
    if (e.type == Fld::Bool) { store(e.type, p, d > 0 ? 1 : 0); return; }
    const int v = load(e.type, p);
    if (e.id == BD::Note && lensOf(x.pj, x.ln, x.lane) == Follow::InKey) {   // an IN KEY lane plays the scale: each click is its next note (OWN NOTES: the next semitone)
        store(e.type, p, nextInScale(x.pj, x.ln.root, v, signOf(d)));
        return;
    }
    if (e.id == BD::Chord) { store(e.type, p, nextStepChord(x.pj, x.g, x.lane, noteAt(x, x.ex.note), v, signOf(d))); return; }   // (each click is another sound here too)
    if (e.flags & BF_RATIO) { store(e.type, p, travelStep(ratioOf(e), e.hi, v, d)); return; }
    store(e.type, p, stepClamp(v, d, e.lo, bindHi(e, x), e.flags, e.mul));
}

// The bar alone, for Ui::knobPlace: the same value bindDescribe writes to c.bar, without formatting the rest of the cell.
float bindBar(const BindDesc& e, const BindCtx& x) {
    if (e.barDen <= 0.0f) return -1.0f;
    const void* p = e.ref(x);
    if (!p) return -1.0f;   // (nothing to turn: no bar, as bindDescribe leaves it)
    return barOf(e, load(e.type, p));
}

bool bindGap(const BindDesc& e, const BindCtx& x, float& g) {
    if (!(e.flags & BF_STOPS)) return false;
    const int hi = bindHi(e, x);
    g = hi > e.lo ? 1.0f / (float)(hi - e.lo) : 0.0f;
    return true;
}

bool bindPlace(const BindDesc& e, const BindCtx& x, int& value, int& lo, int& hi) {
    if (!(e.flags & BF_PLACE)) return false;
    const void* p = e.ref(x);
    if (!p) return false;
    value = load(e.type, p);
    lo = e.lo;
    hi = bindHi(e, x);
    return true;
}

}  // namespace app
