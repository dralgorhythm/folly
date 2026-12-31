#include "core/capacity/Kits.h"
#include "core/Cold.h"
#include "core/Crc32.h"
#include "core/Random.h"
#include "app/ProjectMark.h"
#include "app/modes/BrowseMode.h"

#include <cstring>

#include "app/FactoryKits.h"
#include "app/Fmt.h"
#include "app/KitSwap.h"
#include "app/Panel.h"
#include "app/PresetSound.h"
#include "app/Roles.h"
#include "app/Toasts.h"
#include "app/modes/SaveMode.h"
#include "app/modes/SoundMode.h"
#include "app/modes/Views.h"
#include "app/Vary.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"
#include "audio/Sounds.h"

namespace app {

bool BrowseMode::ofSamples() const { return !yours_ && p_.isSamplerPart(p_.curSound()); }

int BrowseMode::catCount() const {
    return ofSamples() ? (p_.samples().catCount > 0 ? p_.samples().catCount : 1) : 1 + soundRoleCount();
}

const char* BrowseMode::catName(int c) const {
    if (ofSamples()) return p_.samples().catCount > 0 ? p_.samples().cats[c] : "ALL";
    return c <= 0 ? "ALL" : roleDesc((uint8_t)soundRoleAt(c - 1)).name;
}

UnitId BrowseMode::engineFilter() const { return eng_ <= 0 ? core::kNoUnit : presetEngineAt(eng_ - 1); }

bool BrowseMode::any(int cat) const {
    rows();
    return cat == 0 ? rowsCats_.any() : rowsCats_[(size_t)cat];
}

void BrowseMode::show(int id) {
    if (files_ || kits_ || alts_ || ofSamples()) return;
    const int at = presetPlaceOf(id);
    if (rows().rowOf(at) < 0) eng_ = cat_ = asked_ = 0;
    if (const int row = rows().rowOf(at); row >= 0) idx_ = yours_ ? rows().count() - 1 - row : row;
}

void BrowseMode::emptyLine(Text& why, Text& todo) const {
    if (alts_) {
        why.add("NO ALTERNATES FOR THIS LANE");
        todo.add("TURN THE FIRST KNOB RIGHT");
        return;
    }
    if (yours_ && !cat_) {
        why.add("NOTHING OF YOURS YET");
        todo.add(GLYPH_KEEP " + " GLYPH_OK " SAVES A SOUND");
        return;
    }
    if (!ofSamples()) {
        why.add("NO SOUNDS HERE");
        return;
    }
    if (!p_.samples().count) {
        why.add("NO SAMPLES ON CARD");
        todo.add("PUT WAV FILES ON IT");
        return;
    }
    why.add("NO ").add(roleDesc((uint8_t)role()).name).add(" SAMPLES");
    todo.add(GLYPH_KNOB).add(" + TYPE MAKES IT A SYNTH LANE");
}

const SampleRows& BrowseMode::rows() const {
    static_assert(soundRoleCount() < kMaxSampleCats, "rowsCats_ has a bit for each");
    static_assert(kPresetCap + kPresetBuiltins <= kMaxSamples, "SampleRows has a bit for each");
    const SampleLib& lib = p_.samples();
    const bool smp = ofSamples();
    const int now[4] = {yours_ ? 2 : smp, cat_, smp ? srole_ : eng_, smp ? lib.count : (int)presetsStamp()};
    if (!memcmp(now, rowsOf_, sizeof now)) return rows_;
    memcpy(rowsOf_, now, sizeof now);
    rowsCats_.reset();
    if (!smp) {
        const UnitId e = engineFilter();
        rows_.make(presetCount(), [&](int k) {
            const PresetRow p = presetRowAt(k);
            if (yours_ ? presetOwner(p.id) != PresetOwner::Player
                       : p.engine == core::unit::Sampler || (e != core::kNoUnit && p.engine != e))
                return false;
            const int cat = soundRoleIndex(p.role) + 1;
            rowsCats_[(size_t)cat] = true;
            return cat_ == 0 || cat == cat_;
        });
        return rows_;
    }
    const int role = srole_ <= 0 ? 0 : (int)soundRoleAt(srole_ - 1);
    rows_.make(lib.count, [&](int i) {
        const SampleItem& it = lib.items[i];
        if (role && it.role != role) return false;
        rowsCats_[it.cat] = true;
        return cat_ == 0 || it.cat == cat_;
    });
    return rows_;
}

int BrowseMode::sampleRow(int i) const {
    const int row = rows().rowOf(i);
    return row < 0 ? 0 : row;
}

int BrowseMode::factoryKits() const { return kFactoryKitCount; }
const KitBank* BrowseMode::bank() const { return p_.card().kits(); }
int BrowseMode::allKits() const { return factoryKits() + (bank() ? bank()->count() : 0); }
int BrowseMode::groupOf(int k) const {
    if (k < factoryKits()) return kFactoryKits[k].group;
    const Kit& c = bank()->at(k - factoryKits());
    return c.group < kKitGroupCount ? c.group : 0;
}
int BrowseMode::kitsIn(int group) const {
    int n = 0;
    for (int k = 0, all = allKits(); k < all; ++k) n += groupOf(k) == group;
    return n;
}
// the named ones, then YOURS (0), which the KEEP row ends
static int groupAt(int place) { return (place + 1) % kKitGroupCount; }
static int placeOf(int group) { return (group + kKitGroupCount - 1) % kKitGroupCount; }
int BrowseMode::firstOf(int group) const {
    int row = 0;
    for (int p = 0; p < placeOf(group); ++p) row += kitsIn(groupAt(p));
    return row;
}
int BrowseMode::kitAt(int row) const {
    if (row < 0) return -1;
    const int n = allKits();
    for (int p = 0; p < kKitGroupCount; ++p)
        for (int k = 0; k < n; ++k)
            if (groupOf(k) == groupAt(p) && row-- == 0) return k;
    return row == 0 && bank() ? n : -1;
}
KitPlace BrowseMode::placeIn(int kit) const {
    KitPlace at;
    if (kit < 0) return at;
    const int n = allKits();
    at.group = kit < n ? groupOf(kit) : 0;   // 0: the KEEP row's
    for (int k = 0; k < n; ++k)
        if (groupOf(k) == at.group) {
            ++at.of;
            at.at += k <= kit;
        }
    return at;
}
int BrowseMode::rowOf(int kit) const {
    const KitPlace at = placeIn(kit);
    return firstOf(at.group) + at.at - 1;
}
// To the next group that has any; stays at the ends.
void BrowseMode::groupStep(int dir) {
    int p = placeOf(kitPlace(idx_).group);
    do p += dir;
    while (p >= 0 && p < kKitGroupCount && !kitsIn(groupAt(p)) && !(groupAt(p) == 0 && bank()));
    if (p < 0 || p >= kKitGroupCount) return;
    idx_ = firstOf(groupAt(p));
    ask_ = -1;
    p_.dirty();
}
const char* BrowseMode::kitName(int row) const {
    if (keepRow(row)) return keepName_;
    const int k = kitAt(row);
    return k < 0 ? nullptr : k < factoryKits() ? kFactoryKits[k].name : bank()->at(k - factoryKits()).name;
}
bool BrowseMode::keepRow(int row) const { return kits_ && bank() && row == allKits(); }
bool BrowseMode::kitOwn(int row) const { return kits_ && bank() && bank()->own(kitAt(row) - factoryKits()); }
void BrowseMode::keepNamed() {
    memset(keepName_, 0, sizeof(keepName_));
    Str<24> name, song;
    p_.songsName(song);
    name.add(song.c_str());
    // the song's second kit is a version of its own; the same name typed asks before it replaces
    for (int n = 2; bank() && bank()->find(name.c_str()) >= 0 && n <= cap::kKitBank + 1; ++n) {
        name.clear();
        Str<8> tail;
        tail.ch(' ').num(n);
        for (int i = 0; i < song.size() && i < (int)sizeof(keepName_) - 1 - tail.size(); ++i) name.ch(song.s[i]);
        name.add(tail.c_str());
    }
    strncpy(keepName_, name.c_str(), sizeof(keepName_) - 1);
    keepCur_ = 0;
}
bool BrowseMode::toKeep() {
    if (!kits_ || !bank()) return false;
    keepNamed();
    idx_ = allKits();
    ask_ = -1;
    p_.dirty();
    return true;
}

// Refused under a song's kit: the lanes hold its sounds.
void BrowseMode::keepKit() {
    const uint32_t now = p_.clock().nowMs();
    if (!keepName_[0]) {
        p_.say(Toast::KitNeedsName);
        return;
    }
    if (p_.transport().songKit.on) {
        p_.say(Toast::SongHasKit);
        return;
    }
    const KitBank* b = bank();
    const int has = b->find(keepName_);
    if (has >= 0 && !b->own(has)) {
        p_.say(Toast::KitNameTaken, keepName_);
        return;
    }
    if (has >= 0 && (ask_ != idx_ || (int32_t)(now - askUntil_) >= 0)) {
        ask_ = idx_;
        askUntil_ = now + kAskMs;
        p_.say(Toast::ReplaceAgain, keepName_);
        p_.dirty();
        return;
    }
    ask_ = -1;
    const uint32_t landed = p_.transport().soundsLanded();   // before its name is asked
    Str<24> song;
    p_.songsName(song);
    kitOf(p_.clean(), keepName_, kit_);   // without what the cards add: a kit that lands goes under them
    p_.card().busy(Toast::Saving);
    int at = -1;
    switch (p_.card().keepKit(kit_, at)) {
        case KitKept::Kept:
            p_.nameSong(song.c_str(), landed);
            hasGone_ = false;
            idx_ = rowOf(factoryKits() + at);
            p_.say(has >= 0 ? Toast::NameReplaced : Toast::KitKept, keepName_);
            keepNamed();
            break;
        case KitKept::Taken: p_.say(Toast::KitNameTaken, keepName_); break;
        case KitKept::Full: p_.say(Toast::KitsFull, cap::kKitBank); break;
        case KitKept::Failed: p_.say(p_.cardFailure()); break;
    }
    p_.dirty();
}

void BrowseMode::clearKit() {
    const uint32_t now = p_.clock().nowMs();
    const char* name = kitName(idx_);
    if (keepRow(idx_) || !name) {
        p_.say(Toast::NothingToClear);
        return;
    }
    if (!kitOwn(idx_)) {
        p_.say(Toast::KitStays, name);
        return;
    }
    if (ask_ != idx_ || (int32_t)(now - askUntil_) >= 0) {
        ask_ = idx_;
        askUntil_ = now + kAskMs;
        p_.say(Toast::TakeAgain, name);
        p_.dirty();
        return;
    }
    ask_ = -1;
    const int kit = kitAt(idx_), at = kit - factoryKits();
    gone_ = bank()->at(at);
    p_.card().busy(Toast::Deleting);
    if (!p_.card().dropKit(at)) {
        p_.say(p_.cardFailure());
        return;
    }
    hasGone_ = true;
    goneAt_ = p_.undoing().undos();
    goneIn_ = p_.undoing().opened();
    if (kitOn_ == kit) kitOn_ = -1;
    else if (kitOn_ > kit) --kitOn_;
    p_.say(Toast::KitDeleted, gone_.name);
    p_.dirty();
}

// A song has a sound's values, not its file: none loses anything.
void BrowseMode::clearOwn() {
    const uint32_t now = p_.clock().nowMs();
    const int id = item(idx_);
    if (id < 0) {
        p_.say(Toast::NothingToClear);
        return;
    }
    if (ask_ != id || (int32_t)(now - askUntil_) >= 0) {
        ask_ = id;
        askUntil_ = now + kAskMs;
        p_.say(Toast::TakeAgain, presetName(id));
        p_.dirty();
        return;
    }
    ask_ = -1;
    Str<24> name;
    name.add(presetName(id));
    p_.card().busy(Toast::Deleting);
    const PresetDrop r = presetDrop(id);
    if (r == PresetDrop::Gone) {
        ownGone_ = true;
        ownGoneAt_ = p_.undoing().newest();
        hasGone_ = false;
        heardN_ = 0;
        p_.say(Toast::KitDeleted, name.c_str());
    } else p_.say(r == PresetDrop::Unread ? Toast::PresetUnreadable : p_.cardFailure());
    p_.dirty();
}

bool BrowseMode::ownBack() {
    // something was done since, and UNDO is for that
    ownGone_ = ownGone_ && presetCanBack();   // the card has been out since
    if (!ownGone_ || ownGoneAt_ != p_.undoing().newest()) return false;
    p_.card().busy(Toast::Saving);
    const int id = presetBack();
    if (id < 0) {
        p_.say(p_.cardFailure());
        return true;
    }
    ownGone_ = false;
    show(id);
    p_.say(Toast::KitBack, presetName(id));
    p_.dirty();
    return true;
}

int BrowseMode::shownSample() {
    if (files_) return dig_.shown();
    if (kits_ || alts_ || !ofSamples()) return -1;
    const int it = item(idx_);
    return it == p_.laneSample(p_.curLaneIndex()) ? -1 : it;
}

bool BrowseMode::kitBack() {
    if (!hasGone_) return false;
    hasGone_ = false;
    // something was done since, and UNDO is for that
    if (goneAt_ != p_.undoing().undos() || goneIn_ != p_.undoing().opened()) return false;
    int at = -1;
    p_.card().busy(Toast::Saving);
    if (p_.card().keepKit(gone_, at) != KitKept::Kept) {
        hasGone_ = true;
        p_.say(p_.cardFailure());
        return true;
    }
    if (kits_) idx_ = rowOf(factoryKits() + at);
    p_.say(Toast::KitBack, gone_.name);
    p_.dirty();
    return true;
}
void BrowseMode::kitCalledOff() {
    if (alts_) altOn_ = altWas_;
    else kitOn_ = kitWas_;
}
bool BrowseMode::kitWaiting() const { return (kitOn_ >= 0 || altOn_ >= 0) && kitPending(p_.transport().kit); }

// The kit on the bar, one undo. Refused, saying why: a swap still waiting, a full landing queue.
void BrowseMode::loadKit() {
    const int row = idx_;
    if (keepRow(row)) {
        keepKit();
        return;
    }
    const char* name = kitName(row);
    if (!name) return;
    Transport& tp = p_.transport();
    if (tp.songKit.on) {
        p_.say(Toast::SongHasKit);
        return;
    }   // the lane's own sounds are away until the song stops
    if (kitPending(tp.kit)) {
        p_.say(Toast::KitLanding);
        return;
    }
    const int kit = kitAt(row);
    if (kit < factoryKits()) {
        if (!factoryKitInto(kFactoryKits[kit].id, kit_)) return;
    } else kit_ = bank()->at(kit - factoryKits());
    Project& pj = p_.project();
    Str<40> lab;
    lab.add("KIT ").add(name);
    p_.undoing().name(lab.c_str(), true);   // stopped, it is on at once, and takes locks in every Ground
    p_.undoing().lands(lab.c_str(), true);
    if (!tp.playing)
        for (int i = 0; i < kSounds; ++i)
            if (kitHas(kit_, i)) p_.rootFollows(i, kit_.sounds[i], true);
    const KitPost r = postKitSwap(pj, tp, p_.engine(), kit_, core::LandGrid::Bar);
    if (r != KitPost::Posted && r != KitPost::Landed) {
        p_.say(r == KitPost::Full ? Toast::TooManyWaiting : Toast::KitLanding);
        return;
    }
    if (r == KitPost::Posted) p_.kitPosted();
    kitWas_ = kitOn_;
    kitOn_ = kit;
    // the tags as they are once it lands; a factory kit's are its own
    for (int i = 0; i < kSounds; ++i) p_.undoing().beside.loaded[i] = pj.sounds[i].preset;
    p_.engine().wavesChanged();   // loads the banks its sounds play before the bar
    p_.say(r == KitPost::Landed ? Toast::NameOn : Toast::NameAtBar, name);
    p_.ensurePage();
}

int BrowseMode::altRole() const {
    const Sound& so = p_.project().sounds[p_.curSound()];
    return so.engine != core::kNoUnit && isSoundRole(so.role) ? so.role : 0;
}
const HotSound* BrowseMode::alt(int row) const {
    const HotSet* h = p_.card().hotSet();
    return h && altRole() ? h->at(altRole(), row) : nullptr;
}

// Puts `to` in the place of `s`. noinline: no whole Sound on the stack under what loadAlt calls (tools/stack_check.py).
__attribute__((noinline)) static void altOnto(Sound& s, const Sound& to) {
    const Sound was = s;   // the mix's values stay, but for LEVEL, which is the kit's
    s = to;
    s.slots = was.slots;   // a preset has no lane effects
    chokeOf(s) = (int16_t)chokeOf(was);
    memcpy(s.movers, was.movers, sizeof s.movers);
    bringMovers(s.movers, to.movers);
    for (int i = 0; i < cap::kColourParams; ++i)
        if (engines::colour::ofMix(i) && i != engines::colour::LEVEL) s.colour[i] = was.colour[i];
}

// The alternate on the lane on the bar, one undo; refused as a kit swap is. It lands as a kit swap that names the lane,
// with the project's own kit but for this lane's sound: no card read on its line, and other lanes' knobs turned while
// it waits stay turned.
void BrowseMode::loadAlt() {
    const HotSound* h = alt(idx_);
    if (!h) return;
    Transport& tp = p_.transport();
    if (tp.songKit.on) {
        p_.say(Toast::SongHasKit);
        return;
    }
    if (kitPending(tp.kit)) {
        p_.say(Toast::KitLanding);
        return;
    }
    Project& pj = p_.project();
    const int pi = p_.curSound();
    // without what the cards add, or they would add it twice, and without what TEMP holds
    kitOf(p_.clean(), pj.name, kit_);
    altOnto(kit_.sounds[pi], h->sound);
    const char* name = presetName(h->id);
    Str<40> lab;
    lab.add("SOUND ON LANE ").num(pi + 1);
    p_.undoing().name(lab.c_str(), true);
    p_.undoing().lands(lab.c_str(), true);
    const KitPost r = postKitSwap(pj, tp, p_.engine(), kit_, core::LandGrid::Bar, pi);
    if (r != KitPost::Posted && r != KitPost::Landed) {
        p_.say(r == KitPost::Full ? Toast::TooManyWaiting : Toast::KitLanding);
        return;
    }
    altWas_ = altOn_;
    altOn_ = idx_;
    p_.undoing().beside.loaded[pi] = (int16_t)h->id;
    p_.engine().wavesChanged();
    p_.say(r == KitPost::Landed ? Toast::NameOn : Toast::NameAtBar, name);
    p_.ensurePage();
}

int BrowseMode::count() const {
    if (files_) return dig_.count();
    if (alts_) {
        const HotSet* h = p_.card().hotSet();
        return h && altRole() ? h->count(altRole()) : 0;
    }
    if (kits_) return allKits() + (bank() ? 1 : 0);
    return rows().count();
}

int BrowseMode::item(int row) const {
    if (files_) return -1;
    if (kits_ || alts_) return row >= 0 && row < count() ? row : -1;
    if (yours_) return presetIdAt(rows().at(rows().count() - 1 - row));   // the newest first
    const int at = rows().at(row);
    return ofSamples() ? at : presetIdAt(at);
}

bool BrowseMode::sounds() const { return list() && !p_.isSamplerPart(p_.curSound()); }

void BrowseMode::hears(int id, uint32_t now) {
    heardAt_ = now;
    if (heardN_ && heard_[0] == id) return;
    if (heardN_ < kHeard) ++heardN_;
    for (int k = heardN_ - 1; k > 0; --k) heard_[k] = heard_[k - 1];
    heard_[0] = (int16_t)id;
}

const NearField& BrowseMode::field() const {
    const int now[3] = {sounds() ? eng_ : -1, sounds() ? cat_ : -1, (int)presetsStamp()};
    if (!memcmp(now, fieldOf_, sizeof now)) return field_;
    memcpy(fieldOf_, now, sizeof now);
    PresetRow p{};
    const auto bright = [&](int r) {
        p = presetRowAt(rows_.at(r));
        return (int)p.bright;
    };
    field_.build(sounds() ? count() : 0, bright, [&](int) { return (int)p.length; });
    return field_;
}

int BrowseMode::typeOf(UnitId engine) {
    for (int i = 0; i <= presetEngineCount(); ++i)
        if (typeAt(i) == engine) return i;
    return -1;
}

int BrowseMode::typeNow() const { return type_.at(typeOf(p_.sound().engine)); }

uint32_t BrowseMode::typeStamp() const {
    const Transport& tp = p_.transport();
    return p_.undoing().beside.mark * 31u + tp.soundsLanded();
}

uint32_t BrowseMode::visit(const Bind& b) const { return b.id == Instrument && p_.ps.knobKey ? type_.visit() : 0; }

bool BrowseMode::typeHere() const {
    if (p_.ps.mode != Mode::Sound) return p_.ps.mode == Mode::Browse && list();
    return SoundMode::onExcite(p_) && !p_.ps.lockOn;   // a step has no engine of its own
}

void BrowseMode::choosing() {
    const bool here = typeHere();
    if (type_.on()) {
        if (!here || typeOn_ != p_.ps.mode || typeLane_ != p_.curSound() || typeIs_ != p_.sound().engine ||
            typeIn_ != typeStamp()) {
            // UNDO: the list goes back to the lane's sound too
            if (here && typeIs_ != p_.sound().engine && p_.undoing().redos()) open();
            type_.end();
            away_ = false;
        } else if (type_.due(p_.clock().nowMs())) rest();
    }
    if (!here || !p_.ps.knobKey || type_.on()) return;
    type_.begin(0, Passed{});
    typeLane_ = (int8_t)p_.curSound();
    typeOn_ = p_.ps.mode;
    typeIs_ = p_.sound().engine;
    typeIn_ = typeStamp();
}

DBOY_COLD void BrowseMode::engineOf(Sound& s, const Sound& from) {
    Sound to = s;
    memcpy(&to, &from, offsetof(Sound, colour));
    to.colour[engines::colour::LOUD] = from.colour[engines::colour::LOUD];
    to.priority = s.priority;
    to.mute = s.mute;
    wire(to, wiredAs(s));
    s = to;
}

DBOY_COLD void BrowseMode::rest() {
    if (!type_.turning()) return;
    const UnitId to = typeAt(type_.land());
    p_.dirty();
    const int ln = typeLane_;
    Project& pj = p_.project();
    Sound& so = pj.sounds[ln];
    if (to == so.engine) return;
    if (p_.transport().songKit.on) {
        p_.say(Toast::SongHasKit);
        return;
    }
    int16_t& loaded = p_.undoing().beside.loaded[ln];
    if (!away_ || left_ != core::crc32(so.params, sizeof so.params)) {
        own_.sound = so;
        ownLoaded_ = loaded;
        for (int g = 0; g < cap::kGrounds; ++g)
            own_.head[g] = {pj.grounds[g].lanes[ln].root, pj.grounds[g].lanes[ln].gate};
        p_.heldLocks().clear();
        lost_ = p_.heldLocks().keep(pj, (LockLoss)1 << ln, 0);
    }
    const bool back = to == own_.sound.engine;
    Sound next = so;
    engineOf(next, own_.sound);   // from the lane's own each time: the stops passed leave no trace
    if (!back) p_.startOf(next, to);
    chokeOf(next) = chokeOf(so);
    p_.soundTurns(ln, to);
    {
        const AudioHold hold(p_.engine());   // the interrupt reads the engine, its values and the lane's head together
        laneSoundGoes(p_.transport(), ln);
        for (int g = 0; g < cap::kGrounds; ++g) {
            LaneHead& h = pj.grounds[g].lanes[ln];
            h.root = own_.head[g].root;
            h.gate = own_.head[g].gate;
        }
        engineOf(so, own_.sound);
        p_.rootFollows(ln, next, false);
        so = next;
    }
    const bool all = !back || p_.heldLocks().giveBack(pj, p_.engine(), 0);
    loaded = back ? ownLoaded_ : (int16_t)-1;
    away_ = !back;
    left_ = core::crc32(so.params, sizeof so.params);
    typeIs_ = to;
    const int voices = so.voices;
    const bool cut = !back && to != core::unit::Sampler && fitVoicesToBudget(pj, ln) < voices;
    p_.engine().wavesChanged();
    p_.undoing().more();
    p_.previewPending_ = -1;
    open();   // also ends a sound on trial (Ui::tick)
    if (typeOn_ == Mode::Sound) p_.ps.page = -1;   // EXCITE's first page
    p_.ensurePage();
    const char* const name = engineName(to);
    const bool lineOpens = !back && to == core::unit::Live && !pj.hears;   // PLAYS starts on ALWAYS
    if (!all) p_.say(Toast::PatternLocksFull);
    else if ((to == core::unit::Sampler || core::playsSample(to)) && !p_.samples().count)
        p_.say(Toast::NoSamplesOnCard);
    else if (!back && lost_) {
        p_.say(Toast::NameLocksLost, name, lost_);
        if (lineOpens) p_.toasts().then({Toast::LiveHowls});
        else if (cut) p_.toasts().then({Toast::VoicesCut, so.voices});
    } else if (lineOpens) p_.say(Toast::LiveHowls);
    else if (cut) p_.say(Toast::VoicesCut, so.voices);
    else p_.say(Toast::LaneNow, name, ln + 1);
}

void BrowseMode::fix() {
    choosing();
    if ((vary_ || varyOn_) && (p_.ps.mode != Mode::Browse || !list() || lane_ != p_.curSound())) {
        if (variesOwn()) p_.say(Toast::VaryNotKept);
        varyOver();
    }
    if (varyWaits_ && p_.previewPending_ < 0 && (int32_t)(p_.clock().nowMs() - varyAt_) >= 0) hearVaried();
    if (p_.ps.mode == Mode::Browse && lane_ != p_.curSound()) {
        lane_ = (int8_t)p_.curSound();
        const int was = heard(0), on = p_.trying_;
        if (was >= 0 && on >= 0 && p_.project().sounds[on].preset != was) p_.say(Toast::NameNotKept, presetName(was));
        if (alts_) {
            altOn_ = -1;
            idx_ = 0;
        } else if (list()) open();
    }
    if (files_) {
        if (p_.ps.mode == Mode::Browse) dig_.open();
        else dig_.shut();
        dig_.tick();
        return;
    }
    dig_.tick();
    const bool smp = p_.isSamplerPart(p_.curSound()), other = smp != smp_ && list();
    // counting reads the whole library, and every pass of the main loop comes here
    if (!other && p_.ps.mode != Mode::Browse) return;
    if (other) open();
    if (!kits_ && !alts_) cat_ = clampi(cat_, 0, catCount() - 1);
    int n = count();
    if (!n && cat_) {
        cat_ = 0;
        n = count();
    }
    idx_ = clampi(idx_, 0, n > 0 ? n - 1 : 0);
}

// FILE opens on the folder of the lane's sample (or the one its folder knob went to), on that sample. A synth lane's
// list opens on every engine's sounds for the lane's ROLE, at the one it plays if unchanged, else at the first.
void BrowseMode::open(bool kits) {
    if (kits) {
        open();
        setBank(-3);
        return;
    }
    varyOver();
    lane_ = (int8_t)p_.curSound();
    smp_ = p_.isSamplerPart(p_.curSound());
    cat_ = 0;
    idx_ = 0;
    eng_ = 0;
    asked_ = 0;
    srole_ = 0;
    kits_ = false;
    alts_ = false;
    yours_ = false;
    if (files_) dig_.shut();
    files_ = false;
    heardN_ = 0;
    fieldOf_[2] = -1;   // the hand starts on the sound, not where it left the field
    if (!smp_) {
        const int pi = p_.curSound(), on = p_.undoing().beside.loaded[pi];
        const uint8_t lane = p_.project().sounds[pi].role,
                      does = isSoundRole(lane) || on < 0 ? lane : (uint8_t)presetRole(on);
        for (int c = 1; c < catCount(); ++c)
            if ((uint8_t)soundRoleAt(c - 1) == does && any(c)) cat_ = asked_ = c;
        const Sound& so = p_.project().sounds[pi];
        const bool plays = on >= 0 && presetLoad(on) && soundIsPreset(so.engine, so.params, so.colour, so.movers, on);
        if (const int row = plays ? rows().rowOf(presetPlaceOf(on)) : -1; row >= 0) idx_ = row;
        return;
    }
    if (!p_.samples().count) return;
    const Panel::Pick p = p_.pickAt(p_.curLaneIndex(), -1);
    cat_ = asked_ = p_.browser().soundsFolder(p.lane, p.own);   // kept apart from the sound page's folder knob
    idx_ = sampleRow(p_.samples().items[p.own].cat != cat_ ? p_.browser().lastIn(cat_) : p.own);
}

void BrowseMode::catMove(int dir) {
    int to = cat_ + dir;   // passes over an empty category; ALL stays
    while (to > 0 && to < catCount() && !any(to)) to += dir;
    if (to < 0 || to >= catCount()) return;
    cat_ = asked_ = to;
    idx_ = 0;
    if (!ofSamples() || !p_.samples().count) return;
    Panel::Pick p = p_.pickAt(p_.curLaneIndex(), -1);
    const int now = p.own;
    p_.browser().setSoundsFolder(p.lane, cat_, now);   // not the sound page's, which names what the lane plays
    idx_ = sampleRow(cat_ && p_.samples().items[now].cat != cat_ ? p_.browser().lastIn(cat_) : now);
}

void BrowseMode::move(int dir) {
    if (files_) {
        dig_.move(dir);
        return;
    }
    const int to = idx_ + dir;
    if (to < 0 || to >= count()) {
        p_.say(to < 0 ? Toast::LineStart : Toast::LineEnd);
        return;
    }
    idx_ = to;
    p_.dirty();
    preview();
}

void BrowseMode::preview() {
    if (kits_ || alts_) return;
    const int it = item(idx_);
    if (it < 0) return;
    if (yours_ && (p_.isSamplerPart(p_.curSound()) || presetEngine(it) == core::unit::Sampler)) {
        // a synth lane tries only a synth's sound, a sampler lane a sampler's: what is left is heard by itself
        p_.previewPending_ = -1;
        heardN_ = 0;
        bool unread = false;
        const int sample = presetEngine(it) == core::unit::Sampler ? presetPlays(it, unread) : -1;
        if (sample < 0) return;
        triedAt_ = spot();
        p_.hearSoon(sample, it);
        return;
    }
    if (p_.isSamplerPart(p_.curSound())) {
        p_.browser().remember(it);
        triedAt_ = spot();
        p_.hearSoon(it);
        return;
    }
    varyOver();
    // once the knob settles the lane plays it, in the song too; the project changes only on OK (Ui::tick)
    p_.previewPending_ = it;
    p_.previewAt_ = p_.clock().nowMs() + SampleBrowser::kPreviewDelayMs;
}

// `other`: of another engine than the lane's. False: it can't be read, and nothing has changed. noinline: a Sound and
// the effects must not lie on the stack under what load calls (tools/stack_check.py).
__attribute__((noinline)) static bool presetToLane(Panel& p, int it, int pi, bool other, int varied, uint32_t seed) {
    Project& pj = p.project();
    Sound& so = pj.sounds[pi];
    Sound ns;
    FxSettings nf;
    // outside the hold: the audio is held only for the copy
    if (!presetSound(pj, pi, it, ns, nf)) return false;
    vary(ns.engine, ns.params, varied, seed);
    bool swaps = false;   // an amp goes or comes: the steps' locks of that slot go along, in every Ground
    for (int k = 0; k < cap::kLaneFx; ++k) swaps = swaps || so.slots.rec[k].effect != ns.slots.rec[k].effect;
    Str<40> lab;
    lab.add("PRESET ON LANE ").num(pi + 1);
    p.undoing().name(lab.c_str(), other || swaps || p.rootMoves(pi, ns));
    // the audio reads them all every block: they change together
    const AudioHold hold(p.engine());
    laneSoundGoes(p.transport(), pi);
    p.rootFollows(pi, ns, false);
    // drops the lane's locks of the old engine's values
    if (other) setEngine(pj, pi, presetEngine(it), engines::paramsOf);
    for (int k = 0; k < cap::kLaneFx; ++k) putLaneEffect(pj, pi, k, ns.slots.rec[k]);
    so = ns;
    pj.fx = nf;
    return true;
}

void BrowseMode::varyTurn(int to) {
    if (to == vary_) return;
    if (!vary_) {
        varyOf_ = (int16_t)(p_.previewPending_ >= 0 ? p_.previewPending_ : p_.trying_ == p_.curSound() ? heard(0) : -1);
        varySeed_ = core::mix32(varySeed_ + p_.clock().nowMs());
    }
    const uint32_t now = p_.clock().nowMs();
    // while it plays the sound follows the hand; stopped, its three notes wait until the hand rests
    if (!varyWaits_ || !p_.transport().playing) varyAt_ = now + SampleBrowser::kPreviewDelayMs;
    vary_ = (uint8_t)to;
    varyWaits_ = true;
    p_.dirty();
}

DBOY_COLD void BrowseMode::varySound(Sound& so, FxSettings& fx) const {
    const Project& pj = p_.project();
    if (varyOf_ < 0 || !presetSound(pj, p_.curSound(), varyOf_, so, fx)) {
        so = pj.sounds[p_.curSound()];
        fx = pj.fx;
    }
    vary(so.engine, so.params, vary_, varySeed_);
}

DBOY_COLD void BrowseMode::hearVaried() {
    varyWaits_ = false;
    if (!vary_ && varyOf_ < 0) {
        varyOver();
        return;
    }
    if (varyOf_ >= 0 && !presetLoad(varyOf_)) return;
    Sound so;
    FxSettings fx;
    varySound(so, fx);
    p_.previewer().trySound(p_.curSound(), so, fx);
    varyOn_ = varyOf_ < 0;
    p_.dirty();
}

void BrowseMode::keepVaried() {
    const int pi = p_.curSound();
    Str<40> lab;
    lab.add("VARY LANE ").num(pi + 1);
    p_.undoing().name(lab.c_str());
    {
        const AudioHold hold(p_.engine());
        laneSoundGoes(p_.transport(), pi);
        Sound& so = p_.project().sounds[pi];
        vary(so.engine, so.params, vary_, varySeed_);
    }
    varyOver();
    p_.say(Toast::VaryKept, pi + 1);
}

bool BrowseMode::tries() const {
    const int pi = p_.curSound();
    const auto has = [&](int id) {
        const Sound& s = p_.project().sounds[pi];
        return id >= 0 && p_.undoing().beside.loaded[pi] == id &&
            soundIsPreset(s.engine, s.params, s.colour, s.movers, id);
    };
    if (p_.isSamplerPart(pi)) {
        if (p_.browser().tries() != pi) return false;
        return yours_ ? !has(item(idx_)) : (files_ ? dig_.heard() : item(idx_)) != p_.laneSample(pi);
    }
    const int id = p_.previewPending_ >= 0 ? p_.previewPending_ : p_.trying_ == pi ? heard(0) : -1;
    return vary_ || (id >= 0 && !has(id));
}

// The trial is over, and the lane plays its own.
void BrowseMode::ownAgain() {
    const int pi = p_.curSound();
    const Sound& s = p_.project().sounds[pi];
    varyOver();
    p_.previewPending_ = -1;
    heardN_ = 0;   // Ui::tick gives the lane its sound back
    p_.say(Toast::ToLane,
           p_.isSamplerPart(pi) ? p_.samples().items[p_.laneSampleNow(pi)].name : soundName(s.engine, s.preset, s.role),
           pi + 1);
    p_.dirty();
}

// Without a word to the player. A preset's trial goes on as Ui::tick has it.
void BrowseMode::varyOver() {
    if (varyOn_) p_.previewer().previewOver();
    vary_ = 0;
    varyWaits_ = varyOn_ = false;
}

void BrowseMode::load() {
    const int it = item(idx_);
    if (it < 0) {
        p_.say(!ofSamples()              ? Toast::NoPresetsHere
                   : !p_.samples().count ? Toast::NoSamplesOnCard
                                         : Toast::ShiftForSynth);
        return;
    }
    if (p_.transport().songKit.on) {
        p_.say(Toast::SongHasKit);
        return;
    }
    if (variesOwn()) {
        keepVaried();
        return;
    }
    Project& pj = p_.project();
    if (ofSamples()) {
        const int li = p_.curLaneIndex();
        const int was = p_.laneSample(li);
        if (!p_.setLaneSample(li, it)) return;
        p_.sampleGivesRole(li, was);
        p_.say(Toast::ToLane, p_.samples().items[it].name, li + 1);
    } else {
        const int pi = p_.curSound();
        if (!presetLoad(it)) {
            p_.say(Toast::PresetUnreadable);
            return;
        }
        const Sound& so = pj.sounds[pi];
        const bool other = presetEngine(it) != so.engine;
        if (!presetToLane(p_, it, pi, other, vary_, varySeed_)) {
            p_.say(Toast::PresetUnreadable);
            return;
        }
        varyOver();
        p_.browser().tryOver();
        const bool trimmed = presetVoices(it) > 0 && fitVoicesToBudget(pj, pi) < presetVoices(it);
        p_.undoing().beside.loaded[pi] = (int16_t)it;
        p_.engine().wavesChanged();   // loads a bank it plays now, not at the next sweep
        if (other) p_.ensurePage();
        if (trimmed) p_.say(Toast::VoicesCut, so.voices);
        else p_.say(Toast::ToLane, presetName(it), pi + 1);
    }
    heardN_ = 0;
}

int BrowseMode::bankNow() const {
    return files_ ? -4 : kits_ ? -3 : alts_ ? -2 : yours_ ? -1 : p_.isSamplerPart(p_.curSound()) ? srole_ : eng_;
}

void BrowseMode::setBank(int to) {
    const bool smp = p_.isSamplerPart(p_.curSound());
    p_.toasts().turned();
    if (files_ && to != -4) dig_.shut();
    files_ = to == -4;
    kits_ = to == -3;
    alts_ = to == -2;
    yours_ = to == -1;
    ask_ = -1;
    if (files_) {
        dig_.open();
        return;
    }
    if (alts_) {
        altOn_ = -1;
        idx_ = 0;
        if (!count()) p_.say(Toast::NoAlternates);
        return;
    }
    if (kits_) {
        keepNamed();
        idx_ = kitOn_ >= 0 ? clampi(rowOf(kitOn_), 0, count() - 1) : 0;
        return;
    }
    if (yours_) {
        cat_ = idx_ = 0;
        return;
    }
    (smp ? srole_ : eng_) = to;   // back from YOURS: ALL
    cat_ = any(asked_) ? asked_ : 0;   // asked_ stays for the next stop that has it
    idx_ = 0;
}

void BrowseMode::bindings(Bind b[8]) const {
    setBind(b, 0, Bank);
    setBind(b, 1, Category);
    setBind(b, 2, BrowseLane);
    if (files_) {
        setBind(b, 1, FileFolder);
        for (int i = 0; i < 5; ++i) setBind(b, 3 + i, FileLetter + i);
        if (dig_.naming()) setBind(b, 2, FileChar);
        return;
    }
    setBind(b, 3, Instrument);
    setBind(b, 4, Scroll);
    setBind(b, 5, Scroll3);
    setBind(b, 6, sounds() ? Bright : BrowseOk);
    setBind(b, 7, sounds() ? (p_.ps.knobKey ? Vary : Length) : kits_ || alts_ || yours_ ? BrowsePreview : LaneRole);
}

constexpr char kMoreLeft[] = GLYPH_LEFT "FILES";   // ALL is not the knob's end

bool BrowseMode::describe(const Bind& bd, int, Cell& c) const {
    const int part = p_.curSound();
    if (isFile(bd)) {
        dig_.cell(fileKnob(bd), c);
        return true;
    }
    if (files_ && bd.id == Bank) {
        c.label.add(p_.isSamplerPart(part) ? "ROLE" : "ENGINE");
        c.value.add("FILES");
        return true;
    }
    if (alts_) switch (bd.id) {
            case Bank:
                c.label.add(p_.isSamplerPart(part) ? "ROLE" : "ENGINE");
                c.value.add("ALTERNATES");
                return true;
            case Category:
                c.label.add(p_.isSamplerPart(part) ? "KIND" : "ROLE");
                c.value.add(altRole() ? roleDesc((uint8_t)altRole()).name : "NONE");
                c.ro = true;
                return true;
            case BrowseLane:
                c.label.add("LANE");
                c.value.add("LANE ").num(p_.ps.sel + 1);
                c.col = kPartHex[part];
                return true;
            case BrowseOk:
                c.label.add(GLYPH_OK);
                c.value.add(p_.transport().playing ? "ON AT THE BAR" : "PUTS IT ON");
                c.ro = true;
                return true;
            case BrowsePreview:
                c.label.add("UNDO");
                c.value.add("RIGHT S");
                c.ro = true;
                return true;
            default: break;
        }
    if (kits_ && keepRow(idx_)) switch (bd.id) {
            case Category:
                c.label.add("CURSOR");
                c.value.num(keepCur_ + 1).ch('/').num((int)sizeof(keepName_) - 1);
                return true;
            case BrowseLane:
                c.label.add("CHARACTER");
                {
                    const char ch = keepName_[keepCur_];
                    c.value.add(ch && ch != ' ' ? Str<2>().ch(ch).c_str() : "SPACE");
                }
                return true;
            case Instrument:
                c.label.add("NAME");
                c.value.add(made_.made(keepName_) ? "MADE UP" : "THE SONG'S");
                return true;
            case BrowseOk:
                c.label.add(GLYPH_OK);
                c.value.add("KEEPS IT");
                c.ro = true;
                return true;
            case BrowsePreview:
                c.label.add(GLYPH_RING " + " GLYPH_OK);
                c.value.add("DELETES YOURS");
                c.ro = true;
                return true;
            default: break;
        }
    if (kits_) switch (bd.id) {
            case Bank:
                c.label.add(p_.isSamplerPart(part) ? "ROLE" : "ENGINE");
                c.value.add("KITS");
                return true;
            case Category:
                c.label.add("GROUP");
                c.value.add(kKitGroups[kitPlace(idx_).group]);
                return true;
            case BrowseLane:
                c.label.add("LANE");
                c.value.add("ALL");
                c.ro = true;
                return true;
            case BrowseOk:
                c.label.add(GLYPH_OK);
                c.value.add(p_.transport().playing ? "SWAPS AT BAR" : "SWAPS IT");
                c.ro = true;
                return true;
            case BrowsePreview:
                c.label.add("UNDO");
                c.value.add("RIGHT S");
                c.ro = true;
                return true;
            default: break;
        }
    switch (bd.id) {
        case BrowsePreview:
            c.label.add(GLYPH_RING " + " GLYPH_OK);
            c.value.add("DELETES IT");
            c.ro = true;
            return true;
        case Bank:
            if (yours_) {
                c.label.add(p_.isSamplerPart(part) ? "ROLE" : "ENGINE");
                c.value.add("YOURS");
                return true;
            }
            if (p_.isSamplerPart(part)) {
                c.label.add("ROLE");
                c.value.add(srole_ <= 0 ? "ALL" : roleDesc((uint8_t)soundRoleAt(srole_ - 1)).name);
                if (srole_ <= 0) c.tag.add(kMoreLeft);
                return true;
            }
            c.label.add("ENGINE");
            if (eng_ <= 0) c.tag.add(kMoreLeft);
            c.value.add(eng_ <= 0 ? "ALL" : engineName(engineFilter()));
            return true;
        case Category:
            c.label.add(ofSamples()                  ? "CATEGORY"
                            : p_.isSamplerPart(part) ? "KIND"   // ROLE is the knob before it
                                                     : "ROLE");
            c.value.add(catName(cat_));
            return true;
        case BrowseLane:
            c.label.add("LANE");
            c.value.add("LANE ").num(p_.ps.sel + 1);
            c.col = kPartHex[part];
            return true;
        case Instrument:
            typeCell(c);
            if (kits_ || alts_) c.ro = true;
            else {
                c.tag.add(GLYPH_KNOB);
                c.costTag = true;
            }
            return true;
        case Scroll:
            c.label.add("SCROLL");
            c.value.num(count() ? idx_ + 1 : 0).ch('/').num(count());
            return true;
        case Scroll3:
            c.label.add("SCROLL x3");
            c.value.num(count() ? idx_ + 1 : 0).ch('/').num(count());
            return true;
        case BrowseOk:
            c.label.add(GLYPH_OK);
            c.value.add("LOADS IT");
            c.ro = true;
            return true;
        case Vary:
            c.label.add("VARY");
            c.value.num(vary_ * 100 / kVaryFull).ch('%');
            return true;
        case LaneRole:
            c.label.add("LANE ROLE");
            c.value.add(roleDesc(p_.sound().role).name);
            return true;
        case Bright:
        case Length: {
            c.label.add(bd.id == Bright ? "BRIGHT" : "LENGTH");
            const NearField& f = field();
            const int k = f.find(idx_);
            if (k < 0) {
                c.value.add("-");
                return true;
            }
            c.value.num(f.placeIn(bd.id == Bright ? f.at(k).x : f.at(k).y) + 1).ch('/').num(f.count());
            return true;
        }
        default: return false;
    }
}

void BrowseMode::typeCell(Cell& c) const {
    c.label.add("TYPE");
    if (const int at = typeNow(); at >= 0) c.value.add(engineName(typeAt(at)));
    else c.value.add(p_.sound().engine == core::kNoUnit ? "NONE" : "?");
}

bool BrowseMode::typeTurn(int way) {
    if (p_.transport().songKit.on) {
        p_.say(Toast::SongHasKit);
        return true;
    }
    if (!p_.ps.knobKey) {
        p_.say(Toast::ShiftChangesInstrument);
        return true;
    }
    const int from = typeNow(), to = clampi(from + way, 0, presetEngineCount());
    if (to != from) type_.turn(to, p_.clock().nowMs());
    return true;
}

bool BrowseMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d);
    if (isFile(bd)) {
        dig_.turn(fileKnob(bd), bd.id == FileChar ? d : sg);
        return true;
    }
    switch (bd.id) {
        case Bank: {
            const int was = bankNow();
            const int to =
                clampi(was + sg, -4, p_.isSamplerPart(p_.curSound()) ? soundRoleCount() : presetEngineCount());
            if (to != was) setBank(to);
            return true;
        }
        case Category:
            if (kits_ && keepRow(idx_)) keepCur_ = (uint8_t)clampi(keepCur_ + sg, 0, (int)sizeof(keepName_) - 2);
            else if (kits_) groupStep(sg);
            else if (!alts_) catMove(sg);
            return true;
        case BrowseLane:
            if (kits_ && keepRow(idx_)) {
                int n = (int)strnlen(keepName_, sizeof(keepName_) - 1);
                while (n <= keepCur_) keepName_[n++] = ' ';
                keepName_[keepCur_] = nameChar(keepName_[keepCur_], d);
                while (n > 0 && keepName_[n - 1] == ' ') --n;
                memset(keepName_ + n, 0, sizeof(keepName_) - (size_t)n);
                ask_ = -1;
                return true;
            }
            if (kits_) return true;
            p_.selectLane(clampi(p_.ps.sel + sg, 0, kLanes - 1));
            fix();
            return true;
        case Instrument:
            if (kits_ && keepRow(idx_)) {
                made_.turn(
                    keepName_, sizeof(keepName_), projectMark(p_.clean()), sg,
                    [&](uint32_t at, int step, Str<24>& out) { return nextName(p_.cardSlots(), at, step, out); });
                ask_ = -1;
                return true;
            }
            return kits_ || alts_ || typeTurn(sg);
        case Scroll:
            idx_ = clampi(idx_ + sg, 0, count() > 0 ? count() - 1 : 0);
            preview();
            return true;
        case Scroll3:
            idx_ = clampi(idx_ + 3 * sg, 0, count() > 0 ? count() - 1 : 0);
            preview();
            return true;
        case LaneRole: {
            const int to = clampi(soundRoleIndex(p_.sound().role) + sg, -1, soundRoleCount() - 1);
            type_.end();
            away_ = false;
            p_.giveRole(p_.curSound(), to < 0 ? 0 : (uint8_t)soundRoleAt(to));
            return true;
        }
        case Vary: varyTurn(clampi(vary_ + d, 0, kVaryFull)); return true;
        case Bright:
        case Length: {
            field();
            const int to = field_.step(idx_, bd.id == Bright ? NearField::Bright : NearField::Length, sg);
            if (to != idx_) {
                idx_ = to;
                preview();
            }
            return true;
        }
        default: return false;
    }
}

