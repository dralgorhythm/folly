#include "core/capacity/Kits.h"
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
#include "app/modes/Views.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"
#include "audio/Sounds.h"
#include "app/Staged.h"

namespace app {


// A synth lane's list: every engine's presets, filtered by ENGINE (0 ALL, then presetEngineAt) and ROLE (the category knob: 0 ALL, then the
// sound roles); a sampler lane's: its samples by ROLE (the ENGINE knob's place: the card's tags, or the folder's name) and folder.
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

bool BrowseMode::any(int cat) const {
    if (p_.isSamplerPart(p_.curSound())) {
        for (int i = 0; i < p_.samples().count; ++i) if (sampleIn(i, cat)) return true;
        return false;
    }
    const UnitId e = engineFilter();
    for (int k = 0; k < presetCount(); ++k) {
        const int id = presetIdAt(k);
        if ((e == core::kNoUnit || presetEngine(id) == e) && (cat == 0 || presetRole(id) == (int)soundRoleAt(cat - 1))) return true;
    }
    return false;
}

void BrowseMode::show(int id) {
    if (!listed(id)) eng_ = cat_ = asked_ = 0;
    for (int i = 0, n = count(); i < n; ++i)
        if (item(i) == id) { idx_ = i; return; }
}

void BrowseMode::emptyLine(Text& why, Text& todo) const {
    if (alts_) { why.add("NO ALTERNATES FOR THIS LANE"); todo.add("TURN THE FIRST KNOB RIGHT"); return; }
    if (!p_.isSamplerPart(p_.curSound())) { why.add("NO SOUNDS HERE"); return; }
    if (!p_.samples().count) { why.add("NO SAMPLES ON CARD"); todo.add("PUT WAV FILES ON IT"); return; }
    why.add("NO ").add(roleDesc((uint8_t)role()).name).add(" SAMPLES");   // (a role the card has none of, as a lead, which is a synth's: for any other CATEGORY goes to ALL)
    todo.add(GLYPH_KNOB).add(" + TYPE MAKES IT A SYNTH LANE");
}

bool BrowseMode::sampleIn(int i, int cat) const {
    const SampleItem& it = p_.samples().items[i];
    return (cat == 0 || it.cat == cat) && (srole_ <= 0 || it.role == (uint8_t)soundRoleAt(srole_ - 1));
}

int BrowseMode::sampleRow(int i) const {
    if (i < 0) return 0;
    if (srole_ <= 0) return cat_ == 0 ? i : p_.samples().catPlace(i);
    int n = 0;
    for (int k = 0; k < p_.samples().count; ++k)
        if (sampleIn(k, cat_)) { if (k == i) return n; ++n; }
    return 0;
}

// ---- KITS: the factory's (flash), then the card's (the bank read at start-up)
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
// The groups in the order they stand: those with a name of ours, then YOURS (0), which the KEEP row ends.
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
        for (int k = 0; k < n; ++k) if (groupOf(k) == groupAt(p) && row-- == 0) return k;
    return row == 0 && bank() ? n : -1;
}
KitPlace BrowseMode::placeIn(int kit) const {
    KitPlace at;
    if (kit < 0) return at;
    const int n = allKits();
    at.group = kit < n ? groupOf(kit) : 0;   // (the KEEP row's)
    for (int k = 0; k < n; ++k) if (groupOf(k) == at.group) { ++at.of; at.at += k <= kit; }
    return at;
}
int BrowseMode::rowOf(int kit) const {
    const KitPlace at = placeIn(kit);
    return firstOf(at.group) + at.at - 1;
}
// GROUP: the first kit of the next group that has any (YOURS always has its KEEP row); past the ends it stays.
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
    strncpy(keepName_, p_.project().name, sizeof(keepName_) - 1);
    keepCur_ = 0;
}

