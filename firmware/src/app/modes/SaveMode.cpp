#include "app/modes/SaveMode.h"

#include "app/Fmt.h"
#include "app/Panel.h"
#include "audio/Sounds.h"

namespace app {


static const char kSaveChars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-.()+#'";

void SaveMode::bindings(Bind b[8]) const {
    setBind(b, 0, SvCursor); setBind(b, 1, SvChar); setBind(b, 2, SvCat); setBind(b, 3, SvMode); setBind(b, 4, SvTarget); setBind(b, 5, SvVoices); setBind(b, 6, SvPart);
}

bool SaveMode::describe(const Bind& bd, int, Cell& c) const {
    const int part = p_.curSound();
    switch (bd.id) {
        case SvCursor: c.label.add("CURSOR"); c.value.num(cur_ + 1).ch('/').num(kPresetNameMax); return true;
        case SvChar:
            c.label.add("CHARACTER");
            if (name_[cur_] == ' ') c.value.add("SPACE"); else c.value.ch(name_[cur_]);
            return true;
        case SvCat: c.label.add("CATEGORY"); c.value.add(kPresetCats[cat_]); return true;
        case SvMode:
            c.label.add("SAVE AS");
            c.value.add(replaces() ? "REPLACE" : "NEW");
            c.dis = !canReplace();
            if (c.dis) c.disabledMsg = "NOTHING TO REPLACE" GLYPH_DOT "THIS SOUND WAS NOT LOADED FROM THE CARD";
            return true;
        case SvTarget: {
            c.label.add("PRESET ID");
            const int id = targetId();
            if (id < 0) c.value.add("NO ROOM"); else c.value.num(id);
            c.ro = true;
            return true;
        }
        case SvVoices: c.label.add("VOICES"); c.value.num(p_.project().sounds[part].voices); c.ro = true; return true;
        case SvPart: c.label.add("LANE"); c.value.num(part + 1); c.col = kPartHex[part]; c.ro = true; return true;
        default: return false;
    }
}

bool SaveMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d);
    switch (bd.id) {
        case SvCursor: cur_ = clampi(cur_ + sg, 0, kPresetNameMax - 1); armUntil_ = 0; return true;
        case SvChar: stepChar(d); return true;
        case SvCat: cat_ = clampi(cat_ + sg, 1, kPresetCatCount - 1); armUntil_ = 0; return true;
        case SvMode:
            if (canReplace()) { over_ = sg > 0; armUntil_ = 0; if (!edited_) initName(); }
            return true;
        case SvTarget: case SvVoices: case SvPart: return true;
        default: return false;
    }
}

bool SaveMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case SvCursor: value = cur_; lo = 0; hi = kPresetNameMax - 1; return true;
        case SvCat: value = cat_; lo = 1; hi = kPresetCatCount - 1; return true;
        default: return false;
    }
}

// the arrows edit the name, OK saves, L cancels (the generic back below), PLAY and STOP still work; nothing else reaches the project from here
bool SaveMode::key(Key k) {
    if (k != Key::Ok) touched_ = true;
    switch (k) {
        case Key::Left: cur_ = clampi(cur_ - 1, 0, kPresetNameMax - 1); armUntil_ = 0; p_.dirty(); return true;
        case Key::Right: cur_ = clampi(cur_ + 1, 0, kPresetNameMax - 1); armUntil_ = 0; p_.dirty(); return true;
        case Key::Up: stepChar(1); return true;
        case Key::Down: stepChar(-1); return true;
        case Key::Ok: commit(); return true;
        case Key::Lane: p_.say("PRESET NOT SAVED"); p_.goBack(); return true;   // (back to the sound: SAVE is no page of the panel map, and its cut is due)
        case Key::Play: case Key::Stop: return false;
        default: return true;
    }
}

void SaveMode::initName() {
    memset(name_, ' ', kPresetNameMax);
    name_[kPresetNameMax] = 0;
    const int src = p_.sound().preset;
    const char* base = presetExists(src) ? presetName(src) : "New Sound";
    int n = 0;
    for (; base[n] && n < kPresetNameMax; ++n) name_[n] = base[n];
    while (n > 0 && name_[n - 1] == ' ') --n;   // (a loaded name's trailing spaces)
    if (!replaces() && presetExists(src) && n <= kPresetNameMax - 2) { name_[n] = ' '; name_[n + 1] = '2'; }   // "Acid Roll" -> "Acid Roll 2"
}

void SaveMode::open() {
    if (p_.isSamplerPart(p_.curSound())) { p_.say("SAVING A PRESET IS FOR SYNTH LANES"); return; }
    if (p_.ps.lockOn) { p_.say("CLOSE THE STEP LOCK FIRST" GLYPH_DOT "A PRESET IS THE LANE'S OWN SOUND"); return; }
    p_.previewPending_ = -1;   // a browse preview that was about to play does not
    const int src = p_.sound().preset;
    src_ = src >= kPresetIdMin && presetExists(src) ? src : -1;
    over_ = false;
    edited_ = false;
    cur_ = 0;
    armUntil_ = 0;
    const int browseCat = p_.browseCat();
    cat_ = presetExists(src) ? clampi(presetCat(src), 1, kPresetCatCount - 1) : browseCat > 0 ? browseCat : 1;
    initName();
    openedAt_ = p_.clock().nowMs();
    touched_ = false;
    p_.setMode(Mode::Save);
    p_.say("SAVE PRESET" GLYPH_DOT "OK SAVES" GLYPH_DOT "L CANCELS");
}

