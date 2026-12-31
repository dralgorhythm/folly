#include "app/modes/SaveMode.h"

#include <strings.h>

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
    if (i == n) i = 0;   // a loaded name may have a character that can't be typed
    return kSaveChars[((i + d) % n + n) % n];
}

int SaveMode::targetId() const {
    return replaces() ? src_ : presetNextId(sample_ >= 0 ? core::unit::Sampler : p_.sound().engine);
}

void SaveMode::bindings(Bind b[8]) const {
    setBind(b, 0, SvCursor);
    setBind(b, 1, SvChar);
    setBind(b, 2, SvCat);
    setBind(b, 3, SvName);
    setBind(b, 4, SvTarget);
    setBind(b, 5, SvMode);
    setBind(b, 6, SvPart);
}

bool SaveMode::describe(const Bind& bd, int, Cell& c) const {
    const int part = p_.curSound();
    switch (bd.id) {
        case SvCursor:
            c.label.add("CURSOR");
            c.value.num(cur_ + 1).ch('/').num(kPresetNameMax);
            return true;
        case SvChar:
            c.label.add("CHARACTER");
            if (name_[cur_] == ' ') c.value.add("SPACE");
            else c.value.ch(name_[cur_]);
            return true;
        case SvCat:
            c.label.add("ROLE");
            c.value.add(roleDesc((uint8_t)soundRoleAt(cat_)).name);
            return true;
        case SvMode:
            c.label.add("SAVE AS");
            c.value.add(replaces() ? "REPLACE" : "NEW");
            c.dis = !canReplace();
            if (c.dis) c.why = Toast::NothingToReplace;
            return true;
        case SvTarget: {
            c.label.add("PRESET ID");
            const int id = targetId();
            if (id < 0) c.value.add("NO ROOM");
            else c.value.num(id);
            c.ro = true;
            return true;
        }
        case SvName:
            c.label.add("NAME");
            c.value.add(made_.made(name_) ? "MADE UP" : replaces() ? "ITS OWN" : "THE SONG'S");
            return true;
        case SvPart:
            c.label.add("LANE");
            c.value.num(part + 1);
            c.col = kPartHex[part];
            c.ro = true;
            return true;
        default: return false;
    }
}

bool SaveMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d);
    switch (bd.id) {
        case SvCursor:
            cur_ = clampi(cur_ + sg, 0, kPresetNameMax - 1);
            armUntil_ = 0;
            return true;
        case SvChar: stepChar(d); return true;
        case SvCat:
            cat_ = clampi(cat_ + sg, 0, soundRoleCount() - 1);
            armUntil_ = 0;
            if (!edited_ && !replaces()) initName();
            return true;
        case SvMode:
            if (canReplace()) {
                over_ = sg > 0;
                armUntil_ = 0;
                if (!edited_) initName();
            }
            return true;
        case SvName: {
            made_.turn(name_, sizeof(name_), 0, sg, [&](uint32_t at, int step, Str<24>& out) {
                for (int tries = 0; tries < 64; ++tries, at += (uint32_t)step)
                    if (soundName(at, out)) break;
                return at;
            });
            for (int n = (int)strlen(name_); n < kPresetNameMax; ++n) name_[n] = ' ';
            edited_ = made_.made(name_);
            armUntil_ = 0;
            return true;
        }
        case SvTarget:
        case SvPart: return true;
        default: return false;
    }
}

bool SaveMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case SvCursor:
            value = cur_;
            lo = 0;
            hi = kPresetNameMax - 1;
            return true;
        case SvCat:
            value = cat_;
            lo = 0;
            hi = soundRoleCount() - 1;
            return true;
        default: return false;
    }
}

bool SaveMode::key(Key k) {
    if (k != Key::Ok) touched_ = true;
    switch (k) {
        case Key::Left:
            cur_ = clampi(cur_ - 1, 0, kPresetNameMax - 1);
            armUntil_ = 0;
            p_.dirty();
            return true;
        case Key::Right:
            cur_ = clampi(cur_ + 1, 0, kPresetNameMax - 1);
            armUntil_ = 0;
            p_.dirty();
            return true;
        case Key::Up: stepChar(1); return true;
        case Key::Down: stepChar(-1); return true;
        case Key::Ok: commit(); return true;
        case Key::Lane:
            p_.say(Toast::PresetNotSaved);
            p_.goBack();
            return true;   // SAVE is not on the panel map
        case Key::Play:
        case Key::Stop: return false;
        default: return true;
    }
}

