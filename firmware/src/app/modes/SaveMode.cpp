#include "app/modes/SaveMode.h"

#include "app/Fmt.h"
#include "app/OldAmp.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "audio/Sounds.h"

namespace app {


static const char kSaveChars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-.()+#'";

char nameChar(char c, int d) {
    const int n = (int)sizeof(kSaveChars) - 1;
    int i = 0;
    while (i < n && kSaveChars[i] != c) ++i;
    if (i == n) i = 0;   // a character not in the list (cannot be typed, but a loaded name may have one)
    return kSaveChars[((i + d) % n + n) % n];
}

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
        case SvCat: c.label.add("ROLE"); c.value.add(roleDesc((uint8_t)soundRoleAt(cat_)).name); return true;
        case SvMode:
            c.label.add("SAVE AS");
            c.value.add(replaces() ? "REPLACE" : "NEW");
            c.dis = !canReplace();
            if (c.dis) c.why = Toast::NothingToReplace;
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
        case SvCat: cat_ = clampi(cat_ + sg, 0, soundRoleCount() - 1); armUntil_ = 0; return true;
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
        case SvCat: value = cat_; lo = 0; hi = soundRoleCount() - 1; return true;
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
        case Key::Lane: p_.say(Toast::PresetNotSaved); p_.goBack(); return true;   // (back to the sound: SAVE is no page of the panel map, and its cut is due)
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
    int n = 0;
    if (p_.isSamplerPart(p_.curSound()) || !presetDefs(p_.sound().engine, n)) { p_.say(Toast::NoPresetsHere); return; }
    if (p_.ps.lockOn) { p_.say(Toast::CloseLockFirst); return; }
    p_.previewPending_ = -1;   // a browse preview that was about to play does not
    const int src = p_.sound().preset;
    src_ = presetOwner(src) == PresetOwner::Player && presetExists(src) ? src : -1;   // (only the player's own can be replaced: the library is the release's)
    over_ = false;
    edited_ = false;
    cur_ = 0;
    armUntil_ = 0;
    // ROLE: the lane's, else the loaded preset's, else the one BROWSE was filtered on, else BASS
    const int browseCat = p_.browseCat();
    const int lane = soundRoleIndex(p_.sound().role), own = lane >= 0 ? lane : presetExists(src) ? soundRoleIndex(presetRole(src)) : -1;
    cat_ = own >= 0 ? own : browseCat > 0 ? browseCat - 1 : soundRoleIndex((int)Role::Bass);
    initName();
    openedAt_ = p_.clock().nowMs();
    touched_ = false;
    p_.setMode(Mode::Save);
    p_.say(Toast::SavePreset);
}

void SaveMode::stepChar(int d) {
    name_[cur_] = nameChar(name_[cur_], d);
    edited_ = true;
    armUntil_ = 0;
    p_.dirty();
}