// The song's sounds and effects as a kit on the card, under the name on the row. Not while a song's kit is on: the lanes hold its sounds then.
void BrowseMode::keepKit() {
    const uint32_t now = p_.clock().nowMs();
    if (!keepName_[0]) { p_.say(Toast::KitNeedsName); return; }
    if (p_.transport().songKit.on) { p_.say(Toast::SongHasKit); return; }
    const KitBank* b = bank();
    const int has = b->find(keepName_);
    if (has >= 0 && !b->own(has)) { p_.say(Toast::KitNameTaken, keepName_); return; }
    if (has >= 0 && (ask_ != idx_ || (int32_t)(now - askUntil_) >= 0)) {   // their own kit of that name goes: the press again
        ask_ = idx_;
        askUntil_ = now + kAskMs;
        p_.say(Toast::ReplaceAgain, keepName_);
        p_.dirty();
        return;
    }
    ask_ = -1;
    kitOf(p_.clean(), keepName_, kit_);   // (without what the cards add, as a kit that lands is laid under them)
    p_.card().busy(Toast::Saving);
    int at = -1;
    switch (p_.card().keepKit(kit_, at)) {
        case KitKept::Kept:
            hasGone_ = false;
            idx_ = rowOf(factoryKits() + at);   // the cursor on it: there it is
            p_.say(has >= 0 ? Toast::NameReplaced : Toast::KitKept, keepName_);
            keepNamed();
            break;
        case KitKept::Taken: p_.say(Toast::KitNameTaken, keepName_); break;
        case KitKept::Full: p_.say(Toast::KitsFull, cap::kKitBank); break;
        case KitKept::Failed: p_.say(p_.cardFailure()); break;
    }
    p_.dirty();
}

// The small ring on KITS. It never reaches the lane (Ui::clearKey), whatever the row: a list of kits is on show, not a lane.
void BrowseMode::clearKit() {
    const uint32_t now = p_.clock().nowMs();
    const char* name = kitName(idx_);
    if (keepRow(idx_) || !name) { p_.say(Toast::NothingToClear); return; }
    if (!kitOwn(idx_)) { p_.say(Toast::KitStays, name); return; }
    if (ask_ != idx_ || (int32_t)(now - askUntil_) >= 0) {
        ask_ = idx_;
        askUntil_ = now + kAskMs;
        p_.say(Toast::DeleteAgain, name);
        p_.dirty();
        return;
    }
    ask_ = -1;
    const int kit = kitAt(idx_), at = kit - factoryKits();
    gone_ = bank()->at(at);
    p_.card().busy(Toast::Deleting);
    if (!p_.card().dropKit(at)) { p_.say(p_.cardFailure()); return; }
    hasGone_ = true;
    goneAt_ = p_.undoing().undos();
    goneIn_ = p_.undoing().opened();
    if (kitOn_ == kit) kitOn_ = -1;   // (what it put on the lanes stays: the song has its sounds)
    else if (kitOn_ > kit) --kitOn_;
    p_.say(Toast::KitDeleted, gone_.name);
    p_.dirty();
}

