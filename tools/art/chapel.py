#!/usr/bin/env python3
"""SINGER's place: the chapel by the circle of stones, and four singers in the glass of its window. python3 chapel.py OUT.png CAST.png, then tools/bake_backdrop.py each of them. The scene
(gfx/scenes/Chapel.cpp) stands the singers in their panes as high as their notes and lights each as it sings: so the cast has one with short hair and one with long, all colours by name (INKS, in the
sheet's first row), Fern on the bench for the lane's own voice (six ways from lying to sitting, and her head by itself: level, half up, up, and howling), nine books from shut to wide open with the sleeves that hold them, and the arch over the outer panes once more, for what of a singer would stand out of the glass."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import pets
D0, D1, D2, D3, D4, INK, WOOD0, WOOD1, ROSE, BLUE, MAUVE, SKY, TEAL, STAR, AMBER, FERN = range(16)
PAL = [0x0f1230, 0x1c1f42, 0x292852, 0x3a3364, 0x5a4883, 0x0c1030, 0x38203a, 0x4c2c3c, 0x83506a, 0x313873, 0x8b5d94, 0x26305a, 0x28586c, 0xffe6b8, 0x7a5440, 0xa04c28]
GX, GY, GW, GH, SPRING, PAGE = 86, 24, 148, 112, 58, 150   # the glass, and where its arch begins; the page's scene ends at PAGE. As the scene has them
def arch(p, g):   # the glass, `g` larger all round
    x, y = p.xx - GX, p.yy - GY; c = GW / 2.; return ((y >= SPRING) & (y < GH + g * .6) & (x >= -g) & (x < GW + g)) | ((y < SPRING) & (((x + .5 - c) / (c + g)) ** 2 + ((y - SPRING) / (SPRING + g + 0.)) ** 2 < 1))
SPLAY = ((11, D0), (9, D4), (6, D3), (3, D2), (1, INK))
def room():
    p = Pic(PAL); r = rng(8); p.a[:] = D1; near = np.clip(1.25 - np.hypot((p.xx - 160) / 1.5, p.yy - 80) / 78., 0, 1)
    for row, y in enumerate(range(-4, 132, 12)):
        x = -(row % 2) * 11
        while x < W:
            n = int(17 + r.random() * 11); c = D1 if r.random() < .6 else D2; p.rect(x, y, x + n - 1, y + 11, c); p.rect(x, y, x + n - 1, y + 1, c + 1); p.rect(x, y + 11, x + n, y + 12, D0); p.rect(x + n - 1, y, x + n, y + 12, D0); x += n
    for level in (1, 2): m = (near > .28 * level) & (p.a <= D2) & (p.a > D0) & (p.yy < 131); p.dither(m & (p.a == D1), D2, level); p.dither(m & (p.a == D2) & (near > .7), D3, level - 1)   # its light on the stones round it
    for g, c in SPLAY: p.m(arch(p, g), c)
    glass = arch(p, 0)
    for k in range(4):   # each pane's sky, in rays from where a singer's head is
        x = p.xx - GX - (k + .5) * 37 + .5; ray = np.round(np.arctan2(p.yy - 74., x) / (2 * math.pi) * 12 + .25).astype(int) % 2 == 0; m = glass & (np.abs(x) < 18.5); a, b = ((SKY, BLUE), (D3, D4))[k % 2]
        p.m(m & ray, a); p.m(m & ~ray, b); p.m(m & (ray != np.roll(ray, 1, 1)), INK); p.m(m & (np.abs(x) > 17.4), INK)
    p.rect(GX - 14, GY + GH + 4, GX + GW + 14, GY + GH + 9, D4); p.rect(GX - 14, GY + GH + 8, GX + GW + 14, GY + GH + 10, D0)
    # the open door: the meadow and its stones
    at = lambda w, h, y0: (np.abs(p.xx - 289.5) < w) & (p.yy < 142) & ((p.yy >= 88) | (((p.xx - 289.5) / w) ** 2 + ((p.yy - 88) / float(h)) ** 2 < 1)) & (p.yy >= y0)
    p.m(at(23, 24, 64), D3); p.m(at(23, 24, 64) & (p.xx < 270), D4); d = at(18, 18, 70); p.m(d, BLUE)
    for y, c in ((86, D4), (95, MAUVE), (102, ROSE)): p.m(d & (p.yy > y), c); p.dither(d & (p.yy > y - 3) & (p.yy <= y), c, 2)
    p.m(d & (p.yy > 108 - 2 * np.sin(p.xx / 9.)), BLUE); p.m(d & (p.yy > 116), SKY)
    for x, y in ((279, 82), (286, 76), (298, 80), (303, 90), (292, 88)): p.a[y, x] = STAR
    for x, y, w, h in ((277, 104, 5, 13), (289, 101, 5, 13), (301, 105, 5, 14), (283, 114, 7, 18), (297, 115, 7, 18)): m = d & (p.xx >= x) & (p.xx < x + w) & (p.yy >= y + np.abs(p.xx - x - w // 2) // 2) & (p.yy < y + h); p.m(m, D0); p.m(m & (p.xx < x + max(1, w // 3)) & (p.yy > y), ROSE)
    # the floor, and the window's colours on it
    p.rect(0, 142, W, H, D0)
    for j in range(H - 143):
        y = 143 + j; u = (np.arange(W) + .5 - 160) / (1 + j * .014) + GW / 2; q = u / GW * 4; k = np.clip(q.astype(int), 0, 3); on = (u >= 0) & (u < GW) & (np.abs(q - np.round(q)) > .05); light = np.array([ROSE, BLUE, AMBER, TEAL])[k]
        keep = on & ((np.arange(W) + (y % 2) * 2) % 4 < (3 if j < 8 else 2 if j < 20 else 1) + (np.abs((q % 1) - .5) < .22)); p.a[y][on] = D2 if j < 24 else D1; p.a[y][keep] = light[keep]
    for y in (142, 151, 163): p.rect(0, y, W, y + 1, INK)
    for x0, y0, x1, y1, c in ((8, 108, 12, 146, WOOD1), (66, 108, 70, 146, WOOD1), (8, 112, 70, 117, WOOD1), (8, 112, 70, 113, ROSE), (8, 122, 70, 127, WOOD1), (8, 122, 70, 123, ROSE), (12, 127, 17, 146, WOOD0), (61, 127, 66, 146, WOOD0)): p.rect(x0, y0, x1, y1, c)
    return p
# ---- the cast. INKS, by their place in the first row: the scene gives the first five their colours, singer by singer; as they stand they are Fern's
CLEAR, ROBE, ROBE1, HAIR, GOLD, RIM, CREAM, SKIN, SKIN1, LEAD, BROWN, LINE, S0, S1, S2, S3 = range(16)
CPAL = [0xff00ff, 0xa04c28, 0x64282c, 0x2c7c80, 0xffd468, 0xcc7440, 0xfff0d0, 0xf8d8b0, 0xd8a07c, 0x0f1230, 0xa87850, 0xc0a890, 0x1c1f42, 0x292852, 0x3a3364, 0x5a4883]
SINGER, BOOKS, CORNER = ((0, 1, 38, 118), (40, 1, 38, 118)), (80, 1, 32, 18), (180, 1, 44, 60)   # nine of them, three to a row; HEAD: the middle of the halo, in a singer's
HEAD = (19, 18)
def edged(s, where, m, c=LEAD): s.a[where][m & ~(np.roll(m, 1, 0) & np.roll(m, -1, 0) & np.roll(m, 1, 1) & np.roll(m, -1, 1))] = c
def singer(s, x0, y0, w, h, long):
    yy, xx = np.mgrid[0:h, 0:w]; X, Y0 = xx - HEAD[0] + .0, yy - HEAD[1] + .0; z = np.zeros((h, w), np.uint8); d = np.hypot(X, Y0); hal = d < 16.6; z[hal] = GOLD; z[hal & (d > 14.4)] = RIM
    e = lambda m: z.__setitem__(m & ~(np.roll(m, 1, 0) & np.roll(m, -1, 0) & np.roll(m, 1, 1) & np.roll(m, -1, 1)), LEAD); e(hal)
    Y = Y0 - 2; wide = np.where(Y < 12, np.sqrt(np.clip((Y - 7) / 5., 0, 1)) * 9, np.clip(8 + (Y - 8) * .13, 0, 15)); rob = (Y >= 7) & (np.abs(X) <= wide); z[rob] = ROBE; z[rob & (X > 3)] = ROBE1; z[rob & (Y > 30) & (np.abs(np.abs(X + 1) - 5) < .9)] = ROBE1; z[rob & (Y < 12) & (np.abs(X) < 6)] = CREAM; m = np.pad(rob, 1, 'edge'); e2 = ~(m[:-2, 1:-1] & m[2:, 1:-1] & m[1:-1, :-2] & m[1:-1, 2:]) & rob; z[e2] = LEAD
    Y, X = (Y + 2) / 1.28, X / 1.28; z[(X / 8.2) ** 2 + ((Y + 1.5) / 8.6) ** 2 < 1] = HAIR; f = ((X / 6.2) ** 2 + (Y / 7.2) ** 2 < 1) & (Y > -4.5 + .05 * X * X); z[f] = SKIN; z[f & (X > 3.6)] = SKIN1
    if long: z[(np.abs(np.abs(X) - 7) < 1.7) & (Y >= -2) & (Y < 10)] = HAIR
    z[(np.abs(Y + 1.2) < .4) & (np.abs(np.abs(X) - 3) < 1.3)] = LEAD; z[(np.abs(Y - .8) < .4) & (np.abs(np.abs(X) - 4.4) < .9)] = SKIN1; s.a[y0:y0 + h, x0:x0 + w] = z
def book(s, x0, y0, w, h, much):   # its rows are Y 12 to 29 of the robe's
    yy, xx = np.mgrid[0:h, 0:w]; X, Y = xx - 16., yy + 11.; z = np.zeros((h, w), np.uint8); bw = 2.5 + 8.5 * much; e = lambda m: z.__setitem__(m & ~(np.roll(m, 1, 0) & np.roll(m, -1, 0) & np.roll(m, 1, 1) & np.roll(m, -1, 1)), LEAD)
    ax = np.clip((Y - 13) / 9., 0, 1); sl = (Y >= 12) & (Y < 26) & (np.abs(np.abs(X) - (6.5 + (max(bw, 7) - 5) * ax)) < 2.5); z[sl] = ROBE1; bk = (Y >= 17) & (Y < 27) & (np.abs(X) <= bw) & (Y >= 17 + (np.abs(X) / bw) ** 2 * 1.5); z[bk] = CREAM if much > .05 else BROWN; e(bk)
    if much > .05: z[bk & (np.abs(X) < .6)] = BROWN; z[bk & (Y % 3 == 2) & (np.abs(X) > 1.5) & (np.abs(X) < bw - 1)] = LINE
    z[(np.abs(Y - 24) < 2) & (np.abs(np.abs(X) - bw) < 1.7)] = SKIN; s.a[y0:y0 + h, x0:x0 + w] = z
FERNS, HEADS = (80, 64, 40, 32), (80, 98, 14, 12)   # side by side
def fern(s):
    of = {None: CLEAR, 'coat': ROBE, 'deep': ROBE1, 'vest': HAIR, 'glow': RIM, 'pale': SKIN1, 'dark': LEAD, 'tongue': SKIN}
    def put(pose, a, x, y): s.a[y:y + pose.h, x:x + pose.w] = np.array([of[n] for n in pose.names])[a]
    x, y, w, h = FERNS
    for i in range(6):   # with her head's shade on her neck, and her neck behind her head
        u = i / 5.; rows = pets.MID if u > .5 else pets.HEAD; hx, hy = pets.rise_head(u); pose = pets.fern_rise(u); put(pose, pose.small(), x + i * w, y); bare = s.a[y:y + h, x + i * w:x + i * w + w].copy()
        pose = pets.fern_rise(u); pose.put(hx, hy, rows, pets.F); put(pose, pose.small(), x + i * w, y)
        for j, row in enumerate(rows):
            for k, ch in enumerate(row):
                if ch != '.': s.a[y + hy + j, x + i * w + hx + k] = bare[hy + j, hx + k]
    x, y, w, h = HEADS
    for i, rows in enumerate((pets.HEAD, pets.MID, pets.UP) + tuple(pets.SING)): pose = pets.Pose(w, h); pose.put(0, 0, rows, pets.F); put(pose, pose.small(), x + i * w, y)
def cast():
    import cast as C
    s = Pic(CPAL); s.a[:] = CLEAR; s.a[0, 4:20] = range(16)   # (the first four are a sheet's keys, gfx/Cast.h: all see-through)
    for k, f in enumerate(SINGER): singer(s, *f, k == 1)
    x, y, w, h = BOOKS
    for i in range(9): book(s, x + i % 3 * w, y + i // 3 * (h + 2), w, h, i / 8.)
    fern(s); x0, y0, w, h = CORNER; q = room(); q.a[arch(q, 0)] = 99; x = GX + GW + 9 - w   # its left end is the last pane's
    for c, to in ((99, CLEAR), (INK, LEAD), (D0, LEAD), (D1, S0), (D2, S1), (D3, S2), (D4, S3)): s.a[y0:y0 + h, x0:x0 + w][q.a[GY - 9:GY - 9 + h, x:x + w] == c] = to
    return s
if __name__ == '__main__':
    p = room(); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans()); cast().save(sys.argv[2])