// The lane's sound as a preset record: its engine, its values (CATHODE's WAVE keeps its bank: the record's banks are worked out from it), COLOUR,
// the voices, and the lane's effects.
void SaveMode::record(PresetRecord& rec) const {
    memset(&rec, 0, sizeof(rec));
    const Sound& so = p_.sound();
    rec.engine = so.engine;
    rec.role = (uint8_t)soundRoleAt(cat_);
    rec.voices = (uint8_t)clampi(so.voices, 1, kPresetVoicesMax);
    rec.place[0] = (uint8_t)presetBright(so.preset);   // near the sound it was made from
    rec.place[1] = (uint8_t)presetLength(so.preset);
    memcpy(rec.v, so.params, sizeof(rec.v));
    if (core::playsSample(so.engine) && so.params[0] >= 0 && so.params[0] < p_.samples().count && p_.samples().items[so.params[0]].path) {   // a card sample goes by its lasting name
        p_.samples().keyWithin(so.params[0], rec.sample, sizeof rec.sample);
        rec.v[0] = 0;   // (where a card lacks it: the first built-in)
    }
    memcpy(rec.colour, so.colour, sizeof(rec.colour));
    rec.colour[engines::colour::LEVEL] = so.trim;   // the sound's loudness match; the lane's LEVEL is the mix's, not the sound's
    rec.mask |= PM_LEVEL;
    for (int i = 0; i < cap::kMovers; ++i) if (ofSound(so.movers[i]) && so.movers[i].depth) rec.movers[i] = so.movers[i];
    presetBanksOf(rec);
    const FxSettings& fx = p_.project().fx;
    const int part = p_.curSound();
    for (int e = 0; e < kSendsUsed; ++e) rec.send[e] = (uint8_t)sendOf(p_.project(), part, e);   // (DELAY and REVERB: the sound's COLOUR)
    int16_t amp[kFxParams];
    if (!ampFromSlot(so.slots, amp)) memcpy(amp, fx.amp[part], sizeof amp);
    if (amp[0] != 0) {
        rec.mask |= PM_AMP;
        for (int k = 0; k < kFxParams; ++k) rec.amp[k] = (uint8_t)clampi(amp[k], 0, 127);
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

// The sound to the card under the first `len` characters of the name, over preset `over` (-1: a new one).
// (noinline: the record must not lie on the stack under the page commit goes back to, tools/stack_check.py)
__attribute__((noinline)) PresetSave SaveMode::write(int len, int over, int& id) const {
    PresetRecord rec;
    record(rec);
    memcpy(rec.name, name_, (size_t)len);
    return presetSave(rec, over, id);
}

void SaveMode::commit() {
    if (!touched_ && (int32_t)(p_.clock().nowMs() - openedAt_) < 400) return;   // the same press that opened the editor, or a bounce, does not save
    int len = kPresetNameMax;
    while (len > 0 && name_[len - 1] == ' ') --len;
    if (len == 0 || name_[0] == ' ') { p_.say(Toast::NameNeedsALetter); return; }
    if (over_ && !canReplace()) { p_.say(Toast::PresetGone); over_ = false; armUntil_ = 0; p_.dirty(); return; }
    const bool replace = replaces();
    if (replace) {   // replacing asks twice: OK again within four seconds
        const bool armed = armUntil_ != 0 && (int32_t)(p_.clock().nowMs() - armUntil_) < 0;
        if (!armed) {
            armUntil_ = p_.clock().nowMs() + 4000;
            if (armUntil_ == 0) armUntil_ = 1;
            p_.say(Toast::ReplaceAgain, presetName(src_));
            p_.dirty();
            return;
        }
    }
    int id = -1;
    p_.card().busy(Toast::SavingPreset);
    const PresetSave r = write(len, replace ? src_ : -1, id);
    armUntil_ = 0;
    switch (r) {
        case PresetSave::Ok: {
            const int part = p_.curSound();
            p_.project().sounds[part].preset = (int16_t)id;
            p_.giveRole(part, (uint8_t)category());
            p_.undoing().beside.loaded[part] = (int16_t)id;
            p_.soundKept(part);
            p_.goBack();
            if (p_.ps.mode == Mode::Browse) p_.browseReselect(id);   // BROWSE comes back on the preset just saved (a stray OK then loads what it just saved)
            p_.say(Toast::PresetSaved, presetName(id));
            p_.dirty();
            return;
        }
        case PresetSave::NoCard: p_.say(p_.cardOr(Toast::NoPresetFolder)); break;
        case PresetSave::Full: p_.say(Toast::PresetListFull); break;
        case PresetSave::WriteFailed: p_.say(p_.cardFailure()); break;

        case PresetSave::Exists: p_.say(Toast::NameTaken); break;
        case PresetSave::Missing: p_.say(Toast::PresetGone); break;
        case PresetSave::BadPreset: p_.say(Toast::CannotSaveThat); break;
    }
    p_.dirty();
}

}  // namespace app
