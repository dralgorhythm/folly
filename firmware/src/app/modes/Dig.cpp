#include "app/modes/Dig.h"

#include <string.h>

#include "app/Panel.h"
#include "app/PresetFile.h"
#include "app/ProjectMark.h"
#include "app/Workroom.h"
#include "app/modes/BrowseMode.h"
#include "app/modes/SaveMode.h"
#include "engines/Registry.h"

namespace app {

constexpr uint32_t kRestMs = SampleBrowser::kPreviewDelayMs;
constexpr uint32_t kDoorMs = 250;   // one turn of FOLDER goes through one door

void Dig::open() {
    if (state_ == State::Shut) read();
}

void Dig::shut() {
    if (state_ == State::Shut) return;
    if (state_ == State::Ready && row_ < count()) strcpy(on_, name(row_));
    p_.files().openFolder(nullptr);
    state_ = State::Shut;
    naming_ = false;
    if (step_ == Step::No) unasked();
    rests_ = looked_ = false;
    heard_ = -1;
}

void Dig::read() {
    if (step_ == Step::No) unasked();
    naming_ = false;
    rests_ = looked_ = false;
    heard_ = -1;
    row_ = 0;
    card_ = p_.files().cardNow();
    rows_.begin(workroom() + kCardWorkroom, kWorkroom - kCardWorkroom);
    if (card_ && !p_.files().openFolder(at_) && at_[0]) {   // another card, or the folder is gone: from the root
        at_[0] = on_[0] = 0;
        state_ = p_.files().openFolder(at_) ? State::Reading : State::Failed;
    } else state_ = card_ ? State::Reading : State::NoCard;
    p_.dirty();
}

void Dig::tick() {
    const bool other = p_.files().cardNow() != card_;
    if (gone_[0] && other) {   // it stays: the card has been out since
        hide(gone_, false);
        gone_[0] = 0;
    }
    if (step_ != Step::No && other) {   // what the other card said, and has, is nothing here
        p_.files().copySome(nullptr, to_, done_);
        to_[0] = 0;
        ends();
    }
    // a show and an export have the draft, where clean() writes
    if (step_ == Step::No || !(p_.showing() || p_.exportSession().running())) {
        if (ask_ == Ask::Looks) look();
        if (step_ != Step::No) carry();
    }
    if (state_ == State::Shut) {
        if (gone_[0] && !p_.showing()) goes(false);
        return;
    }
    if (other) {
        if (state_ == State::Ready && row_ < count()) strcpy(on_, name(row_));
        read();
    }
    if (state_ == State::Reading) {
        const FilesRead r = p_.files().readFolder(rows_);
        if (r == FilesRead::Failed) state_ = State::Failed;
        if (r == FilesRead::Whole) ready();
        if (r != FilesRead::More) p_.dirty();
    }
    if (rests_ && p_.clock().nowMs() - movedAt_ >= kRestMs) rested();
}

void Dig::ready() {
    state_ = State::Ready;
    hidden();
    const int at = on_[0] ? rows_.find(on_) : -1;
    row_ = at >= 0 ? at + up() : on_[0] || !rows_.count() ? 0 : up();
    on_[0] = 0;
    if (rows_.cut()) p_.say(Toast::FilesFit, rows_.count());
    to(row_);
}

void Dig::to(int row) {
    const uint32_t now = p_.clock().nowMs();
    row_ = row;
    naming_ = false;
    if (step_ == Step::No) unasked();
    looked_ = false;
    heard_ = -1;
    rests_ = row < count() && kind(row) != FileKind::Folder;
    p_.dirty();
    // the first turn is heard at once; a fast one where it stops
    const bool first = now - movedAt_ >= kRestMs;
    movedAt_ = now;
    if (first && rests_) rested();
}

void Dig::rested() {
    rests_ = false;
    char at[2 * kSamplePathMax];
    if (!path(row_, at, sizeof at)) return;
    looked_ = p_.files().lookAt(at, look_);
    p_.dirty();
    if (!look_.frames || !puts()) return;
    heard_ = p_.files().sampleAt(at, false);
    if (heard_ < 0) return;
    p_.hearSoon(heard_);
}

void Dig::move(int by) {
    if (state_ != State::Ready || !count()) return;
    if (naming_) {   // not here after all
        naming_ = false;
        p_.dirty();
        return;
    }
    const int to = clampi(row_ + by, 0, count() - 1);
    if (to != row_) this->to(to);
    else p_.say(by < 0 ? Toast::LineStart : Toast::LineEnd);
}

bool Dig::path(int row, char* to, size_t size) const {
    if (row < up() || row >= count()) return false;
    const size_t folder = strlen(at_);
    if (folder + strlen(name(row)) + 2 > size) return false;
    strcpy(to, at_);
    if (folder) strcat(to, "/");
    strcat(to, name(row));
    return true;
}

bool Dig::key(int row, char (&out)[kSamplePathMax]) const {
    char at[2 * kSamplePathMax];
    return path(row, at, sizeof at) && kind(row) == FileKind::Wav && SampleLib::keyOfFile(at, out);
}

void Dig::into(const char* name) {
    const size_t folder = strlen(at_);
    if (folder + strlen(name) + 2 > sizeof at_) {
        p_.say(Toast::PathTooLong);
        return;
    }
    if (folder) strcat(at_, "/");
    strcat(at_, name);
    on_[0] = 0;
    read();
}

void Dig::out() {
    char* const slash = strrchr(at_, '/');
    strcpy(on_, slash ? slash + 1 : at_);
    *(slash ? slash : at_) = 0;
    read();
}

void Dig::press() {
    if (naming_) {
        go();
        return;
    }
    if (state_ != State::Ready || row_ >= count()) return;
    if (row_ < up()) out();
    else if (kind(row_) == FileKind::Folder) into(name(row_));
    else put();
}

// noinline: a Sound must not lie on the stack under what put calls (tools/stack_check.py).
__attribute__((noinline)) static bool onLane(Panel& p, int li, int sample) {
    const bool turns = !p.isSamplerPart(li);
    Sound to = p.project().sounds[li];
    if (turns) {
        p.startOf(to, core::unit::Sampler);
        p.soundTurns(li, core::unit::Sampler);
    }
    const AudioHold hold(p.engine());
    if (turns) p.soundComes(li, to);
    const int was = p.laneSample(li);
    if (!p.setLaneSample(li, sample)) return false;
    p.sampleGivesRole(li, was);
    return true;
}

// Apart, as the key would lie on the stack under all that put() starts.
__attribute__((noinline)) static bool hasKey(const char* at) {
    char key[kSamplePathMax];
    return SampleLib::keyOfFile(at, key);
}

void Dig::put() {
    char at[2 * kSamplePathMax];
    if (kind(row_) == FileKind::Song && path(row_, at, sizeof at)) {
        if (strlen(at) < kSamplePathMax) p_.openSong(at);
        else p_.say(Toast::PathTooLong);
        return;
    }
    if (kind(row_) != FileKind::Wav) {
        p_.say(Toast::NotAWav);
        return;
    }
    if (p_.transport().songKit.on) {
        p_.say(Toast::SongHasKit);
        return;
    }
    if (!path(row_, at, sizeof at)) return;
    if (rests_ || !looked_) rested();
    if (!looked_ || !look_.frames) {
        p_.say(looked_ ? Toast::FileUnreadable : p_.cardFailure());
        return;
    }
    if (!hasKey(at)) {
        p_.say(Toast::PathTooLong);
        return;
    }
    const int sample = p_.files().sampleAt(at, true), li = p_.curLaneIndex();
    if (sample < 0) {
        p_.say(Toast::SampleListFull);
        return;
    }
    if (!onLane(p_, li, sample)) return;
    p_.engine().wavesChanged();
    p_.ensurePage();
    p_.say(Toast::ToLane, p_.samples().items[sample].name, li + 1);
}

int Dig::shown() {
    char at[kSamplePathMax];
    if (!puts() || !path(row_, at, sizeof at)) return -1;
    if (rests_ || !looked_) rested();
    if (!looked_ || !look_.frames) return -1;
    const int sample = p_.files().sampleAt(at, true);
    return sample < 0 ? Panel::kNoRoom : sample;
}

static bool playsIt(const Sound& s, int sample) {
    return (s.engine == core::unit::Sampler || core::playsSample(s.engine)) && s.params[0] == sample;
}

// The names a song may have for a file: its key, and its path from the root, which a key is while FOLLY/SAMPLES has one
// of the same name.
bool Dig::names(const char* path, Names& out) const {
    if (strlen(path) + 2 > sizeof out.whole) return false;
    out.whole[0] = '/';
    strcpy(out.whole + 1, path);
    return p_.samples().keyAt(path, out.key);
}
bool Dig::names(int row, Names& out) const {
    out.whole[0] = '/';
    return path(row, out.whole + 1, sizeof out.whole - 1) && p_.samples().keyAt(out.path(), out.key);
}

bool Dig::songPlays(const Names& n) const {
    const SampleLib& lib = p_.samples();
    const int a = lib.find(n.key), b = lib.find(n.whole);
    if (a < 0 && b < 0) return false;
    SampleSet used;
    const auto has = [&](const Project& pj) {
        samplesUsed(pj, used, lib.count);
        return (a >= 0 && used[(size_t)a]) || (b >= 0 && used[(size_t)b]);
    };
    return has(p_.project()) || has(p_.clean());   // a slot's kit or TEMP lies over the song's own
}

void Dig::hide(const char* at, bool on) {
    p_.files().hideFile(at, on);
    p_.samplesChanged();
}

void Dig::unasked() {
    if (ask_ == Ask::Known && p_.toasts().holds(askUntil_)) p_.toasts().drop();
    ask_ = Ask::No;
}

void Dig::asks() {
    ask_ = Ask::Looks;
    asksAt_ = uses_ = unread_ = 0;
    lastUse_ = lastUnread_ = -1;
    asksSounds_ = false;
}

// Whether the file under the cursor may be deleted, and says why not. Its names lie on the stack only while it asks.
bool Dig::mayGo() {
    Names n;
    const Toast why = kind(row_) != FileKind::Wav ? Toast::NotAWav
        : !names(row_, n)                         ? Toast::PathTooLong
        : !strncasecmp(n.path(), "FOLLY/", 6)     ? Toast::ShippedStays   // an update brings them back
        : songPlays(n)                            ? Toast::SongPlaysIt
                                                  : Toast::None;
    if (why != Toast::None) p_.say(why);
    return why == Toast::None;
}

void Dig::clear() {
    if (naming_) {
        move(0);
        return;
    }
    if (step_ != Step::No) {
        p_.say(Toast::FileMoving);
        return;
    }
    if (state_ != State::Ready || row_ >= count()) {
        p_.say(Toast::NothingToClear);
        return;
    }
    if (!mayGo()) return;
    const uint32_t now = p_.clock().nowMs();
    if (ask_ == Ask::Looks) p_.say(Toast::LooksInSongs);
    else if (ask_ == Ask::Known && now - knownAt_ < kReadMs) return;
    else if (ask_ == Ask::Known && (int32_t)(now - askUntil_) < 0) {
        ask_ = Ask::No;
        p_.card().busy(Toast::Deleting);
        if (gone_[0] && !goes(true)) return;
        path(row_, gone_, sizeof gone_);
        goneAt_ = p_.undoing().newest();
        if (!strcasecmp(from_, gone_)) from_[0] = 0;
        hide(gone_, true);
        p_.say(Toast::KitDeleted, name(row_));
        hidden();
        to(row_ < count() ? row_ : count() ? count() - 1 : 0);
    } else if (ask_ == Ask::Known) {
        askUntil_ = now + BrowseMode::kAskMs;
        p_.say(Toast::FileAgain);
        p_.toasts().hold(askUntil_);
    } else {
        asks();
        p_.say(Toast::LooksInSongs);
    }
    p_.dirty();
}

void Dig::look() {
    Names n;
    if (step_ == Step::No ? !names(row_, n) : !names(from_, n)) return;
    if (p_.card().leftEnds(false) == Left::OnItsWay || p_.card().keepGoes()) return;
    const auto use = [&](const char* name) {
        if (!uses_++) {
            Str<sizeof user_> s;
            s.add(name);
            strcpy(user_, s.c_str());
        }
    };
    if (!asksSounds_) {
        SongUse u;
        if (p_.files().songUse(asksAt_, n.key, n.whole, u)) {
            ++asksAt_;
            if (u.uses && lastUse_ != u.song) use(u.name);
            if (u.unread && lastUnread_ != u.song) ++unread_;
            if (u.uses) lastUse_ = u.song;
            if (u.unread) lastUnread_ = u.song;
            return;
        }
        asksSounds_ = true;
        asksAt_ = 0;
    }
    // a sound's file is asked anew, so the list has to know this one
    const int sample = listedSample(n.key), whole = p_.samples().find(n.whole);
    if (sample < 0) ++unread_;
    else {
        for (; asksAt_ < presetCount(); ++asksAt_) {
            const PresetRow r = presetRowAt(asksAt_);
            if (presetOwner(r.id) != PresetOwner::Player || !core::playsSample(r.engine)) continue;
            bool unread = false;
            const int plays = presetPlays(r.id, unread);
            if (plays >= 0 && (plays == sample || plays == whole)) use(presetName(r.id));
            unread_ += unread;
            ++asksAt_;
            return;
        }
        const KitBank* const kits = p_.card().kits();
        // in memory a kit has the new name by now, its file the old one
        const bool moved = step_ != Step::No && names(to_, n);
        const auto movedIn = [&](const Sound& s) {
            const int i = s.params[0];
            return moved && i >= 0 && i < p_.samples().count && playsIt(s, i) && p_.samples().items[i].path &&
                !strcmp(p_.samples().items[i].path, n.key);
        };
        for (int k = 0; kits && k < kits->count(); ++k) {
            bool plays = false;
            for (const Sound& s : kits->at(k).sounds)
                plays |= playsIt(s, sample) || (whole >= 0 && playsIt(s, whole)) || movedIn(s);
            if (plays) use(kits->at(k).name);
        }
    }
    ask_ = Ask::Known;
    knownAt_ = p_.clock().nowMs();
    askUntil_ = knownAt_ + BrowseMode::kAskMs;
    if (step_ == Step::No) {
        p_.say(Toast::FileAgain);
        p_.toasts().hold(askUntil_);
    }
    p_.dirty();
}

void Dig::users(Str<32>& out) const {
    if (step_ != Step::No) return;
    if (ask_ == Ask::Looks) out.add("LOOKING IN YOUR SONGS");
    else if (ask_ == Ask::Known) usersOf(out);
    else if (stays_[0] && state_ == State::Ready && row_ < count()) {
        char at[2 * kSamplePathMax];
        if (path(row_, at, sizeof at) && !strcasecmp(at, to_)) out.add(stays_);
    }
}
void Dig::usersOf(Str<32>& out) const {
    if (uses_ == 1) out.add("USED BY ").upper(user_);
    else if (uses_) out.add("USED IN ").num(uses_).add(" PLACES");
    else if (unread_) out.num(unread_).add(unread_ == 1 ? " SONG CAN'T BE READ" : " SONGS CAN'T BE READ");
    else out.add("NOTHING ELSE USES IT");
}

void Dig::hidden() {
    const char* const slash = strrchr(gone_, '/');
    const size_t folder = slash ? (size_t)(slash - gone_) : 0;
    if (!gone_[0] || strlen(at_) != folder || strncasecmp(gone_, at_, folder)) return;
    if (const int i = rows_.find(slash ? slash + 1 : gone_); i >= 0) rows_.drop(i);
}

bool Dig::plays(const char* path) const {
    Names n;
    return names(path, n) && songPlays(n);
}

// False: the file stays, for now or for good.
bool Dig::goes(bool now) {
    if (!now && p_.files().dropFile(nullptr, false) == FilesRead::More) return false;
    if (plays(gone_)) {   // a REDO, or a song since
        hide(gone_, false);
        gone_[0] = 0;
        p_.say(Toast::SongPlaysIt);
        return true;
    }
    const FilesRead r = p_.files().dropFile(gone_, now);
    if (r == FilesRead::More) return false;
    if (r == FilesRead::Failed) {
        hide(gone_, false);
        p_.say(p_.cardFailure());
    }
    gone_[0] = 0;
    return r == FilesRead::Whole;
}

bool Dig::back() {
    // something was done since, and UNDO is for that
    if (!gone_[0] || goneAt_ != p_.undoing().newest()) return false;
    const char* const slash = strrchr(gone_, '/');
    strcpy(on_, slash ? slash + 1 : gone_);
    hide(gone_, false);
    gone_[0] = 0;
    p_.say(Toast::KitBack, on_);
    if (state_ == State::Ready) read();
    return true;
}

// The name's letters that can be typed over: all it has and one more, as far as a path goes.
int Dig::stemMost() const {
    const int room = (int)sizeof to_ - 1 - stem_ - 4, len = (int)strlen(newName());
    return room < len + 1 ? room : len + 1;
}

void Dig::lift() {
    if (step_ != Step::No) {
        p_.say(Toast::FileMoving);
        return;
    }
    Names n;
    if (!puts() || !names(row_, n)) {
        p_.say(puts() ? Toast::PathTooLong : Toast::NotAWav);
        return;
    }
    if (!strncasecmp(n.path(), "FOLLY/", 6)) {
        p_.say(Toast::ShippedStays);
        return;
    }
    strcpy(from_, n.path());
    naming_ = false;
    p_.say(Toast::FileInHand, name(row_));
    p_.dirty();
}

static bool follys(const char* folder) { return !strcasecmp(folder, "FOLLY") || !strncasecmp(folder, "FOLLY/", 6); }

bool Dig::takes() const { return from_[0] && step_ == Step::No && state_ == State::Ready && !follys(at_); }

void Dig::paste() {
    if (state_ != State::Ready) return;
    if (step_ != Step::No || !from_[0]) {
        p_.say(step_ != Step::No ? Toast::FileMoving : Toast::NoFileInHand);
        return;
    }
    if (follys(at_)) {
        p_.say(Toast::FollysFolder);
        return;
    }
    const char* const slash = strrchr(from_, '/');
    const char* const file = slash ? slash + 1 : from_;
    const size_t folder = strlen(at_);
    if (folder + strlen(file) + 2 > sizeof to_) {
        p_.say(Toast::PathTooLong);
        return;
    }
    strcpy(to_, at_);
    if (folder) strcat(to_, "/");
    stem_ = (uint8_t)strlen(to_);
    strcat(to_, file);
    to_[strlen(to_) - 4] = 0;   // .wav
    stays_[0] = 0;
    cur_ = 0;
    naming_ = true;
    p_.dirty();
}

void Dig::go() {
    char* const s = stem();
    for (size_t n = strlen(s); n && s[n - 1] == ' ';) s[--n] = 0;
    if (*s == '.' || !s[strspn(s, " .")]) {   // Sample's list passes over a dot's
        p_.say(Toast::NameNeedsALetter);
        return;
    }
    if (gone_[0] && !goes(true)) return;   // its name may be the one
    strcat(s, from_ + strlen(from_) - 4);
    naming_ = false;
    done_ = 0;
    goRow_ = row_;
    step_ = Step::Copies;
    p_.say(Toast::FileMoving);
    p_.dirty();
}

bool Dig::listed(const char* path) const {
    Names n;
    return names(path, n) && p_.samples().find(n.key) >= 0;
}

// Before the songs are asked: nothing saved from here on names the old one.
void Dig::renames() {
    here_ = plays(from_);
    p_.files().movedFile(from_, to_);
    here_ |= listed(from_);   // no room for the new name
    asks();
}

void Dig::carry() {
    if (step_ == Step::Copies) {
        const int was = done_;
        const FilesRead r = p_.files().copySome(from_, to_, done_);
        if (done_ != was) p_.dirty();
        if (r == FilesRead::More) return;
        if (r == FilesRead::Failed) {
            p_.say(p_.cardFailure());
            to_[0] = 0;
            ends();
            return;
        }
        done_ = 100;
        step_ = Step::Looks;
        renames();
    }
    if (step_ == Step::Looks && ask_ == Ask::Known) arrives();
    if (step_ != Step::Drops) return;
    const FilesRead r = p_.files().dropFile(from_, false);
    if (r == FilesRead::More) return;
    if (r == FilesRead::Failed) p_.say(p_.cardFailure());
    else {
        hide(from_, true);
        p_.say(Toast::FileMoved, newName());
    }
    from_[0] = 0;
    ends();
}

// The song in hand keeps the old one too: its saves, and the work kept in case of a power cut, still name it.
void Dig::arrives() {
    here_ |= plays(from_);   // put on a lane while the songs were asked
    if (!here_ && !uses_ && !unread_) {
        step_ = Step::Drops;
        return;
    }
    p_.files().sampleAt(from_, true);
    Str<32> who;
    if (here_ && !uses_) who.add("THIS SONG");
    else usersOf(who);
    strcpy(stays_, who.c_str());
    p_.say(Toast::OldStays);
    from_[0] = 0;
    ends();
}

void Dig::ends() {
    step_ = Step::No;
    ask_ = Ask::No;
    p_.dirty();
    if (state_ != State::Ready) return;
    const size_t folder = strlen(at_);
    if (row_ < count()) strcpy(on_, name(row_));
    if (row_ == goRow_ && to_[0] && stem_ == folder + (folder ? 1 : 0) && !strncasecmp(to_, at_, folder))
        strcpy(on_, newName());
    read();
}

// Of a name, for LETTER: digits and signs are one.
static char letterOf(const char* name) {
    const char c = name[0] >= 'a' && name[0] <= 'z' ? (char)(name[0] - 32) : name[0];
    return c >= 'A' && c <= 'Z' ? c : '#';
}

void Dig::turn(Knob k, int way) {
    const uint32_t now = p_.clock().nowMs();
    if (naming_ && (k == Folder || k == Letter || k == Char)) {
        char* const s = stem();
        if (k == Folder) cur_ = (uint8_t)clampi(cur_ + way, 0, stemMost() - 1);
        if (k == Char) {
            const size_t n = strlen(s);
            if (cur_ >= n) {
                s[cur_] = ' ';
                s[cur_ + 1] = 0;
            }
            s[cur_] = nameChar(s[cur_], way);
        }
        if (k == Letter) {
            constexpr size_t kName = 24;
            if ((size_t)stem_ + kName + 4 >= sizeof to_) return;
            char name[kName] = "";
            strncpy(name, s, sizeof name - 1);
            made_.turn(name, sizeof name, projectMark(p_.clean()), way,
                       [&](uint32_t at, int step, Str<24>& out) { return nextName(p_.cardSlots(), at, step, out); });
            if (made_.made(name)) strcpy(s, name);
            else {   // the way back: its own, however long
                const char* const slash = strrchr(from_, '/');
                strcpy(s, slash ? slash + 1 : from_);
                s[strlen(s) - 4] = 0;
            }
            cur_ = 0;
        }
        p_.dirty();
        return;
    }
    switch (k) {
        case Scroll: move(way); return;
        case Scroll3: move(3 * way); return;
        case Folder:
            if (state_ != State::Ready || now - wentAt_ < kDoorMs) return;
            if (way < 0 && !up()) p_.say(Toast::NoFolderAbove);
            else if (way < 0) out();
            else if (row_ < up() || row_ >= count() || kind(row_) != FileKind::Folder) p_.say(Toast::NotAFolder);
            else into(name(row_));
            wentAt_ = now;
            return;
        case Letter: {   // to the first row of the next letter, or of this one
            if (state_ != State::Ready || !count()) return;
            const auto same = [&](int a, int b) {
                return kind(a) == kind(b) || (kind(a) != FileKind::Folder && kind(b) != FileKind::Folder)
                    ? letterOf(name(a)) == letterOf(name(b))
                    : false;
            };
            int r = row_;
            if (way > 0) {
                while (r < count() && same(r, row_)) ++r;
                if (r == count()) r = row_;
            } else {
                if (r > 0) --r;
                while (r > 0 && same(r - 1, r)) --r;
            }
            if (r != row_) to(r);
            return;
        }
        default: return;
    }
}

bool Dig::place(int& value, int& lo, int& hi) const {
    value = row_;
    lo = 0;
    hi = count() ? count() - 1 : 0;
    return true;
}

void Dig::cell(Knob k, Cell& c) const {
    const bool on = state_ == State::Ready && row_ < count();
    if (naming_) switch (k) {
            case Folder:
                c.label.add("CURSOR");
                c.value.num(cur_ + 1).ch('/').num(stemMost());
                return;
            case Char: {
                const char ch = cur_ < strlen(newName()) ? newName()[cur_] : ' ';
                c.label.add("CHARACTER");
                c.value.add(ch != ' ' ? Str<2>().ch(ch).c_str() : "SPACE");
                return;
            }
            case Letter:
                c.label.add("NAME");
                c.value.add(made_.made(newName()) ? "MADE UP" : "ITS OWN");
                return;
            case Ok:
                c.label.add(GLYPH_OK);
                c.value.add("MOVES IT");
                c.ro = true;
                return;
            default: break;
        }
    switch (k) {
        case Folder: {
            const char* const slash = strrchr(at_, '/');
            c.label.add("FOLDER");
            c.value.add(!at_[0] ? "THE CARD" : slash ? slash + 1 : at_);
            return;
        }
        case Letter:
            c.label.add("LETTER");
            if (on && row_ >= up()) c.value.ch(letterOf(name(row_)));
            else c.value.add("-");
            return;
        case Scroll:
        case Scroll3:
            c.label.add(k == Scroll ? "SCROLL" : "SCROLL x3");
            c.value.num(on ? row_ + 1 : 0).ch('/').num(count());
            return;
        case Ok:
            c.label.add(GLYPH_OK);
            c.value.add(!on                                  ? "-"
                            : kind(row_) == FileKind::Folder ? "OPENS IT"
                            : kind(row_) == FileKind::Wav    ? "PUTS IT ON"
                            : kind(row_) == FileKind::Song   ? "OPENS IT"
                                                             : "NOT A WAV");
            c.ro = true;
            return;
        case Room: {
            c.label.add("CARD ROOM");
            const int64_t left = p_.files().bytesLeft();
            if (left < 0) c.value.add("-");
            else if (left < 1000000000) c.value.num((long)(left / 1000000)).add(" MB");
            else c.value.fixed((float)(int32_t)(left / 1000000) * 0.001f, 1).add(" GB");
            c.ro = true;
            return;
        }
        case Char: return;
    }
}

}   // namespace app
