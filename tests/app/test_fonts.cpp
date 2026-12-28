// The board unpacks what tools/gen_fonts.py packed (gfx/FontBits.h), and every card's name fits its card.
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

// As wrapText breaks it (gfx/pages/Page.cpp).
static int linesOf(const gfx::Font& f, const char* s, int w, int& widest) {
    std::istringstream in(s);
    std::string word, line;
    int lines = 1;
    widest = 0;
    while (in >> word) {
        const std::string more = line.empty() ? word : line + ' ' + word;
        if (!line.empty() && gfx::Canvas::measure(f, more.c_str()) > w) {
            ++lines;
            line = word;
        } else line = more;
        widest = std::max(widest, gfx::Canvas::measure(f, line.c_str()));
    }
    return lines;
}

// px, as gfx/pages/Hand.cpp drawCard: 84 in the hand, 216 on the table, less the sides.
static int cardNames() {
    int bad = 0;
    for (const app::CardDef& d : app::kDeck) {
        int small = 0, big = 0;
        const int ns = linesOf(gfx::fonts::kDisplay600_16, d.name, 84 - 8, small),
                  nb = linesOf(gfx::fonts::kDisplay700_22, d.name, 216 - 16, big);
        if (ns <= 3 && small <= 84 - 8 && nb <= 2 && big <= 216 - 16) continue;
        ++bad;
        printf("FAIL the card \"%s\": %d lines, %d px in the hand (3, 76); %d lines, %d px on the table (2, 200)\n",
               d.name, ns, small, nb, big);
    }
    return bad;
}

int main() {
    gfx::unpackFonts();
    const uint8_t* const first = gfx::fontBits;
    const uint32_t crc = core::crc32(first, gfx::fonts::kBitsSize);
    const uint32_t glyphs = core::crc32(gfx::fontGlyphs, gfx::fonts::kFaceCount * gfx::kGlyphs * sizeof(gfx::Glyph));
    gfx::unpackFonts();
    const bool good = crc == gfx::fonts::kBitsCrc && glyphs == gfx::fonts::kGlyphsCrc && gfx::fontBits == first;
    printf("fonts: %zu bytes, crc %08X, %s\n", gfx::fonts::kBitsSize, (unsigned)crc,
           good ? "ok" : "NOT what was packed: tools/gen_fonts.py and gfx/FontBits.cpp disagree");
    return !good || cardNames();
}