static bool named(const char* name) {
    for (int k = 0; k < presetCount(); ++k)
        if (!strcasecmp(presetName(presetIdAt(k)), name)) return true;
    return false;
}
bool SaveMode::soundName(uint32_t at, Str<24>& out) const {
    nameSound(song_.c_str(), roleDesc((uint8_t)category()).name, at, out);
    return !named(out.c_str());
}
void SaveMode::setName(const char* to) {
    memset(name_, ' ', kPresetNameMax);
    name_[kPresetNameMax] = 0;
    memcpy(name_, to, strnlen(to, kPresetNameMax));
}
// an own sound keeps its name; any other is the song's first word and its job
void SaveMode::initName() {
    if (replaces()) {
        setName(presetName(src_));
        return;
    }
    if (sample_ >= 0 && !named(p_.samples().items[sample_].name)) {
        setName(p_.samples().items[sample_].name);
        return;
    }
    Str<24> made;
    soundName(0, made);
    const int bare = made.size();
    for (int n = 2; named(made.c_str()) && n < 100; ++n) {
        made.n = bare;
        made.ch(' ').num(n);
    }
    setName(made.c_str());
}
void SaveMode::open() {
    int n = 0;
    sample_ = p_.shownSample();
    if (sample_ == Panel::kNoRoom) {
        p_.say(Toast::SampleListFull);
        return;
    }
    if (sample_ < 0 && !p_.isSamplerPart(p_.curSound()) && !presetDefs(p_.sound().engine, n)) {
        p_.say(Toast::NoPresetsHere);
        return;
    }
    if (p_.ps.lockOn) {
        p_.say(Toast::CloseLockFirst);
        return;
    }
    p_.previewPending_ = -1;
    const int src = sample_ >= 0 ? -1 : p_.sound().preset;
    // only the player's own can be replaced
    src_ = presetOwner(src) == PresetOwner::Player && presetExists(src) ? src : -1;
    over_ = src_ >= 0;
    edited_ = false;
    cur_ = 0;
    armUntil_ = 0;
    // The lane's role, else the loaded preset's, else the one SOUNDS was filtered on, else BASS
    const int browseCat = p_.isSamplerPart(p_.curSound()) ? 0 : p_.browseCat();   // its folders are no roles
    const int lane = soundRoleIndex(sample_ >= 0 ? p_.samples().items[sample_].role : p_.sound().role),
              own = lane >= 0 ? lane
        : presetExists(src)   ? soundRoleIndex(presetRole(src))
                              : -1;
    cat_ = own >= 0 ? own : browseCat > 0 ? browseCat - 1 : soundRoleIndex((int)Role::Bass);
    song_.clear();
    songAt_ = p_.transport().soundsLanded();   // before its name is asked
    p_.songsName(song_);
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

// By its lasting name: another card, or the next start, numbers it differently.
static void keepSample(const SampleLib& lib, int sample, PresetRecord& rec) {
    rec.v[0] = (int16_t)sample;
    if (sample < 0 || sample >= lib.count) return;
    lib.keyWithin(sample, rec.sample, sizeof rec.sample);
    rec.v[0] = 0;   // where it is missing, the first built-in plays
}
void SaveMode::plain(PresetRecord& rec) const {
    presetColourDefaults(rec);
    rec.engine = core::unit::Sampler;
    rec.voices = 1;
    defaultSampler(rec.v);
    rec.colour[engines::colour::LEVEL] = (int16_t)samplerStartTrim(rec.role);
    rec.colour[engines::colour::LOUD] = kSamplerStartLoud;
    rec.mask |= PM_LEVEL;
    keepSample(p_.samples(), sample_, rec);
}
void SaveMode::record(PresetRecord& rec) const {
    memset(&rec, 0, sizeof(rec));
    rec.role = (uint8_t)soundRoleAt(cat_);
    if (sample_ >= 0) {
        plain(rec);
        return;
    }
    const Sound& so = p_.sound();
    rec.engine = so.engine;
    rec.voices = (uint8_t)clampi(so.voices, 1, presetVoicesMax(so.engine));
    rec.place[0] = (uint8_t)presetBright(so.preset);
    rec.place[1] = (uint8_t)presetLength(so.preset);
    memcpy(rec.v, so.params, sizeof(rec.v));
    if (core::playsSample(so.engine)) keepSample(p_.samples(), so.params[0], rec);
    if (so.engine == core::unit::Sampler)   // its slices are the song's
        for (int i = 0; i < kParamsPerPage; ++i)
            rec.v[lanePageIndex(PG_SLC) * kParamsPerPage + i] = pageDef(PG_SLC).p[i].def;
    memcpy(rec.colour, so.colour, sizeof(rec.colour));
    rec.colour[engines::colour::LEVEL] = so.trim;   // the sound's loudness match; the lane's LEVEL is the mix's
    rec.mask |= PM_LEVEL;
    for (int i = 0; i < cap::kMovers; ++i)
        if (ofSound(so.movers[i]) && so.movers[i].depth) rec.movers[i] = so.movers[i];
    const FxSettings& fx = p_.project().fx;
    const int part = p_.curSound();
    // DELAY and REVERB: the sound's COLOUR
    for (int e = 0; e < kSendsUsed; ++e) rec.send[e] = (uint8_t)sendOf(p_.project(), part, e);
    int16_t amp[kFxParams];
    if (!ampFromSlot(so.slots, amp)) memcpy(amp, fx.amp[part], sizeof amp);
    if (amp[0] != 0) {
        rec.mask |= PM_AMP;
        for (int k = 0; k < kFxParams; ++k) rec.amp[k] = (uint8_t)clampi(amp[k], 0, 127);
    }
    for (int k = 0; k < kFxParams; ++k) {
        if (rec.send[0] > 0) rec.delay[k] = (uint8_t)clampi(fx.delay[k], 0, 127);
        if (rec.send[1] > 0) rec.reverb[k] = (uint8_t)clampi(fx.reverb[k], 0, 127);
        if (rec.send[2] > 0) rec.chorus[k] = (uint8_t)clampi(fx.chorus[k], 0, 127);
    }
    if (rec.send[0] > 0) rec.mask |= PM_DELAY;
    if (rec.send[1] > 0) rec.mask |= PM_REVERB;
    if (rec.send[2] > 0) rec.mask |= PM_CHORUS;
}

// noinline: the record must not lie on the stack under the page commit goes back to (tools/stack_check.py).
__attribute__((noinline)) PresetSave SaveMode::write(int len, int over, int& id) const {
    PresetRecord rec;
    record(rec);
    memcpy(rec.name, name_, (size_t)len);
    return presetSave(rec, over, id);
}

void SaveMode::commit() {
    // not the press that opened the editor, nor its bounce
    if (!touched_ && (int32_t)(p_.clock().nowMs() - openedAt_) < 400) return;
    int len = kPresetNameMax;
    while (len > 0 && name_[len - 1] == ' ') --len;
    if (len == 0 || name_[0] == ' ') {
        p_.say(Toast::NameNeedsALetter);
        return;
    }
    if (over_ && !canReplace()) {
        p_.say(Toast::PresetGone);
        over_ = false;
        armUntil_ = 0;
        p_.dirty();
        return;
    }
    const Sound& so = p_.sound();
    // a sound's file has little room for it, and a "/" path cut short is found in no list
    if (const int s = sample_ >= 0         ? sample_
            : core::playsSample(so.engine) ? so.params[0]
                                           : -1;
        s >= 0 && s < p_.samples().count)
        if (const char* const at = p_.samples().items[s].path; at && at[0] == '/' && strlen(at) > kPresetSampleMax) {
            p_.say(Toast::PathTooLong);
            return;
        }
    const bool replace = replaces();
    if (replace) {   // OK again within four seconds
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
            if (sample_ >= 0) {   // the lane has another
                p_.goBack();
                p_.say(Toast::PresetSaved, presetName(id));
                p_.dirty();
                return;
            }
            if (!replace) p_.nameSong(song_.c_str(), songAt_);
            p_.project().sounds[part].preset = (int16_t)id;
            p_.giveRole(part, (uint8_t)category());
            p_.undoing().beside.loaded[part] = (int16_t)id;
            p_.soundKept(part);
            p_.goBack();
            if (p_.ps.mode == Mode::Browse) p_.browseReselect(id);   // so a stray OK loads what it just saved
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

}   // namespace app
