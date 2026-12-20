#include "app/modes/BrowseMode.h"

#include "app/Fmt.h"
#include "app/Panel.h"
#include "app/Roles.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"
#include "audio/Sounds.h"

namespace app {


// A synth lane's list: every engine's presets, filtered by ENGINE (0 ALL, then presetEngineAt) and ROLE (the category knob: 0 ALL, then the
// sound roles); a sampler lane's: its samples by folder.
int BrowseMode::catCount() const { return p_.isSamplerPart(p_.curSound()) ? (p_.samples().catCount > 0 ? p_.samples().catCount : 1) : 1 + soundRoleCount(); }

const char* BrowseMode::catName(int c) const {
    if (p_.isSamplerPart(p_.curSound())) return p_.samples().catCount > 0 ? p_.samples().cats[c] : "ALL";
    return c <= 0 ? "ALL" : roleDesc((uint8_t)soundRoleAt(c - 1)).name;
}

UnitId BrowseMode::engineFilter() const { return eng_ <= 0 ? core::kNoUnit : presetEngineAt(eng_ - 1); }

bool BrowseMode::listed(int id) const {
    const UnitId e = engineFilter();
    return (e == core::kNoUnit || presetEngine(id) == e) && (cat_ == 0 || presetRole(id) == (int)soundRoleAt(cat_ - 1));
}

int BrowseMode::count() const {
    int n = 0;
    if (p_.isSamplerPart(p_.curSound())) return p_.samples().catSize(cat_);
    for (int k = 0; k < presetCount(); ++k) n += listed(presetIdAt(k));
    return n;
}

int BrowseMode::item(int row) const {
    int n = 0;
    if (p_.isSamplerPart(p_.curSound())) {
        for (int i = 0; i < p_.samples().count; ++i)
            if (cat_ == 0 || p_.samples().items[i].cat == cat_) { if (n == row) return i; ++n; }
    } else {
        for (int k = 0; k < presetCount(); ++k) {
            const int id = presetIdAt(k);
            if (listed(id)) { if (n == row) return id; ++n; }
        }
    }
    return -1;
}

void BrowseMode::fix() {
    const bool smp = p_.isSamplerPart(p_.curSound());
    if (smp != smp_) open();   // presets and samples have other categories
    cat_ = clampi(cat_, 0, catCount() - 1);
    const int n = count();
    idx_ = clampi(idx_, 0, n > 0 ? n - 1 : 0);
}

// FILE opens where the sample knobs are: the folder of the lane's sample (or the one its folder knob went to), on that sample. A synth lane's list
// opens on its own engine's presets, every role.
void BrowseMode::open() {
    smp_ = p_.isSamplerPart(p_.curSound());
    cat_ = 0;
    idx_ = 0;
    eng_ = 0;
    if (!smp_) {
        const UnitId own = p_.project().sounds[p_.curSound()].engine;
        for (int i = 0; i < presetEngineCount(); ++i)
            if (presetEngineAt(i) == own) eng_ = i + 1;
        return;
    }
    if (!p_.samples().count) return;
    const Panel::Pick p = p_.pickAt(p_.curLaneIndex(), -1);
    cat_ = p_.browser().folder(p);
    idx_ = p_.samples().catPlace(p_.browser().moved(p) ? p_.browser().shown(p) : p.own);
}

void BrowseMode::catMove(int dir) {
    if (!p_.isSamplerPart(p_.curSound())) {
        cat_ = clampi(cat_ + dir, 0, catCount() - 1);
        idx_ = 0;
        return;
    }
    cat_ = p_.samples().catStep(cat_, dir, true);   // (a folder with no samples is passed over; ALL stays, here)
    idx_ = 0;
    if (!p_.samples().count) return;
    Panel::Pick p = p_.pickAt(p_.curLaneIndex(), -1);
    const int now = p.own;
    if (cat_ == 0) { p_.browser().clearLaneFolder(p.lane); idx_ = now; return; }
    p_.browser().setLaneFolder(p.lane, cat_, now);   // the same memory as the sample knobs' folder knob
    idx_ = p_.samples().catPlace(p_.browser().moved(p) ? p_.browser().shown(p) : now);
}

void BrowseMode::catStep(int dir) {
    catMove(dir);
    Text t;
    t.add(p_.isSamplerPart(p_.curSound()) ? "CATEGORY: " : "ROLE: ").add(catName(cat_));
    p_.say(t.c_str());
}

void BrowseMode::move(int dir) {
    const int n = count();
    idx_ = clampi(idx_ + dir, 0, n > 0 ? n - 1 : 0);
    p_.dirty();
    preview();
}

void BrowseMode::preview() {
    const int it = item(idx_);
    if (it < 0) return;
    if (p_.isSamplerPart(p_.curSound())) {
        p_.browser().remember(it);
        if (const char* why = p_.browser().auditionSoon(it)) p_.say(why);
        return;
    }
    // a synth preset: three notes on a copy of the pages, after the knob settles (the part is not changed until OK)
    p_.previewPending_ = it;
    p_.previewAt_ = p_.clock().nowMs() + SampleBrowser::kPreviewDelayMs;
}

// OK: the preset on the part, or the sample on the lane; then back to where the player came from
void BrowseMode::load() {
    const int it = item(idx_);
    if (it < 0) return;
    Project& pj = p_.project();
    Text t;
    if (p_.isSamplerPart(p_.curSound())) {
        const int li = p_.curLaneIndex();
        p_.setLaneSample(li, it, false);
        t.add(p_.samples().items[it].name).add(" > LANE ").num(li + 1);
    } else {
        const int pi = p_.curSound();
        if (!presetLoad(it)) { p_.say("PRESET FILE CANNOT BE READ"); return; }   // from the card: nothing has changed
        Sound& so = pj.sounds[pi];
        const UnitId to = presetEngine(it);
        const bool other = to != so.engine;   // a preset of another engine makes the lane that engine (one undo brings the old sound back)
        Str<40> lab;
        lab.add("PRESET ON LANE ").num(pi + 1);
        FxSettings nf = pj.fx;
        int16_t sends[kSends];
        applyPresetFx(nf, pi, it, sends, sendsInUse(pj, pi));   // worked out outside the hold: the audio is held only for the copy
        p_.undoStack().soundPages(lab.c_str(), pi, so, p_.loaded_[pi], pj.fx, nf);
        {   // the engine, its values, COLOUR, the sends and the amp change together (the audio reads them every block)
            const AudioHold hold(p_.engine());
            if (other) v10::setEngine(pj, pi, to, engines::paramsOf);   // (the lane's locks of the old engine's values go, as switching engines does)
            applyPresetSound(so.engine, so.params, so.colour, it);
            pj.fx = nf;
            for (int e = 0; e < kSendsUsed; ++e) setSend(pj, pi, e, sends[e]);   // (after the sound's COLOUR: DELAY and REVERB live there)
        }
        bool trimmed = false;
        if (presetVoices(it) > 0) {
            so.voices = (uint8_t)presetVoices(it);   // the voices the preset was made for, as many as it and its effects fit in the CPU budget
            trimmed = fitVoicesToBudget(pj, pi) < presetVoices(it);
        }
        so.preset = (int16_t)it;
        p_.loaded_[pi] = (int16_t)it;
        p_.engine().wavesChanged();   // a bank it plays is loaded now, not at the next sweep
        if (other) p_.ensurePage();
        t.add(presetName(it)).add(" > LANE ").num(pi + 1);
        if (other) t.add(GLYPH_DOT).add(engineName(to));
        if (trimmed) t.add(GLYPH_DOT "VOICES ").num(so.voices).add(" (THE EFFECTS NEED CPU)");
        t.add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    }
    p_.say(t.c_str());
    p_.goBack();   // loading returns you to where you came from
}

void BrowseMode::bindings(Bind b[8]) const {
    setBind(b, 0, Bank); setBind(b, 1, Category); setBind(b, 2, BrowseLane); setBind(b, 3, Instrument); setBind(b, 4, Scroll); setBind(b, 5, Scroll3); setBind(b, 6, BrowseOk); setBind(b, 7, BrowsePreview);
}

bool BrowseMode::describe(const Bind& bd, int, Cell& c) const {
    const int part = p_.curSound();
    switch (bd.id) {
        case Bank:
            if (p_.isSamplerPart(part)) { c.label.add("BANK"); c.value.add("SAMPLES"); c.ro = true; return true; }
            c.label.add("ENGINE"); c.value.add(eng_ <= 0 ? "ALL" : engineName(engineFilter()));
            return true;
        case Category: c.label.add(p_.isSamplerPart(part) ? "CATEGORY" : "ROLE"); c.value.add(catName(cat_)); return true;
        case BrowseLane: c.label.add("LANE"); c.value.add("LANE ").num(p_.ps.sel + 1); c.col = kPartHex[part]; return true;
        case Instrument:
            c.label.add("INSTRUMENT"); c.value.add(p_.isSamplerPart(part) ? "SAMPLER" : "SYNTH");
            c.tag.add("SHIFT"); c.costTag = true;
            return true;
        case Scroll: c.label.add("SCROLL"); c.value.num(idx_ + 1).ch('/').num(count()); return true;
        case Scroll3: c.label.add("SCROLL x3"); c.value.num(idx_ + 1).ch('/').num(count()); return true;
        case BrowseOk: c.label.add("OK"); c.value.add("LOADS IT"); c.ro = true; return true;   // the keys that act here, as PROJECT's SD CARD line says its own
        case BrowsePreview: c.label.add("SCROLLING"); c.value.add("PLAYS IT"); c.ro = true; return true;
        default: return false;
    }
}

bool BrowseMode::apply(const Bind& bd, int d) {
    Project& pj = p_.project();
    const int sg = signOf(d);
    switch (bd.id) {
        case Bank:
            if (p_.isSamplerPart(p_.curSound())) return true;
            eng_ = clampi(eng_ + sg, 0, presetEngineCount());
            idx_ = 0;
            return true;
        case Category: catMove(sg); return true;
        case BrowseLane:
            p_.selectLane(clampi(p_.ps.sel + sg, 0, kLanes - 1));
            open();
            return true;
        case Instrument: {
            const int pi = p_.curSound();
            const bool to = d > 0;
            if (to == p_.isSamplerPart(pi)) return true;
            const char* toName = to ? "SAMPLER" : "SYNTH";
            if (!p_.ps.shift) {
                Text t;
                t.add("HOLD SHIFT AND TURN T4 TO MAKE LANE ").num(pi + 1).add(" A ").add(toName);
                p_.say(t.c_str());
                return true;
            }
            p_.switchEngine(pi, to);   // (the sound at the new engine's defaults; one undo brings the old one back)
            open();
            p_.ensurePage();
            Text t;
            t.add("LANE ").num(pi + 1).add(" IS NOW A ").add(toName).add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
            p_.say(t.c_str());
            return true;
        }
        case Scroll: idx_ = clampi(idx_ + sg, 0, count() > 0 ? count() - 1 : 0); preview(); return true;
        case Scroll3: idx_ = clampi(idx_ + 3 * sg, 0, count() > 0 ? count() - 1 : 0); preview(); return true;
        default: return false;
    }
}

bool BrowseMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case Bank:
            if (p_.isSamplerPart(p_.curSound())) return false;
            value = eng_; lo = 0; hi = presetEngineCount(); return true;
        case Category: value = cat_; lo = 0; hi = catCount() - 1; return true;
        case BrowseLane: value = p_.ps.sel; lo = 0; hi = kLanes - 1; return true;
        case Scroll: case Scroll3: value = idx_; lo = 0; hi = count() > 0 ? count() - 1 : 0; return true;
        default: return false;
    }
}

// the list: up and down move through it, left and right the categories, OK loads; FILE again goes back (from another mode it opens BROWSE: Panel::pressKey)
bool BrowseMode::key(Key k) {
    switch (k) {
        case Key::File: p_.goBack(); return true;
        case Key::Up: move(-1); return true;
        case Key::Down: move(1); return true;
        case Key::Left: catStep(-1); return true;
        case Key::Right: catStep(1); return true;
        case Key::Ok:
            if (p_.ps.shift) p_.openSaveMode();
            else load();
            return true;
        default: return false;
    }
}

}  // namespace app
