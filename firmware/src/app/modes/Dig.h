#ifndef __APP_MODES_DIG_H
#define __APP_MODES_DIG_H

#include "app/Binding.h"
#include "app/Cell.h"
#include "app/FileRows.h"
#include "app/SampleLib.h"
#include "app/Fmt.h"
#include "app/roles/CardFiles.h"

// FILES, the stop left of KITS on SOUNDS: the card's own folders and files. A row rested on is heard; three bars opens
// a folder, or puts a WAV on the lane, whatever its engine. The rows lie in the workroom's part behind the card's: a
// MIDI export may write over them, so they are read again each time the page comes back.
namespace app {

class Panel;

class Dig {
   public:
    enum class State : uint8_t { Shut, Reading, Ready, NoCard, Failed };
    enum Knob : uint8_t { Folder, Letter, Scroll, Scroll3, Ok, Room };

    explicit Dig(Panel& p) : p_(p) {}

    void open();
    void shut();
    void tick();   // every pass while open
    void move(int by);
    void press();   // three bars
    void clear();   // the small ring and three bars: asks, then deletes
    // UNDO. The file goes from the card only when FILES is left, or another one is deleted. False: nothing to bring
    // back
    bool back();
    void turn(Knob k, int way);
    void cell(Knob k, Cell& c) const;
    bool place(int& value, int& lo, int& hi) const;

    State state() const { return state_; }
    int row() const { return row_; }
    int count() const { return state_ == State::Ready ? rows_.count() + up() : 0; }
    const char* name(int row) const { return row < up() ? ".." : rows_.name(row - up()); }
    FileKind kind(int row) const { return row < up() ? FileKind::Folder : rows_.kind(row - up()); }
    const char* folder() const { return at_; }   // from the card's root; "": the root
    bool key(int row, char (&out)[kSamplePathMax]) const;   // as a song names it. False: no file, or too long
    // what the file under the cursor is; null: not looked at yet
    const FileLook* look() const { return looked_ ? &look_ : nullptr; }
    int shown();   // Panel::shownSample: the file under the cursor joins the list
    bool stands() const { return rests_ || heard_ >= 0; }   // on a WAV, heard or about to be
    int heard() const { return heard_; }   // its sample, for its picture; -1: none
    // Who else plays the file under the cursor. Empty until it was asked to go
    void users(Str<32>& out) const;
    bool puts() const { return state_ == State::Ready && row_ < count() && kind(row_) == FileKind::Wav; }

   private:
    int up() const { return at_[0] ? 1 : 0; }
    void read();
    void ready();
    void into(const char* name);
    void out();
    void to(int row);
    void rested();
    void put();
    struct Names {
        char key[kSamplePathMax], whole[kSamplePathMax];
        const char* path() const { return whole + 1; }
    };
    bool names(int row, Names& out) const;   // false: no song can name it
    bool songPlays(const Names& n) const;   // the song in hand
    __attribute__((noinline)) bool gonePlays() const;   // its names lie on the stack only while it asks
    void hide(const char* path, bool on);
    static constexpr uint32_t kReadMs = 600;   // a press counts once the answer can have been read
    uint32_t knownAt_ = 0;
    void look();   // through one more song or sound
    void hidden();   // the file on its way out is no row
    bool goes(bool now);
    bool path(int row, char* to, size_t size) const;

    Panel& p_;
    FileRows rows_;
    State state_ = State::Shut;
    char at_[kSamplePathMax] = "";
    char on_[kSamplePathMax] = "";   // the row to find once the folder is read; "": its first
    int row_ = 0;
    uint32_t card_ = 0;   // CardFiles::cardNow as it was read
    uint32_t movedAt_ = 0, wentAt_ = 0;
    bool rests_ = false, looked_ = false;
    int heard_ = -1;
    FileLook look_;
    enum class Ask : uint8_t { No, Looks, Known } ask_ = Ask::No;
    uint32_t askUntil_ = 0;
    int asksAt_ = 0;   // CardFiles::songUse's place, then the player's sounds
    bool asksSounds_ = false;
    int uses_ = 0, unread_ = 0;
    int16_t lastUse_ = -1, lastUnread_ = -1;   // a song counts once
    char user_[24] = "";
    char gone_[kSamplePathMax - 1] = "";   // deleted, and still on the card
    uint32_t goneAt_ = 0;   // Undo::newest then
};

}   // namespace app

#endif