void SaveMode::stepChar(int d) {
    const int n = (int)sizeof(kSaveChars) - 1;
    int i = 0;
    while (i < n && kSaveChars[i] != name_[cur_]) ++i;
    if (i == n) i = 0;   // a character not in the list (cannot be typed, but a loaded name may have one)
    i = ((i + d) % n + n) % n;
    name_[cur_] = kSaveChars[i];
    edited_ = true;
    armUntil_ = 0;
    p_.dirty();
}

// The part's sound as a preset record: the nine pages (a wavetable is the bank field, not the WAVE knob), the voices, and the part's effects.
void SaveMode::record(PresetRecord& rec) const {
    memset(&rec, 0, sizeof(rec));
    const Sound& so = p_.sound();
    const audio::sounds::Pages* pages = audio::sounds::pagesOf(so);
    rec.cat = (uint8_t)clampi(cat_, 1, kPresetCatCount - 1);
    rec.voices = (uint8_t)clampi(so.voices, 1, kPresetVoicesMax);
    rec.bank[0] = rec.bank[1] = 255;
    for (int pg = 0; pg < kSynthPages; ++pg)
        for (int k = 0; k < kParamsPerPage; ++k) rec.v[pg * kParamsPerPage + k] = (int8_t)clampi(pages[pg][k], -128, 127);
    for (int s = 0; s < 2; ++s) {
        const int w = pages[s == 0 ? PG_OSC1 : PG_OSC2][0];
        if (w >= kBasicWaves) { rec.bank[s] = (uint8_t)clampi(w - kBasicWaves, 0, kWaveBanks - 1); rec.v[(s == 0 ? PG_OSC1 : PG_OSC2) * kParamsPerPage] = 0; }
    }
    const FxSettings& fx = p_.project().fx;
    const int part = p_.curSound();
    for (int e = 0; e < kSendsUsed; ++e) rec.send[e] = (uint8_t)sendOf(p_.project(), part, e);   // (DELAY and REVERB: the sound's COLOUR)
    if (fx.amp[part][0] != 0) {
        rec.mask |= PM_AMP;
        for (int k = 0; k < kFxParams; ++k) rec.amp[k] = (uint8_t)clampi(fx.amp[part][k], 0, 127);
    }
    for (int k = 0; k < kFxParams; ++k) {   // the shared effects it sends to
        if (rec.send[0] > 0) rec.delay[k] = (uint8_t)clampi(fx.delay[k], 0, 127);
        if (rec.send[1] > 0) rec.reverb[k] = (uint8_t)clampi(fx.reverb[k], 0, 127);
        if (rec.send[2] > 0) rec.chorus[k] = (uint8_t)clampi(fx.chorus[k], 0, 127);
    }
    if (rec.send[0] > 0) rec.mask |= PM_DELAY;
    if (rec.send[1] > 0) rec.mask |= PM_REVERB;
    if (rec.send[2] > 0) rec.mask |= PM_CHORUS;
}

void SaveMode::commit() {
    if (!touched_ && (int32_t)(p_.clock().nowMs() - openedAt_) < 400) return;   // the same press that opened the editor, or a bounce, does not save
    int len = kPresetNameMax;
    while (len > 0 && name_[len - 1] == ' ') --len;
    if (len == 0 || name_[0] == ' ') { p_.say("A NAME MUST START WITH A CHARACTER"); return; }
    if (over_ && !canReplace()) { p_.say("THE PRESET TO REPLACE IS GONE"); over_ = false; armUntil_ = 0; p_.dirty(); return; }
    const bool replace = replaces();
    if (replace) {   // replacing asks twice: OK again within four seconds
        const bool armed = armUntil_ != 0 && (int32_t)(p_.clock().nowMs() - armUntil_) < 0;
        if (!armed) {
            armUntil_ = p_.clock().nowMs() + 4000;
            if (armUntil_ == 0) armUntil_ = 1;
            Text t;
            t.add("REPLACE ").add(presetName(src_)).add("? PRESS OK AGAIN");
            p_.say(t.c_str());
            p_.dirty();
            return;
        }
    }
    PresetRecord rec;
    record(rec);
    memcpy(rec.name, name_, (size_t)len);
    int id = -1;
    p_.card().busy("SAVING PRESET" GLYPH_ELLIPSIS);
    const PresetSave r = presetSave(rec, replace ? src_ : -1, id);
    armUntil_ = 0;
    switch (r) {
        case PresetSave::Ok: {
            const int part = p_.curSound();
            p_.project().sounds[part].preset = (int16_t)id;
            p_.loaded_[part] = (int16_t)id;
            Text t;
            t.add("SAVED ").add(rec.name).add(replace ? " OVER ID " : " AS ID ").num(id);
            p_.goBack();
            if (p_.ps.mode == Mode::Browse) p_.browseReselect(id);   // BROWSE comes back on the preset just saved (a stray OK then loads what it just saved)
            p_.say(t.c_str());
            p_.dirty();
            return;
        }
        case PresetSave::NoCard: p_.say("NO PRESET FOLDER ON THE CARD"); break;
        case PresetSave::Full: p_.say("THE PRESET LIST IS FULL"); break;
        case PresetSave::WriteFailed: {
            const char* why = p_.card().cardProblem();
            p_.say(why ? why : "THE CARD COULD NOT BE WRITTEN");
            break;
        }
        case PresetSave::Exists: p_.say("A FILE WITH THAT NAME IS ALREADY THERE"); break;
        case PresetSave::Missing: p_.say("THE PRESET TO REPLACE IS GONE"); break;
        case PresetSave::BadPreset: p_.say("THAT NAME OR SOUND CANNOT BE SAVED"); break;
    }
    p_.dirty();
}

}  // namespace app
