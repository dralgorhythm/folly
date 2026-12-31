#include "gfx/SampleWave.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// FILES on SOUNDS: a folder's rows on the left, what the cursor is on at the right.
constexpr int kListX = 52, kListW = 520, kTopY = 68, kBoxH = 368, kHeadH = 34, kRowH = 33, kRows = 10;
constexpr int kLookX = 588, kLookW = 320, kLookMid = kLookX + kLookW / 2, kFootY = kTopY + kBoxH - 30;
static_assert(kHeadH + kRows * kRowH <= kBoxH);

static void folderMark(Canvas& cv, int x, int y, uint32_t c) {
    cv.fill(x, y, 9, 4, c, 255, 1);
    cv.fill(x, y + 3, 22, 13, c, 255, 2);
}

// The lanes that play it, right to left from `right`; returns the left edge.
static int laneMarks(Canvas& cv, const Ui& ui, int row, int right, int y) {
    char key[kSamplePathMax];
    if (!ui.browse().dig().key(row, key)) return right;
    Str<2 * kSamplePathMax> whole;   // its key where FOLLY/SAMPLES has one of the same name
    whole.ch('/').add(ui.browse().dig().folder()).ch('/').add(ui.browse().dig().name(row));
    const SampleLib& lib = ui.samples();
    for (int l = kLanes - 1; l >= 0; --l) {
        const int s = samplerOf(ui.project(), l) ? sampleOf(ui.project(), l) : -1;
        const char* const path = s < 0 || s >= lib.count ? nullptr : lib.items[s].path;
        if (!path || (strcasecmp(path, key) && strcasecmp(path, whole.c_str()))) continue;
        Text no;
        no.num(l + 1);
        right -= 24;
        cv.fill(right, y, 20, 20, kPartHex[l], 255, 4);
        cv.text(F::kDisplay600_16, right + 10, y - 1, no.c_str(), kDark, Align::Center);
    }
    return right;
}

static void say(Canvas& cv, int y, const char* line, uint32_t c) {
    cv.text(F::kMono400_16, kLookMid, y, line, c, Align::Center, 0, kLookW - 16);
}

// The new name, a letter a cell.
static void drawNaming(Canvas& cv, const Dig& d, uint32_t acc) {
    constexpr int kCell = 11, kPerLine = 27, kLines = 5, kLineH = 34, kX = kLookMid - kCell * kPerLine / 2;
    const char* const name = d.newName();
    const int n = (int)strlen(name), at = d.cursor(), line = at / kPerLine,
              from = line >= kLines ? line - kLines + 1 : 0;
    cv.text(F::kDisplay700_22, kLookMid, kTopY + 44, "NAME IT", acc, Align::Center, kLs02);
    for (int i = from * kPerLine; i <= n && i < (from + kLines) * kPerLine; ++i) {
        const int x = kX + i % kPerLine * kCell, y = kTopY + 92 + (i / kPerLine - from) * kLineH;
        const bool on = i == at;
        if (on) cv.fill(x, y - 2, kCell, 26, acc, 255, 3);
        else cv.fill(x + 1, y + 22, kCell - 2, 2, kLine);
        if (i < n)
            cv.text(F::kMono400_16, x + kCell / 2, y, Str<2>().ch(name[i]).c_str(), on ? kDark : kInk, Align::Center);
    }
    say(cv, kTopY + 274, "WAS", kDim);
    say(cv, kTopY + 296, d.inHand(), kDim);
    cv.text(F::kDisplay600_16, kLookMid, kFootY, GLYPH_OK " MOVES IT HERE", kInk, Align::Center);
}

// The file in hand, or on its way: over what the cursor is on.
static void drawInHand(Canvas& cv, const Dig& d, uint32_t acc) {
    const char* const slash = strrchr(d.inHand(), '/');
    Text t;
    if (d.moving() >= 0) t.add("MOVING IT  ").num(d.moving()).ch('%');
    else if (*d.inHand()) t.add("IN HAND  ").add(slash ? slash + 1 : d.inHand());
    if (t.empty()) return;
    cv.text(F::kDisplay600_16, kLookMid, kTopY + 7, t.c_str(), acc, Align::Center, 0, kLookW - 24);
    if (d.moving() > 0) cv.fill(kLookX + 12, kTopY + 30, (kLookW - 24) * d.moving() / 100, 3, acc);
    Str<32> who;
    d.users(who);   // has the same line
    if (d.takes() && who.empty())
        cv.text(F::kDisplay600_16, kLookMid, kFootY, "P + " GLYPH_OK " PUTS IT HERE", acc, Align::Center);
}