bool BrowseMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case FileScroll:
        case FileScroll3: return dig_.place(value, lo, hi);
        case Bank:
            value = bankNow();
            lo = -4;
            hi = p_.isSamplerPart(p_.curSound()) ? soundRoleCount() : presetEngineCount();
            return true;
        case Category:
            if (kits_ || alts_) return false;
            value = cat_;
            lo = 0;
            hi = catCount() - 1;
            return true;
        case BrowseLane:
            if (kits_) return false;
            value = p_.ps.sel;
            lo = 0;
            hi = kLanes - 1;
            return true;
        case Instrument:
            value = typeNow();
            lo = 0;
            hi = presetEngineCount();
            return value >= 0;
        case LaneRole:
            value = soundRoleIndex(p_.sound().role);
            lo = -1;
            hi = soundRoleCount() - 1;
            return true;
        case Scroll:
        case Scroll3:
            value = idx_;
            lo = 0;
            hi = count() > 0 ? count() - 1 : 0;
            return true;
        case Vary:
            value = vary_;
            lo = 0;
            hi = kVaryFull;
            return true;
        case Bright:
        case Length: {
            const int k = field().find(idx_);
            if (k < 0) return false;
            value = bd.id == Bright ? field_.at(k).x : field_.at(k).y;
            lo = 0;
            hi = NearField::kSpan;
            return true;
        }
        default: return false;
    }
}

bool BrowseMode::key(Key k) {
    if (k == viewOf(Place::File).key && !kits_) {
        p_.goBack();
        return true;
    }
    switch (k) {
        case Key::Left: move(-1); return true;
        case Key::Right: move(1); return true;
        case Key::Ok:
            if (files_) dig_.press();
            else if (alts_) loadAlt();
            else if (kits_) loadKit();
            else load();
            return true;
        case Key::Clear:
            if (files_) dig_.clear();
            else if (kits_) clearKit();
            else if (yours_) clearOwn();
            else return false;
            return true;
        case Key::Copy:
            if (files_) dig_.lift();
            return files_;
        case Key::Paste:
            if (files_) dig_.paste();
            return files_;
        case Key::SongK: {
            // UNDO with a sound on trial ends the trial alone
            const bool tried = !p_.ps.shift && tries();
            p_.browser().tryOver();
            if (p_.ps.shift) return false;
            if ((kits_ && kitBack()) || (files_ && dig_.back()) || (yours_ && ownBack())) return true;
            if (tried) ownAgain();
            return tried;
        }
        default: return false;
    }
}

}   // namespace app
