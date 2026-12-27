#include "app/KeyFeel.h"
#include "app/Toasts.h"
#include "app/Ui.h"

// Keys one hand holds while the other plays (rules and times: app/KeyFeel.h). One rule: something used while a key is down made it a hold; nothing used, a tap.
namespace app {

// The page on show has a level above its knobs: which effect, which World
bool Ui::levelAbove() const {
    if (onChords() || onSong()) return true;   // (the jetty: the key, the scale and what the whole Ground has; SONG: the changes in the slot)
    return !(ps.lockOn && ps.mode != Mode::World) && (ps.mode == Mode::World || ps.mode == Mode::Fx || (ps.mode == Mode::Mixer && mixPages().level()));
}
bool Ui::levelOpen() const { return ps.mode == Mode::Song ? onChanges() : ps.mode == Mode::Info ? harmonyMode_.upper() : ps.mode == Mode::World ? worldMode_.choosing() : ps.mode == Mode::Fx ? slotPages_.choosing() : mixPages().choosing(); }
void Ui::openLevel(bool on) {
    if (ps.mode == Mode::Song) setDeckFace(on ? kDeckChanges : kDeckSong);
    else if (ps.mode == Mode::Info) harmonyMode_.level(on);
    else if (ps.mode == Mode::World) worldMode_.level(on);
    else if (ps.mode == Mode::Fx) slotPages_.level(on);
    else mixerMode_.level(on);
    dirty();
}
int Ui::levelPage() const { return (int)ps.mode << 8 | (ps.mode == Mode::Song ? onSong() : spot().face); }

// ---- the knobs behind the knobs: the knob key shows for each of them the one that lies behind it. HOME, MOVERS, HAND and MIX bind theirs themselves
// (modes/); a sound page takes those of the page behind it, and MIX's EQ everything's.
// Only the knobs change: the scene stays (Ui::page) until one of them turns. Then theirs is there, and shows what the turn does; so a key that is
// pressed and let go again never flashes a picture.
void Ui::turnOver() {
    if (holds_.front >= 0) return;
    if (ps.mode == Mode::Sound) {
        const int to = behindOf(place(), sound().engine, ps.page);
        if (to < 0) return;
        holds_.front = ps.page;
        ps.page = to;
    } else if (ps.mode == Mode::Mixer && mixPages().behind()) {
        holds_.front = mixPages().page();
        mixerMode_.turnOver(true);
    } else return;
    holds_.page = levelPage();
    holds_.seen = false;
    dirty();
}
void Ui::turnBack() {
    const int to = holds_.front;
    if (to < 0) return;
    holds_.front = -1;
    if (ps.mode == Mode::Sound) ps.page = to;
    else mixerMode_.turnOver(false);
    dirty();
}

// The knobs the knob key changes on the page on show, a bit each, and kLeaps where one of the page's own goes farther with it: asked of the page itself, so a
// page that binds one behind another needs no row here.
uint16_t Ui::othersHere() {
    if (levelAbove()) return 0;
    if (holds_.front >= 0) return 0xff;   // count-ok: all eight
    const bool was = ps.knobKey;
    Bind in[8], behind[8];   // count-ok: the eight knobs
    ps.knobKey = false;
    bindings(in);
    ps.knobKey = true;
    bindings(behind);
    ps.knobKey = was;
    uint16_t out = 0;
    for (int i = 0; i < cap::kPageKnobs; ++i) {
        if (in[i].id != behind[i].id || in[i].arg != behind[i].arg || in[i].bd != behind[i].bd) out |= (uint16_t)(1u << i);
        else if (leaps(in[i])) out |= KeyHolds::kLeaps;
    }
    return out;
}

// Before every input and every frame: the knobs behind follow to another lane's page, and one tapped to stay goes with the page it was tapped on
void Ui::knobsFollow() {
    if (!ps.knobKey) return;
    if (!holds_.knobDown && holds_.knobPage != spotShown()) { knobsFront(); return; }
    turnOver();
    holds_.others = othersHere();
    if (holds_.knobDown || holds_.others) return;
    knobsFront();
    say(Toast::NothingBehind);
}

void Ui::knobsFront() {
    if (!ps.knobKey) return;
    ps.knobKey = false;
    holds_.others = 0;
    turnBack();
    dirty();
}

// The knob key down: what is above or behind is there at once, and nobody waits to see whether it was a tap.
void Ui::knobKeyDown() {
    holds_.knobDown = true;
    holds_.knobAt = clock_.nowMs();
    holds_.used = false;
    holds_.stayed = ps.knobKey;
    holds_.page = levelPage();
    if (holds_.stayed) return;
    holds_.opened = levelAbove() && !levelOpen();
    if (holds_.opened) openLevel(true);
    ps.knobKey = true;
    knobsFollow();
    if (!knobsBehind()) say(Toast::NothingBehind);
    dirty();
}

// Up: a tap leaves the level or the knobs behind on show, or puts away what was; a hold gives back what it brought.
void Ui::knobKeyUp() {
    if (!holds_.knobDown) return;
    holds_.knobDown = false;
    const bool tap = !holds_.used && clock_.nowMs() - holds_.knobAt < feel::kTapMs;
    if (ps.knobKey && holds_.others && tap != holds_.stayed) {
        if (tap) say(Toast::KnobsStay);
        holds_.knobPage = spotShown();
        dirty();
        return;
    }
    knobsFront();
    browseMode_.rest();   // (the engine TYPE is at: nothing more turns it)
    if (levelAbove() && holds_.page == levelPage() && levelOpen() && holds_.opened != tap) openLevel(false);
    if (tap && knobsBehind()) say(Toast::KnobsStay);
    dirty();
}

bool Ui::groundsHeld() const { return holds_.grounds && (holds_.homeWaits || clock_.nowMs() - holds_.groundsAt >= feel::kGroundsMs); }

// L: HOME on the press, as ever; held on, the lane keys are the Grounds, and one of them brings the page back. On SONG, HOME waits for the
// release, as the song's slots are typed there.
void Ui::homeKeyDown() {
    holds_.grounds = true;
    holds_.rolled = -1;
    holds_.groundsAt = clock_.nowMs();
    holds_.shown = false;
    holds_.homeWaits = onSong();
    holds_.typed = false;
    holds_.mode = ps.mode;
    holds_.soundPage = ps.page;
    if (!holds_.homeWaits) pressKey(Key::Lane);
    dirty();
}
void Ui::homeKeyUp() {
    if (!holds_.grounds) return;
    holds_.grounds = false;
    const int rolled = holds_.rolled;
    holds_.rolled = -1;
    dirty();
    if (!holds_.typed) keysBack(holds_.mode != Mode::Notes);   // (L was for HOME, not for a Ground. The notes lit on NOTES play on there, as under every page)
    if (rolled >= 0) { layerDown(rolled); return; }   // L was a tap, and the next key came early: HOME, and that lane
    if (holds_.homeWaits && !holds_.typed && onSong()) pressKey(Key::Lane);
}
// A lane key within the quarter second after L: a Ground if it comes up first (or L is held on), the lane if L does
void Ui::rolledDown(int i) {
    if (holds_.rolled >= 0) groundKey(holds_.rolled);   // (two of them: L is held)
    holds_.rolled = (int8_t)i;
}
void Ui::groundKey(int i) {
    if (!holds_.typed && !holds_.homeWaits && ps.mode == Mode::Play && holds_.mode != Mode::Play && holds_.mode != Mode::Save && holds_.mode != Mode::Record)
        setMode(holds_.mode, holds_.soundPage);
    holds_.typed = true;
    if (tp_.playing || onSong()) rowKey(i);   // (stopped on the song: typed into it; while the song plays it says why not)
    else selectPattern(i);
}

// The knobs that are there only behind another and go one step a click: ROTATE in FILL's place on STEPS, LANDS in TEMP LAND's on HAND, TYPE on EXCITE and
// the sampler's FOLDER beside it.
bool Ui::standsIn(const Bind& b) const {
    return ps.knobKey && ((ps.mode == Mode::Step && b.id == SourceMode::Rotate) || (onTable() && b.id == TableMode::Lands) || (ps.mode == Mode::Sound && (b.id == SoundMode::Type || b.id == B::Folder)));
}

// The knob is the same with the knob key and goes farther: to the next folder or shelf, to a phrase at once, past the synths to the samplers
bool Ui::leaps(const Bind& b) const {
    const auto is = [&](Mode m, int id) { return ps.mode == m && b.id == id; };
    return b.id == B::Folder || is(Mode::ProjectM, ProjectMode::CardSlot) || is(Mode::Step, SourceMode::Pick) || (is(Mode::Browse, BrowseMode::Instrument) && !browseMode_.kits());   // (KITS only shows it)
}

// How many values a knob has: 0, one a click whatever the hand does; kGlide, it has no stops
float Ui::valuesOf(int enc) const {
    if (modDown_ && !temp_.byHand()) return feel::kMover;
    Bind all[8];   // count-ok: the eight knobs
    bindings(all);
    const Bind& b = all[enc];
    const auto is = [&](Mode m, int id) { return ps.mode == m && b.id == id; };
    if (ps.knobKey && ((leaps(b) && !is(Mode::Browse, BrowseMode::Instrument)) || standsIn(b))) return 0.0f;
    if (is(Mode::Browse, BrowseMode::Bright) || is(Mode::Browse, BrowseMode::Length)) return 0.0f;   // (the next sound that way)
    // knobs that go round, or that do not say how many they have
    if (is(Mode::Step, SourceMode::EuRotate)) return (float)lane().len;
    if (is(Mode::Step, SourceMode::Pick) || is(Mode::World, WorldMode::Seed)) return feel::kGlide;
    if (is(Mode::ProjectM, ProjectMode::NameChar) || is(Mode::Save, SaveMode::SvChar) || (is(Mode::Browse, BrowseMode::BrowseLane) && browseMode_.naming())) return feel::kLetters;
    float stop = 0.0f;
    if (placeOf(b, &stop) < 0.0f) return 0.0f;
    if (stop > 0.0f) return 1.0f / stop;
    int v = 0, lo = 0, hi = 0;
    if (controller().place(b, v, lo, hi) && (float)(hi - lo) < feel::kGlide) return (float)(hi - lo);
    if (ps.mode == Mode::Movers) return (float)(hi - lo) / (float)MoversMode::kDetent;
    if (b.id == B::Table) { const BindDesc& e = bindDesc(b.bd); return (float)(bindHi(e, bindCtx(b)) - e.lo) / (float)e.mul; }
    return feel::kGlide;
}
// Knobs that take only which way they are turned: a click worth several is that many of them. (The rest take the turn whole: STEPS' LEAN and LILT
// stop in the middle of one, and ROUND deals once.)
bool Ui::stepped(int enc) const {
    Bind all[8];   // count-ok: the eight knobs
    bindings(all);
    const Bind& b = all[enc];
    switch (b.id) {
        case B::Length: case B::Hits: return true;
        case B::Root: return isSamplerPart(ps.sel);
        case B::Table: return !(bindDesc(b.bd).flags & BF_FINE) || b.bd == BD::Note;
        default: break;
    }
    if (ps.mode == Mode::Sound) { float stop = 0.0f; placeOf(b, &stop); return stop > 0.0f; }
    return ps.mode != Mode::Info && controller().clicks(b);   // (INFO: its list is PROJECTS' controller, and no knob there is one)
}
float Ui::bigStep(int enc) const {
    const float w = valuesOf(enc) / feel::kTurnSteps;
    return w <= 1.0f ? 1.0f : w > feel::kMostStep ? feel::kMostStep : w;
}
float Ui::quickStep(int enc) const {
    const float w = bigStep(enc);
    if (!tp_.playing || modDown_ || w <= feel::kPlayingTempo) return w;
    Bind all[8];   // count-ok: the eight knobs
    bindings(all);
    return all[enc].id == B::Table && all[enc].bd == BD::Tempo ? feel::kPlayingTempo : w;
}

void Ui::keysTick() {
    if (harmonyMode_.takeEdit() && tp_.playing) harmonyWait_ = (int8_t)tp_.chordSlot;   // HARMONY, playing: the row changed under the chord that sounds
    if (harmonyWait_ >= 0) {
        const Progression& pg = pattern().prog;
        const int s = tp_.chordSlot;
        if (!tp_.playing || s != harmonyWait_ || s >= progLength(pg) || (tp_.chordDegree == pg.slots[s].degree && ((tp_.chordFlags & kChordBorrow) != 0) == ((pg.slots[s].flags & kSlotBorrow) != 0))) { harmonyWait_ = -1; dirty(); }
    }
    if (harmonyMode_.takeHear() && onChords() && !tp_.playing) hearSlot();   // HARMONY, stopped: a knob changed the chord you stand at, and it is heard
    if (holds_.knobDown && holds_.page != levelPage()) {   // held onto another page: up a level there too
        holds_.page = levelPage();
        holds_.used = true;
        holds_.opened = levelAbove() && (holds_.opened || !levelOpen());   // (still this hold's: a World picked in it is another page)
        if (holds_.opened) openLevel(true);
        dirty();
    }
    if (holds_.rolled >= 0 && holds_.verb != Key::Count) {
        if (clock_.nowMs() - holds_.verbAt >= feel::kGroundsMs) { const int i = holds_.rolled; holds_.rolled = -1; verbLane(i); }
    } else if (holds_.rolled >= 0 && groundsHeld()) { const int i = holds_.rolled; holds_.rolled = -1; groundKey(i); }
    if (groundsHeld() != holds_.shown) { holds_.shown = !holds_.shown; dirty(); }
}

// ---- a page as it was, and back to it
Ui::Spot Ui::spot() const {
    Spot s;
    s.mode = ps.mode; s.page = ps.mode == Mode::Sound && holds_.front >= 0 ? holds_.front : ps.page; s.face = ps.mode == Mode::Mixer ? (int)mixPages().page() : ps.mode == Mode::World ? worldMode_.slot() : ps.mode == Mode::Movers ? moversMode_.spot() : ps.mode == Mode::Info ? harmonyMode_.spot() : ps.mode == Mode::Song ? deckFace_ : face();   // count-ok: MIX's pages by their own number, whichever key they stand behind; WORLD's by the World on show
    s.sel = ps.sel;
    s.lock = ps.lockOn; s.lockPat = ps.lockPat; s.lockIdx = ps.lockIdx;
    return s;
}
void Ui::goTo(const Spot& s) {
    const Mode m = s.mode == Mode::Save || s.mode == Mode::Record || s.mode == Mode::Browse ? Mode::Play : s.mode;   // (what was half done there is over)
    soundMode_.endEdit();
    turnBack();
    if (m == Mode::Fx) slotPages_.entered();
    if (m == Mode::World) worldMode_.entered();
    if (m == Mode::Song) setDeckFace(s.face);
    setMode(m, s.page);
    if (m == Mode::Fx) slotPages_.setPlace(s.face);
    else if (m == Mode::Mixer) mixerMode_.open(s.face);
    else if (m == Mode::Info) { harmonyMode_.open(s.face); creditsMode_.entered(clock_.nowMs()); }
    else if (m == Mode::Movers) moversMode_.open(s.face);
    else if (m == Mode::World && s.sel == ps.sel) worldMode_.show(s.face);   // (another lane since: its own world)
    ensurePage();
    turnEnc_ = -1;   // (the capsule that lit was the other page's)
    fixPage();
    if (s.lock && ps.sel == s.sel && tp_.pat == s.lockPat && PanelState::modeHoldsLock(m)) ps.openLock(s.lockPat, s.sel, s.lockIdx);
    dirty();
}

// A key of the three upper rows opens its page on the press. Something used on it while it is held: it was only borrowed, and letting go brings back
// the page under it. PROJECTS and SOUNDS are not lent: a song or a sound loaded there belongs to no page that was before.
bool Ui::borrowKeyDown(Key k) {
    const ViewRow* v = viewOfKey(k);
    if (!v || (v->place != Place::Mix && v->place != Place::World && v->place != Place::Notes && v->place != Place::Step && v->place != Place::Excite && v->place != Place::Body && v->place != Place::Colour)) return false;
    if (v->place == Place::World) {
        holds_.worldTaps = 0;
        ++holds_.worldHolds;
    }
    // Held on its own page the key has the lane keys (WORLD: lanes in and out; STEPS, NOTES: steps, notes), so what a press does there waits for the
    // release. So does the fork on a page of the lane's sound: its notes, and that page's knobs
    holds_.ownPage = (ps.mode == v->mode && (ps.mode == Mode::World || stepMode_.house())) || (k == Key::Osc2 && !ps.lockOn && keysFit(KeysAre::Notes));
    if (holds_.ownPage) { holds_.borrow = k; holds_.borrowUsed = false; holds_.borrowAt = clock_.nowMs(); return true; }
    const Spot under = spot(), back = holds_.back;
    const int was = spotShown();
    pressKey(k);
    if (was == spotShown() || keyPlace() != v->place) return true;   // (it said why not)
    holds_.lent = spotShown();
    holds_.borrow = k;
    holds_.borrowUsed = false;
    holds_.borrowAt = clock_.nowMs();
    holds_.from = under;
    holds_.fromBack = back;
    return true;
}
void Ui::borrowKeyUp(Key k) {
    if (k != holds_.borrow) return;
    holds_.borrow = Key::Count;
    tp_.seatsHeld = 0;
    dirty();
    if (holds_.borrowUsed && k == Key::Sub) { ps.closeLock(); stepMode_.letGo(); }   // (a step still down is let go with it)
    if (holds_.ownPage) {
        holds_.ownPage = false;
        if (!holds_.borrowUsed) pressKey(k);
        return;
    }
    const ViewRow* v = viewOfKey(k);
    if (!holds_.borrowUsed || !v || spotShown() != holds_.lent) return;   // (another page was opened from it)
    goTo(holds_.from);
    holds_.back = holds_.fromBack;
}
// The sine key held and a lane key: a lane in no World goes into the one on show, a lane in any World comes out, and a second tap leaves it as it was.
// They all go on the first bar line after the key is let go.
void Ui::worldTap(int i) {
    holds_.borrowUsed = true;
    const uint16_t bit = (uint16_t)(1u << i);
    LaneHead& h = pattern().lanes[i];
    const int s = worldMode_.slot();
    const worlds::WorldDesc* const d = worlds::find(pattern().worlds[s].type);
    dirty();
    if (holds_.worldTaps & bit) {
        const AudioHold hold(engine_);
        h = holds_.worldHad[i];
        holds_.worldTaps &= (uint16_t)~bit;
        say(Toast::LaneStays, i + 1);
        return;
    }
    const LaneHead had = h;
    const bool in = worldOfLane(h) < 0;
    if (in && !d) { say(Toast::NoWorldInSlot); return; }
    if (!worldMode_.give(i, in ? s : -1)) return;
    holds_.worldHad[i] = had;
    holds_.worldTaps |= bit;
    undo_.name("LANES IN AND OUT");
    {
        const AudioHold hold(engine_);
        tp_.seatsHeld = 1;
    }
    if (in) { Str<24> name; name.upper(d->name); say(Toast::LaneInName, name.c_str(), i + 1); }
    else say(h.under <= SRC_EUCLID && !laneHits(pattern(), i) ? Toast::LaneNoSteps : Toast::LaneOut, i + 1);
}
// A turn belongs to the knob it began on until the hand rests: what is left of it is dropped once another knob stands there.
Ui::KnobHere Ui::knobHere(int enc) const {
    Bind all[8];
    bindings(all);
    const Bind& b = all[enc];
    constexpr uint32_t kLane = 15u << 14, kStep = 1u << 18;   // whichKnob's lane, and a bit it leaves free
    const bool lanes = ps.mode == Mode::Sound || ps.mode == Mode::Step || ps.mode == Mode::Notes || ps.mode == Mode::Browse || (ps.mode == Mode::Movers && !wholeMix()) || (ps.mode == Mode::Play && enc >= PlayMode::kBand);   // (MIX and FX have the lane in the Bind; TEMPO, a World and a chord are no lane's)
    return {(whichKnob(enc) & (lanes ? ~0u : ~kLane)) | (stepKnobs() || ps.lockOn || (ps.held.on && !ps.held.note) ? kStep : 0u), (uint32_t)(uint16_t)b.id << 16 | (uint32_t)(uint8_t)b.arg << 8 | (uint32_t)b.bd};
}
bool Ui::turnStrays(int enc) {
    const uint32_t now = clock_.nowMs();
    Turning& t = turns_[enc];
    const bool goesOn = now - t.at < feel::kSpentMs;
    t.at = now;
    if (!goesOn || t.on == knobHere(enc)) { t.strays = false; return false; }
    if (!t.strays) { t.strays = true; t.strayed = now; }
    else if (now - t.strayed >= feel::kSpentMs) say(Toast::KnobRests);
    return true;
}

// ---- C, P, the small ring and the dot: a tap works on the lane picked, held they work on the lanes whose keys are pressed
bool Ui::verbHere(Key k) const {
    if (ps.shift || ps.held.on || peek_ != Key::Count) return false;
    return !(k == Key::Add && temp_.byHand()) && ps.mode != Mode::Save && ps.mode != Mode::Record;   // (the same on every page; TEMP held, the dot keeps the turns, now)
}
const char* Ui::verbName() const {
    switch (holds_.verb) {
        case Key::Copy: return "COPY";
        case Key::Paste: return "PASTE";
        case Key::Clear: return "CLEAR";
        case Key::Add: return "PRINT";
        default: return nullptr;
    }
}
const char* Ui::verbMarks() const {
    const Key k = holds_.verb;
    if (k == Key::Count || holds_.marked) return nullptr;
    if (k == Key::Add) return stepMode_.house() ? "PHRASE" : ps.mode == Mode::Sound || ps.mode == Mode::Movers || (ps.mode == Mode::Browse && !browseKits()) ? "SOUND" : nullptr;
    const bool ring = k == Key::Clear;
    if (ring && ps.lockOn) return "LOCKS";
    if (stepMode_.house()) return stepMode_.marked() ? "STEP" : nullptr;
    if (onChords()) return "CHORD";
    if (onTable()) return "CARD";
    if (onSong()) return !onChanges() ? "SLOT" : ring ? "CHANGE" : nullptr;
    if (ps.mode == Mode::ProjectM) return "SONG";
    if (place() == Place::Fx) return ring ? "RESET" : "EFFECT";
    if (!ring) return nullptr;
    return onCables() ? "CABLES" : onTaught() ? "ROW" : ps.mode == Mode::Browse && browseKits() ? "KIT" : ps.mode == Mode::Mixer && mixPages().beside() ? "RESET" : nullptr;
}
void Ui::verbKeyDown(Key k) {
    if (holds_.rolled >= 0 && holds_.verb != Key::Count) verbLane(holds_.rolled);
    holds_.rolled = -1;
    holds_.verbDid = false;
    holds_.verbAt = clock_.nowMs();
    holds_.heardTo = k == Key::Add && status_.hitRing() ? status_.hitRing()->lastStep() : -1;
    holds_.verb = k;   // (the last one pressed has the lane keys; another still held does nothing more)
    holds_.verbUsed = holds_.marked = false;
    holds_.homed = 0;
    holds_.copied = -1;
    if (k == Key::Copy) pressKey(k);   // (it takes nothing away: at once)
    dirty();
}
void Ui::verbKeyUp(Key k) {
    if (k != holds_.verb) return;
    holds_.verb = Key::Count;
    holds_.verbUp = clock_.nowMs();
    if (!holds_.verbUsed) sayCopied();   // (else that lane key's own message stands)
    holds_.copied = -1;
    const int rolled = holds_.rolled;
    holds_.rolled = -1;
    dirty();
    if (!holds_.verbUsed && k != Key::Copy && clock_.nowMs() - holds_.verbAt < feel::kThoughtMs) verbTap(k);
    holds_.heardTo = -1;
    if (rolled >= 0) layerDown(rolled);   // the verb was a tap, and the lane key came early: that lane, after it
}
// ... and with three bars, on what the page marks: its step, effect, card, slot, chord or song. Once in a hold
void Ui::verbMarked() {
    const Key k = holds_.verb;
    if (holds_.marked) return;
    if (k == Key::Add) { keepMarked(); return; }
    holds_.marked = true;
    if (k == Key::Clear && ps.lockOn) clearStepLocks();
    else if (!pageKey(k)) say(Toast::NothingMarked);
}
void Ui::sayCopied() {
    if (holds_.copied >= 0) say(Toast::LaneCopied, holds_.copied + 1);
    holds_.copied = -1;
}
void Ui::verbTap(Key k) {
    if (k == Key::Clear && ask_ == Ask::Ground) emptyGroundKey();   // (it was asked about, and this is the answer)
    else if (k == Key::Clear) {   // on every page: it asks, by the lane's name, and again empties it
        Str<24> name;
        name.num(ps.sel + 1).add(" ").upper(laneName(ps.sel));
        if (!laneHasContent(ps.sel) || confirmed(Ask::Lane, ps.sel, Toast::EmptyAgain, name.c_str())) clearKey();
    } else if (k == Key::Add) addKey();   // (on every page: none has another use for it)
    else pressKey(k);
}
// A lane key right after the verb: as with L, which of the two comes up first says what was meant
void Ui::verbPress(int i) {
    if (const Key k = holds_.verb; stepMode_.house() && k != Key::Add && !holds_.verbDid && clock_.nowMs() - holds_.verbAt < feel::kTogetherMs && (stepMode_.sub() || i < 8)) {   // count-ok: the steps' keys
        holds_.verb = Key::Count;
        sayCopied();
        layerDown(i);
        if (stepMode_.holds(i)) { stepMode_.usedDown(); pressKey(k); }
        return;
    }
    if (!holds_.verbDid && holds_.rolled < 0 && clock_.nowMs() - holds_.verbAt < feel::kGroundsMs) {
        holds_.rolled = (int8_t)i;
        holds_.verbUsed = false;
        return;
    }
    if (holds_.rolled >= 0) verbLane(holds_.rolled);   // (two of them: it is held)
    holds_.rolled = -1;
    verbLane(i);
}
void Ui::verbLane(int i) {
    const Key k = holds_.verb;
    holds_.verbDid = true;
    holds_.verbUsed = true;
    holds_.heardTo = -1;   // (a lane's own press: what it has played by now)
    const int sel = ps.sel;
    ps.sel = i;
    holds_.onLane = true;
    if (k == Key::Copy) copyKey();
    else if (k == Key::Paste) pasteKey();
    else if (k == Key::Add) addKey();
    else clearKey();
    holds_.onLane = false;
    ps.sel = sel;
    fixPage();
    dirty();
}

// Nine dots and the small ring, twice: the Ground is emptied, as nine dots and C or P take the whole of it
void Ui::emptyGroundKey() {
    Str<16> what;
    what.add("GROUND ").num(tp_.pat + 1);
    if (confirmed(Ask::Ground, tp_.pat, Toast::EmptyAgain, what.c_str())) emptyPattern();
}

// The small ring held and a knob turned: the knob goes to the value a new sound, effect or World starts with. Its further clicks wait until the ring is up.
void Ui::knobHome(int enc, const Bind& b, const char* name) {
    if (holds_.homed >> enc & 1) return;
    holds_.homed |= (uint8_t)(1u << enc);
    if (stepMode_.house()) {
        undo_.begin(clock_.nowMs());
        undo_.name(name);
        const bool did = stepMode_.knobHome(b);
        if (did || stepKnobs()) { say(did ? Toast::FxReset : Toast::NoStart, name); dirty(); return; }
    }
    if (onLanes()) {   // what a lane sends: AS PLAYED, SAME ... (from a drum's note that is a long way down)
        LaneOut& out = pj_.sounds[ps.sel].out;
        uint8_t* const v = b.bd == BD::SendsTo ? &out.ch : b.bd == BD::AsNote ? &out.note : b.bd == BD::Plays ? &out.plays : b.bd == BD::Patch ? &out.patch : nullptr;
        if (v) {
            undo_.begin(clock_.nowMs());
            undo_.name(name);
            *v = 0;
            say(Toast::FxReset, name);
            dirty();
            return;
        }
    }
    const int g = tp_.pat < kGrounds ? tp_.pat : 0;
    const KnobRef k = ps.lockOn ? KnobRef{} : knobOf(b);
    LearnedSpot s;
    int to = 0;
    bool known = k.kind && knobSpot(pj_, g, k, s);
    if (known) {
        ParamDesc d;
        if (s.def) to = s.def->def;
        else if (k.kind == KnobRef::Master) to = s.hi;
        else if (s.world) to = s.world->knob[s.knob].def;
        else if (k.kind == KnobRef::Value && k.unit == core::unit::Sampler) to = pageDef(kLanePageIds[k.index / kParamsPerPage]).p[k.index % kParamsPerPage].def;
        else if (k.kind == KnobRef::Value && paramDesc(ParamId{k.unit, k.index}, d)) to = d.def;
        else if (k.kind != KnobRef::Listen && k.kind != KnobRef::Thin) known = false;   // (MISCHIEF, a listen depth and THIN start at none)
    }
    if (!known) { say(Toast::NoStart, name); return; }
    undo_.begin(clock_.nowMs());
    undo_.name(name);
    {
        const AudioHold hold(engine_);
        TempEdit t{(uint32_t)((uint8_t*)s.at - (uint8_t*)&pj_), 0, (uint8_t)s.wide, 0};
        tempPut(pj_, t, to);
    }
    say(Toast::FxReset, name);
    dirty();
}

// ---- a knob with one name keeps one place (the pages' own order is turned round here; row by row: which of the page's knobs stands in each place)
const uint8_t* Ui::knobOrder() const {
    struct Row { uint8_t from[8]; };   // count-ok: the eight knobs
    static constexpr Row kSamplerFilter = {{1, 2, 4, 6, 0, 3, 5, 7}}, kSamplerGrit = {{1, 5, 4, 7, 6, 0, 2, 3}},
                         kSamplerAmp = {{0, 1, 2, 3, 4, 7, 6, 5}};
    const Row* r = nullptr;
    const Place p = place();
    if (p == Place::Body && isSamplerPart(ps.sel) && face() == 0) r = &kSamplerFilter;
    else if (p == Place::Colour && isSamplerPart(ps.sel) && face() == 1) r = &kSamplerGrit;
    else if (p == Place::Body && isSamplerPart(ps.sel) && face() == 1) r = &kSamplerAmp;
    return r ? r->from : nullptr;
}
void Ui::knobPlaces(Bind b[8]) const {   // count-ok: the eight knobs
    const uint8_t* const from = knobOrder();
    if (!from) return;
    Bind was[8];   // count-ok: the eight knobs
    for (int i = 0; i < 8; ++i) was[i] = b[i];   // count-ok: the eight knobs
    for (int i = 0; i < 8; ++i) b[i] = was[from[i]];   // count-ok: the eight knobs
}
int Ui::placeOfKnob(int own) const {
    const uint8_t* const from = knobOrder();
    for (int i = 0; from && i < 8; ++i) if (from[i] == own) return i;   // count-ok: the eight knobs
    return own;
}

}  // namespace app