bool BrowseMode::kitBack() {
    if (!hasGone_) return false;
    hasGone_ = false;
    if (goneAt_ != p_.undoing().undos() || goneIn_ != p_.undoing().opened()) return false;   // something was done since: UNDO is that thing's
    int at = -1;
    p_.card().busy(Toast::Saving);
    if (p_.card().keepKit(gone_, at) != KitKept::Kept) { hasGone_ = true; p_.say(p_.cardFailure()); return true; }   // (it can be tried again)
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

// OK: the kit on the bar (now: at the next step), one undo. Refused, saying why: a swap still waiting, a full landing queue.
void BrowseMode::loadKit(bool now) {
    const int row = idx_;
    if (keepRow(row)) { keepKit(); return; }
    const char* name = kitName(row);
    if (!name) return;
    Transport& tp = p_.transport();
    if (tp.songKit.on) { p_.say(Toast::SongHasKit); return; }   // (the lane's own sounds are at home until the song stops)
    if (kitPending(tp.kit)) { p_.say(Toast::KitLanding); return; }
    const int kit = kitAt(row);
    if (kit < factoryKits()) {
        if (!factoryKitInto(kFactoryKits[kit].id, kit_)) return;
    } else kit_ = bank()->at(kit - factoryKits());
    Project& pj = p_.project();
    Str<40> lab;
    lab.add("KIT ").add(name);
    p_.undoing().name(lab.c_str(), true);    // (stopped, it is on at once: the locks of the engines that go, in every Ground)
    p_.undoing().lands(lab.c_str(), true);
    if (!tp.playing) for (int i = 0; i < kSounds; ++i) if (kitHas(kit_, i)) p_.rootFollows(i, kit_.sounds[i], true);   // (a song just begun: its lanes play where the kit's sounds do)
    const KitPost r = postKitSwap(pj, tp, p_.engine(), kit_, now ? core::LandGrid::Step : core::LandGrid::Bar);
    if (r != KitPost::Posted && r != KitPost::Landed) {
        p_.say(r == KitPost::Full ? Toast::TooManyWaiting : Toast::KitLanding);
        return;
    }
#if DBOY_FINDS
    if (r == KitPost::Posted) p_.kitPosted();
#endif
    kitWas_ = kitOn_;
    kitOn_ = kit;
    for (int i = 0; i < kSounds; ++i) p_.undoing().beside.loaded[i] = pj.sounds[i].preset;   // (the preset tags follow once it lands; a factory kit's are its own)
    p_.engine().wavesChanged();   // the banks its sounds play, loaded before the bar
    p_.say(r == KitPost::Landed ? Toast::NameOn : now ? Toast::NameNow : Toast::NameAtBar, name);
    p_.ensurePage();
}

// ---- ALTERNATES: the hot set's sounds for the lane's role (app/HotSet.h)
int BrowseMode::altRole() const {
    const Sound& so = p_.project().sounds[p_.curSound()];
    return so.engine != core::kNoUnit && isSoundRole(so.role) ? so.role : 0;
}
const HotSound* BrowseMode::alt(int row) const {
    const HotSet* h = p_.card().hotSet();
    return h && altRole() ? h->at(altRole(), row) : nullptr;
}

// OK: the alternate on the lane on the bar (now: at the next step), one undo; refused as a kit swap is. The landing is a kit swap whose kit is the
// project's own with this lane's sound replaced, and the landing names the lane: it changes on its line with no card read, and what the hand
// turns on the other lanes and the effects while it waits stays turned.
void BrowseMode::loadAlt(bool now) {
    const HotSound* h = alt(idx_);
    if (!h) return;
    Transport& tp = p_.transport();
    if (tp.songKit.on) { p_.say(Toast::SongHasKit); return; }   // (the lane's own sounds are at home until the song stops)
    if (kitPending(tp.kit)) { p_.say(Toast::KitLanding); return; }
    Project& pj = p_.project();
    const int pi = p_.curSound();
    kitOf(p_.clean(), pj.name, kit_);   // (without what the cards add, or they would add it twice, and without what TEMP holds)
    Sound& s = kit_.sounds[pi];
    const Sound was = s;   // (what is the mix's stays, as a preset load keeps it; LEVEL is the kit's)
    Mover movers[cap::kMovers];
    memcpy(movers, s.movers, sizeof movers);
    bringMovers(movers, h->sound.movers);
    const fx::lane::Settings own = s.slots;
    s = h->sound;
    s.slots = own;   // (a preset has no effects of the lane's own: the lane keeps what it holds)
    memcpy(s.movers, movers, sizeof movers);
    for (int i = 0; i < cap::kColourParams; ++i) if (engines::colour::ofMix(i) && i != engines::colour::LEVEL) s.colour[i] = was.colour[i];
    const char* name = presetName(h->id);
    Str<40> lab;
    lab.add("SOUND ON LANE ").num(pi + 1);
    p_.undoing().name(lab.c_str(), true);    // (stopped, it is on at once: the locks of the engines that go, in every Ground)
    p_.undoing().lands(lab.c_str(), true);
    const KitPost r = postKitSwap(pj, tp, p_.engine(), kit_, now ? core::LandGrid::Step : core::LandGrid::Bar, pi);
    if (r != KitPost::Posted && r != KitPost::Landed) {
        p_.say(r == KitPost::Full ? Toast::TooManyWaiting : Toast::KitLanding);
        return;
    }
    altWas_ = altOn_;
    altOn_ = idx_;
    p_.undoing().beside.loaded[pi] = (int16_t)h->id;
    p_.engine().wavesChanged();
    p_.say(r == KitPost::Landed ? Toast::NameOn : now ? Toast::NameNow : Toast::NameAtBar, name);
    p_.ensurePage();
}

int BrowseMode::count() const {
    int n = 0;
    if (alts_) { const HotSet* h = p_.card().hotSet(); return h && altRole() ? h->count(altRole()) : 0; }
    if (kits_) return allKits() + (bank() ? 1 : 0);   // (with a bank: and the KEEP row)
    if (p_.isSamplerPart(p_.curSound())) {
        if (srole_ <= 0) return p_.samples().catSize(cat_);
        for (int i = 0; i < p_.samples().count; ++i) n += sampleIn(i, cat_);
        return n;
    }
    for (int k = 0; k < presetCount(); ++k) n += listed(presetIdAt(k));
    return n;
}

int BrowseMode::item(int row) const {
    int n = 0;
    if (kits_ || alts_) return row >= 0 && row < count() ? row : -1;
    if (p_.isSamplerPart(p_.curSound())) {
        for (int i = 0; i < p_.samples().count; ++i)
            if (sampleIn(i, cat_)) { if (n == row) return i; ++n; }
    } else {
        for (int k = 0; k < presetCount(); ++k) {
            const int id = presetIdAt(k);
            if (listed(id)) { if (n == row) return id; ++n; }
        }
    }
    return -1;
}

bool BrowseMode::sounds() const { return !kits_ && !alts_ && !p_.isSamplerPart(p_.curSound()); }

void BrowseMode::hears(int id, uint32_t now) {
    heardAt_ = now;
    if (heardN_ && heard_[0] == id) return;
    if (heardN_ < kHeard) ++heardN_;
    for (int k = heardN_ - 1; k > 0; --k) heard_[k] = heard_[k - 1];
    heard_[0] = (int16_t)id;
}

const NearField& BrowseMode::field() const {
    const int now[3] = {sounds() ? eng_ : -1, sounds() ? cat_ : -1, presetCount()};   // count-ok: fieldOf_
    if (!memcmp(now, fieldOf_, sizeof now)) return field_;
    memcpy(fieldOf_, now, sizeof now);
    int id = -1, k = 0, row = -1;   // (build asks for the rows in order: one walk over the presets, not one a row)
    const auto bright = [&](int r) {
        for (; row < r; ++k) if (listed(presetIdAt(k))) { id = presetIdAt(k); ++row; }
        return presetBright(id);
    };
    field_.build(sounds() ? count() : 0, bright, [&](int) { return presetLength(id); });
    return field_;
}

void BrowseMode::fix() {
    const bool smp = p_.isSamplerPart(p_.curSound()), other = smp != smp_ && !kits_ && !alts_;   // presets and samples have other categories (KITS and ALTERNATES are every lane's)
    if (!other && p_.ps.mode != Mode::Browse) return;   // (every pass of the main loop asks, and to count is to read the whole library)
    if (other) open();
    if (!kits_ && !alts_) cat_ = clampi(cat_, 0, catCount() - 1);
    int n = count();
    if (!n && cat_) { cat_ = 0; n = count(); }   // (a folder whose last sample has gone)
    idx_ = clampi(idx_, 0, n > 0 ? n - 1 : 0);
}

// FILE opens where the sample knobs are: the folder of the lane's sample (or the one its folder knob went to), on that sample. A synth lane's list
// opens on every engine's sounds for the job the lane does (its ROLE), on the one it plays when that is among them and the lane
// has not changed it since, else on the first.
void BrowseMode::open() {
    smp_ = p_.isSamplerPart(p_.curSound());
    cat_ = 0;
    idx_ = 0;
    eng_ = 0;
    asked_ = 0;
    srole_ = 0;
    kits_ = false;
    alts_ = false;
    heardN_ = 0;
    fieldOf_[2] = -1;   // (count-ok: the presets may be another card's)
    if (!smp_) {
        const int pi = p_.curSound(), on = p_.undoing().beside.loaded[pi];
        const uint8_t lane = p_.project().sounds[pi].role, does = isSoundRole(lane) || on < 0 ? lane : (uint8_t)presetRole(on);
        for (int c = 1; c < catCount(); ++c)
            if ((uint8_t)soundRoleAt(c - 1) == does && any(c)) cat_ = asked_ = c;
        const Sound& so = p_.project().sounds[pi];
        const bool plays = on >= 0 && presetLoad(on) && soundIsPreset(so.engine, so.params, so.colour, so.movers, on);   // (a card preset is read to compare)
        for (int i = 0, n = plays ? count() : 0; i < n; ++i)
            if (item(i) == on) { idx_ = i; break; }
        return;
    }
    if (!p_.samples().count) return;
    const Panel::Pick p = p_.pickAt(p_.curLaneIndex(), -1);
    cat_ = asked_ = p_.browser().folder(p);
    idx_ = sampleRow(p_.browser().moved(p) ? p_.browser().shown(p) : p.own);
}

void BrowseMode::catMove(int dir) {
    int to = cat_ + dir;   // (a role this engine has no sound for, or a folder with no sample of the role, is passed over; ALL stays)
    while (to > 0 && to < catCount() && !any(to)) to += dir;
    if (to < 0 || to >= catCount()) return;
    cat_ = asked_ = to;
    idx_ = 0;
    if (!p_.isSamplerPart(p_.curSound())) return;
    if (!p_.samples().count) return;
    Panel::Pick p = p_.pickAt(p_.curLaneIndex(), -1);
    const int now = p.own;
    if (cat_ == 0) { p_.browser().clearLaneFolder(p.lane); idx_ = sampleRow(now); return; }
    p_.browser().setLaneFolder(p.lane, cat_, now);   // the same memory as the sample knobs' folder knob
    idx_ = sampleRow(p_.browser().moved(p) ? p_.browser().shown(p) : now);
}

void BrowseMode::catStep(int dir) {
    if (kits_ || alts_) return;
    catMove(dir);
    p_.say(Toast::Name, catName(cat_));
}

void BrowseMode::move(int dir) {
    const int n = count();
    idx_ = clampi(idx_ + dir, 0, n > 0 ? n - 1 : 0);
    p_.dirty();
    preview();
}

void BrowseMode::preview() {
    if (kits_ || alts_) return;   // (a kit or an alternate is heard by putting it on: OK)
    const int it = item(idx_);
    if (it < 0) return;
    if (p_.isSamplerPart(p_.curSound())) {
        p_.browser().remember(it);
        if (const ToastMsg why = p_.browser().auditionSoon(it)) p_.say(why);
        return;
    }
    // a synth preset: once the knob settles the lane plays it, in the song too (the project is not changed until OK: Ui::tick)
    p_.previewPending_ = it;
    p_.previewAt_ = p_.clock().nowMs() + SampleBrowser::kPreviewDelayMs;
}

// OK: the preset on the part, or the sample on the lane; then back to where the player came from
void BrowseMode::load() {
    const int it = item(idx_);
    if (it < 0) { p_.say(!p_.isSamplerPart(p_.curSound()) ? Toast::NoPresetsHere : !p_.samples().count ? Toast::NoSamplesOnCard : Toast::ShiftForSynth); return; }
    if (p_.transport().songKit.on) { p_.say(Toast::SongHasKit); return; }
    Project& pj = p_.project();
    if (p_.isSamplerPart(p_.curSound())) {
        const int li = p_.curLaneIndex();
        const int was = p_.laneSample(li);
        p_.setLaneSample(li, it);
        p_.sampleGivesRole(li, was);
        p_.say(Toast::ToLane, p_.samples().items[it].name, li + 1);
    } else {
        const int pi = p_.curSound();
        if (!presetLoad(it)) { p_.say(Toast::PresetUnreadable); return; }   // from the card: nothing has changed
        Sound& so = pj.sounds[pi];
        const UnitId to = presetEngine(it);
        const bool other = to != so.engine;   // a preset of another engine makes the lane that engine (one undo brings the old sound back)
        Str<40> lab;
        lab.add("PRESET ON LANE ").num(pi + 1);
        Sound ns;
        FxSettings nf;
        if (!presetSound(pj, pi, it, ns, nf)) { p_.say(Toast::PresetUnreadable); return; }   // worked out outside the hold: the audio is held only for the copy
        bool swaps = false;   // the old sound's amp goes, or this one brings one: the steps' locks of that slot go along, in every Ground
        for (int k = 0; k < cap::kLaneFx; ++k) swaps = swaps || so.slots.rec[k].effect != ns.slots.rec[k].effect;
        p_.undoing().name(lab.c_str(), other || swaps || p_.rootMoves(pi, ns));
        {   // the engine, its values, COLOUR, the sends and the amp change together (the audio reads them every block)
            const AudioHold hold(p_.engine());
            laneSoundGoes(p_.transport(), pi);
            p_.rootFollows(pi, ns, false);
            if (other) v10::setEngine(pj, pi, to, engines::paramsOf);   // (the lane's locks of the old engine's values go, as switching engines does)
            for (int k = 0; k < cap::kLaneFx; ++k) putLaneEffect(pj, pi, k, ns.slots.rec[k]);
            so = ns;
            pj.fx = nf;
        }
        const bool trimmed = presetVoices(it) > 0 && fitVoicesToBudget(pj, pi) < presetVoices(it);   // as many as it and its effects fit in the CPU budget
        p_.undoing().beside.loaded[pi] = (int16_t)it;
        p_.engine().wavesChanged();   // a bank it plays is loaded now, not at the next sweep
        if (other) p_.ensurePage();
        if (trimmed) p_.say(Toast::VoicesCut, so.voices);   // (the effects need the CPU: that matters more than the name)
        else p_.say(Toast::ToLane, presetName(it), pi + 1);
    }
    p_.goBack();   // loading returns you to where you came from
}

void BrowseMode::setBank(int to) {
    const bool smp = p_.isSamplerPart(p_.curSound());
    kits_ = to == -2;
    alts_ = to == -1;
    if (alts_) { altOn_ = -1; idx_ = 0; if (!count()) p_.say(Toast::NoAlternates); return; }   // (no kit, a lane with no role, or a kit that names none)
    if (kits_) { keepNamed(); ask_ = -1; idx_ = kitOn_ >= 0 ? clampi(rowOf(kitOn_), 0, count() - 1) : 0; return; }
    (smp ? srole_ : eng_) = to;   // (back from KITS: ALL)
    cat_ = any(asked_) ? asked_ : 0;   // (an engine with no sound for the role, or a folder with no sample of it, shows all there is; the next stop that has takes it up again)
    idx_ = 0;
}

void BrowseMode::bindings(Bind b[8]) const {
    setBind(b, 0, Bank); setBind(b, 1, Category); setBind(b, 2, BrowseLane); setBind(b, 3, Instrument); setBind(b, 4, Scroll); setBind(b, 5, Scroll3);
    setBind(b, 6, sounds() ? Bright : BrowseOk); setBind(b, 7, sounds() ? Length : kits_ || alts_ ? BrowsePreview : LaneRole);
}

bool BrowseMode::describe(const Bind& bd, int, Cell& c) const {
    const int part = p_.curSound();
    if (alts_) switch (bd.id) {
        case Bank: c.label.add(p_.isSamplerPart(part) ? "ROLE" : "ENGINE"); c.value.add("ALTERNATES"); return true;
        case Category: c.label.add("ROLE"); c.value.add(altRole() ? roleDesc((uint8_t)altRole()).name : "NONE"); c.ro = true; return true;
        case BrowseLane: c.label.add("LANE"); c.value.add("LANE ").num(p_.ps.sel + 1); c.col = kPartHex[part]; return true;
        case Instrument: c.label.add(GLYPH_SHIFT " + " GLYPH_OK); c.value.add("PUTS ON NOW"); c.ro = true; return true;
        case BrowseOk: c.label.add(GLYPH_OK); c.value.add(p_.transport().playing ? "ON AT THE BAR" : "PUTS IT ON"); c.ro = true; return true;
        case BrowsePreview: c.label.add("UNDO"); c.value.add("RIGHT S"); c.ro = true; return true;
        default: break;
    }
    if (kits_ && keepRow(idx_)) switch (bd.id) {   // (named as a song's on PROJECTS)
        case Category: c.label.add("CURSOR"); c.value.num(keepCur_ + 1).ch('/').num((int)sizeof(keepName_) - 1); return true;
        case BrowseLane: c.label.add("CHARACTER"); { const char ch = keepName_[keepCur_]; c.value.add(ch && ch != ' ' ? Str<2>().ch(ch).c_str() : "SPACE"); } return true;
        case Instrument: c.label.add("KEEPS"); c.value.add("THIS SONG'S"); c.ro = true; return true;
        case BrowseOk: c.label.add(GLYPH_OK); c.value.add("KEEPS IT"); c.ro = true; return true;
        case BrowsePreview: c.label.add(GLYPH_RING " TWICE"); c.value.add("DELETES YOURS"); c.ro = true; return true;
        default: break;
    }
    if (kits_) switch (bd.id) {
        case Bank: c.label.add(p_.isSamplerPart(part) ? "ROLE" : "ENGINE"); c.value.add("KITS"); return true;
        case Category: c.label.add("GROUP"); c.value.add(kKitGroups[kitPlace(idx_).group]); return true;
        case BrowseLane: c.label.add("LANE"); c.value.add("ALL"); c.ro = true; return true;
        case Instrument: c.label.add(GLYPH_SHIFT " + " GLYPH_OK); c.value.add("SWAPS NOW"); c.ro = true; return true;
        case BrowseOk: c.label.add(GLYPH_OK); c.value.add(p_.transport().playing ? "SWAPS AT BAR" : "SWAPS IT"); c.ro = true; return true;
        case BrowsePreview: c.label.add("UNDO"); c.value.add("RIGHT S"); c.ro = true; return true;
        default: break;
    }
    switch (bd.id) {
        case Bank:
            if (p_.isSamplerPart(part)) { c.label.add("ROLE"); c.value.add(srole_ <= 0 ? "ALL" : roleDesc((uint8_t)soundRoleAt(srole_ - 1)).name); return true; }
            c.label.add("ENGINE"); c.value.add(eng_ <= 0 ? "ALL" : engineName(engineFilter()));
            return true;
        case Category: c.label.add(p_.isSamplerPart(part) ? "CATEGORY" : "ROLE"); c.value.add(catName(cat_)); return true;
        case BrowseLane: c.label.add("LANE"); c.value.add("LANE ").num(p_.ps.sel + 1); c.col = kPartHex[part]; return true;
        case Instrument:
            c.label.add("TYPE"); c.value.add(p_.isSamplerPart(part) ? "SAMPLER" : "SYNTH");
            c.tag.add(GLYPH_KNOB); c.costTag = true;
            return true;
        case Scroll: c.label.add("SCROLL"); c.value.num(count() ? idx_ + 1 : 0).ch('/').num(count()); return true;
        case Scroll3: c.label.add("SCROLL x3"); c.value.num(count() ? idx_ + 1 : 0).ch('/').num(count()); return true;
        case BrowseOk: c.label.add(GLYPH_OK); c.value.add("LOADS IT"); c.ro = true; return true;   // the keys that act here, as PROJECT's SD CARD line says its own
        case LaneRole: c.label.add("LANE ROLE"); c.value.add(roleDesc(p_.sound().role).name); return true;   // what the lane does in the song, whatever sample is on it
        case Bright: case Length: {   // where the sound on show stands among the list's
            c.label.add(bd.id == Bright ? "BRIGHT" : "LENGTH");
            const NearField& f = field();
            const int k = f.find(idx_);
            if (k < 0) { c.value.add("-"); return true; }
            c.value.num(f.placeIn(bd.id == Bright ? f.at(k).x : f.at(k).y) + 1).ch('/').num(f.count());
            return true;
        }
        default: return false;
    }
}

bool BrowseMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d);
    switch (bd.id) {
        case Bank: {   // KITS, ALTERNATES, then ALL and (a synth lane) each engine or (a sampler lane) each role
            const bool smp = p_.isSamplerPart(p_.curSound());
            const int was = kits_ ? -2 : alts_ ? -1 : smp ? srole_ : eng_;
            const int to = clampi(was + sg, -2, smp ? soundRoleCount() : presetEngineCount());
            if (to != was) setBank(to);
            return true;
        }
        case Category:
            if (kits_ && keepRow(idx_)) keepCur_ = (uint8_t)clampi(keepCur_ + sg, 0, (int)sizeof(keepName_) - 2);
            else if (kits_) groupStep(sg);
            else if (!alts_) catMove(sg);
            return true;
        case BrowseLane:
            if (kits_ && keepRow(idx_)) {   // (ProjectMode's NameChar: typed past its end, and no spaces left at the end)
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
            if (alts_) { altOn_ = -1; idx_ = 0; return true; }   // (the next lane's alternates)
            open();
            return true;
        case Instrument: {
            if (kits_ || alts_) return true;
            const int pi = p_.curSound();
            const bool to = d > 0;
            if (to == p_.isSamplerPart(pi)) return true;
            if (p_.transport().songKit.on) { p_.say(Toast::SongHasKit); return true; }   // (its locks would name another engine than the player's own lane has)
            if (!p_.ps.knobKey) {
                p_.say(Toast::ShiftChangesInstrument);
                return true;
            }
            p_.switchEngine(pi, to);   // (the new engine's start; one undo brings the old one back)
            open();
            p_.ensurePage();
            p_.say(to ? Toast::LaneNowSampler : Toast::LaneNowSynth, pi + 1);

            return true;
        }
        case Scroll: idx_ = clampi(idx_ + sg, 0, count() > 0 ? count() - 1 : 0); preview(); return true;
        case Scroll3: idx_ = clampi(idx_ + 3 * sg, 0, count() > 0 ? count() - 1 : 0); preview(); return true;
        case LaneRole: {   // NONE, then the roles
            const int to = clampi(soundRoleIndex(p_.sound().role) + sg, -1, soundRoleCount() - 1);
            p_.giveRole(p_.curSound(), to < 0 ? 0 : (uint8_t)soundRoleAt(to));
            return true;
        }
        case Bright: case Length: {   // the next sound that way
            field();
            const int to = field_.step(idx_, bd.id == Bright ? NearField::Bright : NearField::Length, sg);
            if (to != idx_) { idx_ = to; preview(); }
            return true;
        }
        default: return false;
    }
}

