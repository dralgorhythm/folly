"""Plants that grow in Minnesota, for the painters here. A picture's own light and colours are the caller's: `side` is
where its lamp stands (-1 left, 1 right). A plant's height goes by its foot: a metre is (foot - horizon) / 1.6 art pixels.
"""
from cast import *

def rice(p, stems, seed, stem, leaf, grain, dull, side, foot=H):
    """Wild rice standing in water. `stems`: (x, height) each. A tight upright head, open branches below it, and
    ribbon leaves low down; the grain on the lamp's side is lit."""
    R = rng(seed)
    for x, tall in stems:
        lean = int(R.integers(-2, 3)); at = lambda k: x + int(lean * (k / tall) ** 2); head = max(2, tall // 11)
        for s in (-1, 1):
            n = int(tall * (.3 + .25 * R.random()))
            for k in range(n): u = at(k) + int(s * tall * .13 * (k / n) ** 2); p.rect(u, foot - 1 - k, u + 1, foot - k, leaf)
        for k in range(tall): p.rect(at(k), foot - 1 - k, at(k) + 1, foot - k, stem)
        u, top = at(tall), foot - tall
        p.rect(u, top - head, u + 1, top, grain)
        for k in range(head):
            s = 1 if k % 2 else -1; y = top + 1 + 2 * k; reach = 2 + (k + x) % 2 if tall > 30 else 1
            for q in range(1, reach + 1): p.rect(u + s * q, y + q // 2, u + s * q + 1, y + q // 2 + 1, grain if s == side else dull)
