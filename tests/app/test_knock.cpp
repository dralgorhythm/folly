// The knock (app/Knock.h): it knocks and waits, answers what was played and not a recording of it, and never talks over the player.
#include <initializer_list>
#include <vector>

#include "app/Knock.h"
#include "../core/Check.h"

using namespace app;

namespace {
Rhythm of(std::initializer_list<int> at) {
    Rhythm r;
    int lane = 0;
    for (int t : at) r.add((uint32_t)t, (uint8_t)(lane++ % 3), 100);
    return r;
}
bool same(const Rhythm& a, const Rhythm& b) {
    if (a.n != b.n) return false;
    for (int i = 0; i < a.n; ++i) if (a.hit[i].at != b.hit[i].at) return false;
    return true;
}
struct Heard { uint32_t at; uint8_t lane; };
// The main loop, a pass every 7 ms, from `t` to `end`
std::vector<Heard> run(Knock& k, uint32_t& t, uint32_t end) {
    std::vector<Heard> out;
    for (; (int32_t)(end - t) > 0; t += 7) while (const Rhythm::Hit* h = k.tick(t)) out.push_back({t, h->lane});
    return out;
}
const Rhythm kThree = of({0, 450, 900});

void testKnocksAndWaits() {
    Knock k;
    uint32_t t = 0xfffff000u;   // (the clock wraps on the way)
    const uint32_t t0 = t;
    k.open(t, kThree);
    const auto h = run(k, t, t0 + 60000);
    ok(h.size() == 3u * Knock::kKnocks, "it knocks three times by itself, then keeps quiet");
    ok(h[0].at - t0 < 8 && h[1].at - t0 - 450 < 8 && h[2].at - t0 - 900 < 8, "in its rhythm, across the clock's wrap");
    ok(h[3].at - h[2].at > 3000, "with time to answer in between");
    k.hit(t, 5, 100);
    const uint32_t t1 = t;
    const auto a = run(k, t, t + 5000);
    ok(a.size() >= 2 && a[0].lane == 5, "after that, one hit still gets an answer, on its lane");
    ok(a[0].at - t1 >= Knock::kShortestWait, "not before the player has stopped");
}

void testAnswers() {
    const Rhythm a = of({0, 300, 600, 1200}), b = of({0, 600, 900, 1200}), c = of({0, 300, 900, 1200});
    ok(!same(answerTo(a), a) && !same(answerTo(b), b) && !same(answerTo(c), c), "an answer is never what was played");
    ok(!same(answerTo(a), answerTo(b)) && !same(answerTo(b), answerTo(c)) && !same(answerTo(a), answerTo(c)), "another rhythm, another answer");
    const Rhythm loose = of({0, 312, 590, 1215});
    ok(answerTo(loose).n == answerTo(a).n, "played again a little unevenly, it is answered the same way");
    // every rhythm of two to six hits on a grid of eight
    int bad = 0, still = 0, one = 0, two = 0;
    for (int m = 0; m < 128; ++m) {
        Rhythm r = of({0});
        for (int i = 0; i < 7; ++i) if (m >> i & 1) r.add((uint32_t)(i + 1) * 200, 1, 90);
        const Rhythm x = answerTo(r), y = answerTo(r);
        still += same(x, r);
        ++(x.n - r.n == 1 ? one : two);
        bad += !same(x, y) || x.n <= r.n || x.hit[0].at != 0;
        for (int i = 0; i + 1 < r.n; ++i) bad += x.hit[i].at != r.hit[i].at;   // (it is still yours up to its ending)
        int added = 0;
        for (int i = 0; i < x.n; ++i) added += x.hit[i].added;
        bad += added != x.n - r.n;   // (and it says which hits are its own)
        for (int i = 0; i + 1 < x.n; ++i) bad += x.gap(i) < 90;
    }
    ok(still == 0, "of 128 rhythms, none comes back as it was");
    ok(one > 30 && two > 30, "some get one hit more, some two");
    ok(bad == 0, "and each answer is steady, whole and playable");
}

void testTakesTurns() {
    Knock k;
    uint32_t t = 1000;
    k.open(t, kThree);
    run(k, t, 1000 + 500);   // two of its three
    k.hit(t, 2, 100);
    ok(k.turn() == Knock::Who::You, "a hit takes the turn");
    ok(run(k, t, t + Knock::kShortestWait - 20).empty(), "and the third knock never comes");
    ok(!run(k, t, t + 2000).empty() && k.turn() == Knock::Who::Nobody, "then the far side answers, and it is nobody's turn");
    // a player who never stops is never answered, and what is kept is the end of it
    int over = 0;
    for (int i = 0; i < 100; ++i) { k.hit(t, (uint8_t)(i % 10), 100); over += (int)run(k, t, t + 250).size(); }
    ok(over == 0, "nothing comes while somebody plays");
    const auto a = run(k, t, t + 9000);
    ok(k.heard().n >= 1 && k.heard().n <= Rhythm::kMax && !a.empty() && a.size() <= (size_t)Rhythm::kMax, "a long one is answered from its end");
    k.hit(t, 1, 100);
    k.close();
    k.hit(t, 1, 100);
    ok(run(k, t, t + 9000).empty() && k.turn() == Knock::Who::Nobody, "closed, it says nothing");
}
}  // namespace

int main() {
    testKnocksAndWaits();
    testAnswers();
    testTakesTurns();
    return done();
}
