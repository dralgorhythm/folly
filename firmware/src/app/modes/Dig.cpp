#include "app/modes/Dig.h"

#include <string.h>

#include "app/Fmt.h"
#include "app/Panel.h"
#include "app/Workroom.h"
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
    rests_ = looked_ = false;
    heard_ = -1;
}

void Dig::read() {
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
    if (state_ == State::Shut) return;
    if (p_.files().cardNow() != card_) {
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
    const int at = on_[0] ? rows_.find(on_) : -1;
    row_ = at >= 0 ? at + up() : on_[0] || !rows_.count() ? 0 : up();
    on_[0] = 0;
    if (rows_.cut()) p_.say(Toast::FilesFit, rows_.count());
    to(row_);
}

void Dig::to(int row) {
    const uint32_t now = p_.clock().nowMs();
    row_ = row;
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
    if (const ToastMsg why = p_.browser().auditionSoon(heard_)) p_.say(why);
}

void Dig::move(int by) {
    if (state_ != State::Ready || !count()) return;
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

void Dig::put() {
    char at[2 * kSamplePathMax];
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
    char key[kSamplePathMax];
    if (!SampleLib::keyOfFile(at, key)) {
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

// Of a name, for LETTER: digits and signs are one.
static char letterOf(const char* name) {
    const char c = name[0] >= 'a' && name[0] <= 'z' ? (char)(name[0] - 32) : name[0];
    return c >= 'A' && c <= 'Z' ? c : '#';
}

void Dig::turn(Knob k, int way) {
    const uint32_t now = p_.clock().nowMs();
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
    }
}

}   // namespace app
