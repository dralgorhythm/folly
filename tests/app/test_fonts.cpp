// The packed fonts (gfx/FontBits.h): what the board unpacks is what tools/gen_fonts.py packed. And every card's name fits its card in them.
#include <stdio.h>

#include <algorithm>
#include <sstream>
#include <string>

#include "app/Cards.h"
#include "app/ProjectFile.h"
#include "gfx/Canvas.h"
#include "gfx/FontBits.h"
#include "gfx/fonts/Fonts.h"
#include "app/Deck.h"

// The lines `s` takes as wrapText breaks it (gfx/pages/Page.cpp), and the width of its widest one.
static int linesOf(const gfx::Font& f, const char* s, int w, int& widest) {
    std::istringstream in(s);
    std::string word, line;
    int lines = 1;
    widest = 0;
    while (in >> word) {
        const std::string more = line.empty() ? word : line + ' ' + word;
        if (!line.empty() && gfx::Canvas::measure(f, more.c_str()) > w) { ++lines; line = word; }
        else line = more;
        widest = std::max(widest, gfx::Canvas::measure(f, line.c_str()));
    }
    return lines;
}

// A card in the hand is 84 px wide and one on the table 216, less the room at its sides (gfx/pages/Hand.cpp drawCard).
static int cardNames() {
    int bad = 0;
    for (const app::CardDef& d : app::kDeck) {
        int small = 0, big = 0;
        const int ns = linesOf(gfx::fonts::kDisplay600_16, d.name, 84 - 8, small), nb = linesOf(gfx::fonts::kDisplay700_22, d.name, 216 - 16, big);
        if (ns <= 3 && small <= 84 - 8 && nb <= 2 && big <= 216 - 16) continue;
        ++bad;
        printf("FAIL the card \"%s\": %d lines, %d px in the hand (3, 76); %d lines, %d px on the table (2, 200)\n", d.name, ns, small, nb, big);
    }
    return bad;
}

int main() {
    gfx::unpackFonts();
    const uint8_t* const first = gfx::fontBits;
    const uint32_t crc = app::crc32(first, gfx::fonts::kBitsSize);
    const uint32_t glyphs = app::crc32(gfx::fontGlyphs, gfx::fonts::kFaceCount * gfx::kGlyphs * sizeof(gfx::Glyph));
    gfx::unpackFonts();
    const bool good = crc == gfx::fonts::kBitsCrc && glyphs == gfx::fonts::kGlyphsCrc && gfx::fontBits == first;
    printf("fonts: %zu bytes, crc %08X, %s\n", gfx::fonts::kBitsSize, (unsigned)crc, good ? "ok" : "NOT what was packed: tools/gen_fonts.py and gfx/FontBits.cpp disagree");
    return !good || cardNames();
}