bool BrowseMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case Bank:
            value = kits_ ? -2 : alts_ ? -1 : p_.isSamplerPart(p_.curSound()) ? srole_ : eng_; lo = -2; hi = p_.isSamplerPart(p_.curSound()) ? soundRoleCount() : presetEngineCount(); return true;
        case Category: if (kits_ || alts_) return false; value = cat_; lo = 0; hi = catCount() - 1; return true;
        case BrowseLane: if (kits_) return false; value = p_.ps.sel; lo = 0; hi = kLanes - 1; return true;
        case LaneRole: value = soundRoleIndex(p_.sound().role); lo = -1; hi = soundRoleCount() - 1; return true;
        case Scroll: case Scroll3: value = idx_; lo = 0; hi = count() > 0 ? count() - 1 : 0; return true;
        case Bright: case Length: {
            const int k = field().find(idx_);
            if (k < 0) return false;
            value = bd.id == Bright ? field_.at(k).x : field_.at(k).y; lo = 0; hi = NearField::kSpan; return true;
        }
        default: return false;
    }
}

// the list: up and down move through it, left and right the categories, OK loads; its key again goes back (from another mode it opens BROWSE: Panel::pressKey)
bool BrowseMode::key(Key k) {
    if (k == viewOf(Place::File).key) { p_.goBack(); return true; }
    switch (k) {
        case Key::Up: move(-1); return true;
        case Key::Down: move(1); return true;
        case Key::Left: catStep(-1); return true;
        case Key::Right: catStep(1); return true;
        case Key::Ok:
            if (alts_) loadAlt(p_.ps.shift);   // SHIFT means now
            else if (kits_) loadKit(p_.ps.shift);
            else if (p_.ps.shift) p_.openSaveMode();
            else load();
            return true;
        case Key::Clear:
            if (!kits_) return false;
            clearKit();
            return true;
        case Key::SongK: return kits_ && !p_.ps.shift && kitBack();   // UNDO, straight after a kit was deleted
        default: return false;
    }
}

}  // namespace app