static void drawLook(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Dig& d = ui.browse().dig();
    const int row = d.row(), mid = kTopY + 78;
    const char* const name = d.name(row);
    const bool folder = d.kind(row) == FileKind::Folder, up = folder && !strcmp(name, ".."),
               song = d.kind(row) == FileKind::Song;
    if (folder) {
        cv.fill(kLookMid - 46, mid - 32, 40, 14, acc, 255, 4);
        cv.fill(kLookMid - 46, mid - 22, 92, 58, acc, 255, 6);
    } else if (const int8_t* const loud = sampleWave(&ui.samples(), d.heard())) {
        constexpr int kBars = kSampleBars / 2, kPitch = 3;
        const int most = d.moving() >= 0 || *d.inHand() ? 40 : 52;   // under drawInHand's line
        for (int k = 0; k < kBars; ++k) {
            const int8_t a = loud[2 * k], b = loud[2 * k + 1];
            const int h = 2 + (a > b ? a : b) * most / 127;
            cv.fill(kLookMid - kBars * kPitch / 2 + k * kPitch, mid - h, 2, 2 * h, acc);
        }
    } else cv.fill(kLookMid - 120, mid - 1, 240, 2, kLine);
    const int lines = wrapText(cv, F::kDisplay700_22, kLookX + 12, kTopY + 156, kLookW - 24, 28, 3,
                               up ? "UP ONE FOLDER" : name, kInk, Align::Center);
    int y = kTopY + 162 + lines * 28;
    if (folder) return;
    if (ui.browse().tries()) trialTag(cv, kLookMid + trialTagW() / 2, kFootY - 38);
    const FileLook* const l = d.look();
    if (!l) return;
    Text a, b;
    if (l->frames) {
        a.fixed((double)l->frames / l->rate, 2).add(" s" GLYPH_DOT).fixed(l->rate * 0.001, 1).add(" kHz");
        b.num(l->bits)
            .add(" bit" GLYPH_DOT)
            .add(l->channels == 1       ? "mono"
                     : l->channels == 2 ? "stereo"
                                        : "many")
            .add(GLYPH_DOT);
    }
    if (l->bytes < 1000000) b.num((long)((l->bytes + 999) / 1000)).add(" KB");
    else b.fixed(l->bytes * 0.000001, 1).add(" MB");
    if (!l->frames) a.add(song ? "A SONG" : d.kind(row) == FileKind::Wav ? "A WAV FOLLY CAN'T PLAY" : "NOT A WAV");
    say(cv, y, a.c_str(), l->frames || song ? kDim : kWarn);
    say(cv, y += 22, b.c_str(), kDim);
    Str<32> who;
    d.users(who);
    cv.text(F::kDisplay600_16, kLookMid, kFootY, who.c_str(), kInk, Align::Center, 0, kLookW - 16);
}

void drawFiles(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Dig& d = ui.browse().dig();
    cv.fill(kListX, kTopY, kListW, kBoxH, kScreenBg, 225, 8);
    cv.fill(kLookX, kTopY, kLookW, kBoxH, kScreenBg, 225, 8);
    // the end of a long way down is what tells folders apart
    const char* at = d.folder();
    Text way;
    if (strlen(at) > 40) {
        at += strlen(at) - 40;
        if (const char* const slash = strchr(at, '/')) at = slash + 1;
        way.add(GLYPH_ELLIPSIS " / ");
    } else way.add("THE CARD").add(*at ? " / " : "");
    for (; *at; ++at) *at == '/' ? way.add(" / ") : way.ch(*at);
    cv.text(F::kDisplay600_16, kListX + 14, kTopY + 7, way.c_str(), acc, Align::Left, kLs02, kListW - 28);
    const int n = d.count();
    if (!n) {
        const char* const why = d.state() == Dig::State::NoCard ? "NO CARD"
            : d.state() == Dig::State::Failed                   ? "THIS FOLDER CAN'T BE READ"
            : d.state() == Dig::State::Ready                    ? "NOTHING IN THIS FOLDER"
                                                                : "READING";
        cv.text(F::kDisplay700_22, kListX + kListW / 2, kTopY + 170, why, kInk, Align::Center, kLs02);
        if (d.naming()) drawNaming(cv, d, acc);
        else drawInHand(cv, d, acc);
        return;
    }
    int from = d.row() - kRows / 2;
    if (from > n - kRows) from = n - kRows;
    if (from < 0) from = 0;
    for (int r = from; r < n && r < from + kRows; ++r) {
        const int y = kTopY + kHeadH + (r - from) * kRowH;
        const bool on = r == d.row(), folder = d.kind(r) == FileKind::Folder, plays = d.kind(r) != FileKind::Other;
        if (on) cv.fill(kListX + 6, y, kListW - 22, kRowH - 2, acc, 255, 5);
        const uint32_t ink = on ? kDark : folder ? acc : plays ? kInk : kOffText;
        if (folder) folderMark(cv, kListX + 16, y + 7, ink);
        const int right = laneMarks(cv, ui, r, kListX + kListW - 22, y + 5);
        cv.text(F::kDisplay600_16, kListX + (folder ? 46 : 16), y + 5, d.name(r), ink, Align::Left, 0,
                right - kListX - (folder ? 56 : 26));
    }
    if (n > kRows) {
        constexpr int kTrack = kRows * kRowH - 4;
        const int h = kTrack * kRows / n > 16 ? kTrack * kRows / n : 16;
        cv.fill(kListX + kListW - 11, kTopY + kHeadH, 4, kTrack, kLine, 255, 2);
        cv.fill(kListX + kListW - 11, kTopY + kHeadH + (kTrack - h) * from / (n - kRows), 4, h, kDim, 255, 2);
    }
    if (d.naming()) {
        drawNaming(cv, d, acc);
        return;
    }
    drawInHand(cv, d, acc);
    drawLook(cv, ui, acc);
}

}   // namespace gfx::page
