"""The MOD page's place (W100): a frozen lake at blue hour, pines all round it, balloons over it (drawn live). Milo and Tiny watch in scarves.

    frozen_lake.py PLACE.png [CAST.png]     then tools/bake_backdrop.py each into tests/board/backdrops/movers.nbd and movers_cast.nbd

The cast holds each cat with its scarf on, looking left, ahead and right, the scarf's long end as the wind has it, in five, and the balloons."""
import sys
from cast import *
import pets
PAL=[0x0e1430,0x16204a,0x243264,0x3c4478,0x6a5488,0xa8688a,0xe09488,0xf6c49a,  # sky, night to the last light
     0x2c3862,0x1a2646,0x7c96bc,0x2e4870,0x4c6e9a,0xc4d8ec,0xffd890,0x0a1626]
S=list(range(8)); FAR,NEAR,SNOW,ICE0,ICE1,FROST,LAMP,INK=8,9,10,11,12,13,14,15
SHORE=119
def pine(p,cx,base,hgt):
    """a pine in steps; each step carries one clean ledge of snow, longer on the side the last light comes from"""
    w=hgt*.27; tiers=max(3,int(round(hgt/8))); p.rect(cx-(hgt>30),base-3,cx+1+(hgt>30),base+1,INK); top=base-hgt; step=(hgt-3)/tiers
    for k in range(tiers):
        y0=top+k*step; y1=y0+step+1; a=w*k*.70/tiers; b=w*(k+1)/tiers
        for yy in range(int(y0),int(y1)+1):
            q=min(1,(yy-y0)/(y1-y0)); h=a+(b-a)*q; p.rect(int(round(cx-h)),yy,int(round(cx+h))+1,yy+1,INK)
        # the ledge follows the bough down and out
        for side,far_,c in ((-1,1.,FROST),(1,.62,SNOW)):
            for d in range(1 if k else 0,int(b*far_)+1): yy=int(y1)-2+int(d/max(1,b)*2.2)-(1 if hgt>40 else 0); x=cx+side*d; p.rect(x,yy,x+1,yy+1,c if d>b*.25 else SNOW); 
            if hgt>40 and side<0:
                for d in range(int(b*.45),int(b*.9)): p.rect(cx-d,int(y1)-1+int(d/max(1,b)*2.2)-1,cx-d+1,int(y1)+int(d/max(1,b)*2.2)-1,SNOW)
    p.rect(cx,top-1,cx+1,top+2,FROST)
def paint():
    p=Pic(PAL); x=np.arange(W); ys=[0,20,38,54,67,77,85,91]
    for i,y in enumerate(ys):
        p.rect(0,y,W,H,S[i])
        if i:
            for k,l in ((0,3),(2,2),(4,1)): p.dither((p.yy>=y-6+k)&(p.yy<y-4+k),S[i],l and 4-l)
    r=rng(5)
    for _ in range(46):
        a,b=int(r.integers(2,W-2)),int(r.integers(2,50)); p.a[b,a]=S[4] if r.random()<.6 else S[6]; p.dm[b,a]=True
    for x0,x1,y,c in ((18,70,70,S[4]),(26,62,71,S[5]),(214,292,64,S[3]),(226,280,65,S[4]),(120,168,80,S[5]),(128,160,81,S[6]),(248,306,83,S[6])): p.rect(x0,y,x1,y+1,c)
    # the same two mountains, in snow
    far=96-20*np.exp(-((x-62)/34.)**2)-13*np.exp(-((x-112)/22.)**2)-24*np.exp(-((x-262)/38.)**2)-9*np.exp(-((x-206)/20.)**2)+wobble(W,2.4,3,22)
    m=p.ridge(far); p.m(m,FAR)
    for cx,sl in ((62,1.15),(112,1.0),(262,1.2)):
        d=p.yy-far[int(cx)]; k=(p.xx-cx); p.m(m&(k<1+2*np.sin(p.yy*1.1))&(k>-2-d*.9)&(d<13+3*np.sin(p.xx*.8)),SNOW); p.dither(m&(k<0)&(k>-2-d*.9)&(d>=11)&(d<19),SNOW,1); p.dither(m&(k>0)&(k<9+d*sl)&(p.yy<108),NEAR,1)
    # the far shore: a wood standing close, darker the nearer
    for i in range(0,W,4):
        hgt=9+(i*53%9)+6*(abs(i-160)>70)+(i*31%5); pine_x=i+(i*7%3); b=SHORE-3
        for k in range(hgt): p.rect(pine_x-k//4,b-hgt+k,pine_x+k//4+1,b-hgt+k+1,NEAR)
        p.rect(pine_x-1,b-hgt+3,pine_x,b-hgt+4,SNOW)
    p.rect(0,SHORE-4,W,SHORE,NEAR); p.dither((p.yy>=SHORE-5)&(p.yy<SHORE-2),INK,1)
    # the ice, and the sky lying in it
    p.rect(0,SHORE,W,H,ICE1); bank=SHORE+wobble(W,1.2,31,9); p.m((p.yy>=bank[None,:]-1)&(p.yy<bank[None,:]+1),FROST); p.m((p.yy>=bank[None,:]+1)&(p.yy<bank[None,:]+2),SNOW)
    p.m((p.yy>=SHORE+2)&(p.yy<SHORE+5),ICE0); p.dither((p.yy>=SHORE+5)&(p.yy<SHORE+8),ICE0,2)          # the wood lies in it, dim
    for cx,w in ((112,34),(152,30),(196,30)):                                                                # and the last light, smeared, not rippled
        p.dither((p.yy>=SHORE+5)&(p.yy<SHORE+9)&(np.abs(p.xx-cx)<w/2),S[5],2); p.dither((p.yy>=SHORE+9)&(p.yy<SHORE+12)&(np.abs(p.xx-cx)<w/3),S[5],1)
    p.dither(p.yy>=147,ICE0,2); p.m(p.yy>=152,ICE0)
    # ice catches the sky in slanting bars, in twos
    for cx,y0,n,w in ((34,131,9,7),(45,131,6,2),(142,133,9,6),(152,133,7,2),(262,129,9,8),(274,129,6,2),(104,154,8,6),(114,154,6,2),(222,155,8,7)):
        for k in range(n): x=cx-k*2; p.rect(x,y0+k,x+w,y0+k+1,SNOW if y0<150 else ICE1)
    # snow blown over it, lying in low drifts
    for cx,cy,rx,ry in ((78,142,15,2.2),(66,125,11,1.6),(206,143,17,2.2),(240,127,12,1.7),(172,127,9,1.4),(118,126,8,1.3),(299,141,16,2.4),(8,141,14,2.6),(180,158,16,2.2),(44,160,13,2)):
        m=p.ell(cx,cy,rx,ry); c=cy<150; p.m(m,SNOW if c else ICE1); p.m(p.ell(cx-1.5,cy-.8,rx*.72,ry*.55)&m,FROST if c else SNOW)
    # cracks: long, forking
    def crack(pts,c):
        for (a,b),(e,f) in zip(pts,pts[1:]):
            n=int(max(abs(e-a),abs(f-b)))
            for i in range(n+1): p.rect(round(a+(e-a)*i/n),round(b+(f-b)*i/n),round(a+(e-a)*i/n)+1,round(b+(f-b)*i/n)+1,c)
    crack([(84,129),(93,133),(104,132),(111,137),(121,138),(128,143)],FROST); crack([(104,132),(110,128),(117,129)],FROST); crack([(111,137),(106,142),(108,146)],FROST)
    crack([(208,133),(217,132),(226,137),(238,136),(247,141)],FROST); crack([(226,137),(223,142),(228,146)],FROST); crack([(238,136),(243,131)],FROST)
    crack([(20,155),(44,158),(70,154),(92,159)],ICE1); crack([(230,152),(262,158),(296,153)],ICE1); crack([(140,162),(170,166),(200,163)],ICE1)
    # the village, over the ice, and its lights in it
    for hx,hw,hh in ((223,6,4),(230,5,6),(236,7,4),(244,5,5),(250,6,4)):
        b=SHORE; p.rect(hx,b-hh,hx+hw,b,INK)
        for k in range(3): p.rect(hx+k-1,b-hh-k-1,hx+hw-k+1,b-hh-k,FROST if k==2 else SNOW)
        p.rect(hx+2,b-hh+1,hx+3,b-hh+3,LAMP)
        for k in range(3): p.rect(hx+2-(k%2),b+3+k*2,hx+3+(k%2),b+4+k*2,LAMP if k<1 else S[6])
    p.rect(240,105,242,114,INK); p.rect(240,101,241,105,INK)
    # the trees that stand round us: the lake is a clearing
    for cx,b,hg in ((95,120,26),(102,121,36),(88,121,20),(213,120,24),(207,121,32),(218,120,18),(160,119,17),(146,119,14),(173,119,15)): pine(p,cx,b,hg)
    for cx,b,hg in ((16,124,44),(305,124,46),(2,130,72),(318,131,76)): pine(p,cx,b,hg)
    # snow banks at our feet, with reeds
    for lo,hi,s in ((0,64,1),(256,320,-1)):
        for i in range(lo,hi):
            d=i if s>0 else 319-i; h=int(17-d*.30+1.5*math.sin(i*.4)); 
            if h>0: p.rect(i,180-h-2,i+1,180,FAR); p.rect(i,180-h-2,i+1,180-h-1,SNOW)
    return p

# ---- the cats: painted by day (pets.cat_back), and the blue hour laid over them
def dusk(c): return sum(int(((c >> k) & 255) * .62 + v * .38) << k for k, v in ((16, 18), (8, 24), (0, 52)))
RED, RED1, TEAL, TEAL1, WOOL, CREAM, GREY, FUR, RUST, GLOW, COAT, SHEEN = range(4, 16)
CAST = [0xce403a, 0x962a34, 0x349892, 0x226870, 0xf0dcb0, dusk(0xf4f0e8), dusk(0xb8b8c8), dusk(0xe0a868), dusk(0xb97a42), dusk(0xf2cb94), dusk(0x201e28), dusk(0x484658)]
FURS = dict(sheen=SHEEN, ink=COAT, white=CREAM, grey=GREY, fur=FUR, cream=CREAM, rust=RUST, glow2=GLOW, nose=RUST)
SCARF = dict(milo=(RED, RED1, 15), tiny=(TEAL, TEAL1, 14))   # the wool, its shade, and the row of the neck
END, REACH = 10, 2   # the long end's rows, and how far the wind takes its tip
def scarf(p, x, y, wool, shade, neck):
    """round the neck and knotted, the short end hanging; the long end is a figure of its own"""
    def px(u, v, c, w=1): p.rect(x + u, y + v, x + u + w, y + v + 1, c)
    for k in range(3):   # it dips at the middle, as cloth does
        for u in range(-6, 7): px(u, neck + k + (abs(u) < 4), shade if k == 2 or abs(u) == 6 else WOOL if (u + 7) % 5 == 2 else wool)
    px(2, neck + 4, shade, 4); px(2, neck + 2, wool, 4); px(2, neck + 3, wool, 4)
    for k in range(4): px(0, neck + 4 + k, wool, 2)
    px(0, neck + 8, WOOL)
def long_end(p, x, y, wool, shade, wind):
    for k in range(END):
        o = REACH + int(round(wind * min(1, k / 8) ** 1.4))
        if k == END - 1: p.a[y + k, x + o] = p.a[y + k, x + o + 2] = WOOL; continue
        stripe = k in (5, 6); p.rect(x + o, y + k, x + o + 3, y + k + 1, WOOL if stripe else wool); p.a[y + k, x + o + 2] = GLOW if stripe else shade
# ---- the balloons: each envelope once, in six stand-in colours, two cloths of a middle, a light and a dark. gfx/pages/Movers.cpp gives the six the colours
# of the night, of the light that fills it and of the fire, and cuts between the three. Basket and blanket borrow the same six.
CLOTH = ((RED, RED1, TEAL), (TEAL1, WOOL, CREAM))
STAND = np.array(CLOTH)
def envelope(kind, w, h):
    """one of the four: gores, bands, a twist, a net; which stand-in each art pixel has, CLEAR outside"""
    yy, xx = np.mgrid[0:h, 0:w]; t = (yy + .5) / h; u = np.clip((t - .42) / .58, 0, 1)
    r = np.where(t < .42, np.sqrt(np.clip(1 - ((t - .42) / .42) ** 2, 0, 1)), .17 + .83 * (.75 * np.cos(u * np.pi / 2) + .25 * (1 - u)))
    return dress(kind, (xx - (w - 1) / 2) / (r * w / 2 + 1e-6), t)
def heap(kind, w, h):
    """the same cloth lying on the ice"""
    yy, xx = np.mgrid[0:h, 0:w]; t = (yy + .5) / h
    r = np.sqrt(np.clip(1 - (t - 1) ** 2, 0, 1)) * (.86 - .14 * np.cos(xx * .5)); q = (xx - (w - 1) / 2) / (r * w / 2 + 1e-6)
    return dress(kind, q, .3 + .4 * t)
def dress(kind, q, t):
    lon = np.arcsin(np.clip(q, -1, 1)) / np.pi + .5; n = np.floor(lon * 8).astype(int)
    two = (n % 2, np.floor(t * 7 + np.abs((lon * 8) % 1 - .5) * 1.3).astype(int) % 3 == 1, np.floor(lon * 8 + t * 4).astype(int) % 2, ((n + np.floor(t * 6).astype(int)) % 2) * ((t > .2) & (t < .78)))[kind]
    tone = np.where(lon > .76, 2, np.where((lon > .2) & (lon < .36) & (t < .55), 1, 0))
    return np.where(np.abs(q) <= 1, STAND[two.astype(int), tone], CLEAR)
def basket(w, h):
    a = np.full((h, w), CLEAR); m, l, d = CLOTH[0]
    for y in range(h):
        inn = 0 if y < 2 else 1
        for x in range(inn, w - inn): a[y, x] = l if y == 0 else m if (x + y) % 2 else d
    return a
def blanket(w, h):
    m, l, _ = CLOTH[1]; a = np.full((h, w), m); a[1::2, ::4] = l; a[0, :2] = a[0, -2:] = CLEAR; return a
def cast():
    p = Sheet(CAST); at = {}
    def put(name, x, y, a): h, w = a.shape; p.a[y:y + h, x:x + w] = a; at[name] = (x, y, w, h)
    for k, (x, y) in enumerate(((172, 4), (244, 4), (172, 80), (244, 80))): put(f'big {k}', x, y, envelope(k, 67, 72))
    for k, (x, y) in enumerate(((6, 125), (56, 125), (106, 125), (120, 58))): put(f'small {k}', x, y, envelope(k, 47, 54))
    for k, (x, y) in enumerate(((6, 98), (60, 98), (6, 110), (60, 110))): put(f'heap {k}', x, y, heap(k, 50, 9))
    put('basket', 6, 86, basket(11, 7)); put('big basket', 22, 86, basket(16, 11)); put('blanket', 44, 86, blanket(44, 5))
    for row, who in enumerate(('milo', 'tiny')):
        wool, shade, neck = SCARF[who]
        for look in range(3):   # left, ahead, right
            s = pets.cat_back(who, look - 1); x, y = 6 + 36 * look, 4 + 40 * row
            pets.stamp(p, s, x, y, FURS); scarf(p, x + 15 + look - 1, y, wool, shade, neck); at[f'{who} {look}'] = (x, y, s.w, s.h)
        for i in range(5): x, y = 120 + 10 * i, 4 + 40 * row; long_end(p, x, y, wool, shade, i - 2); at[f'{who} end {i}'] = (x, y, 3 + 2 * REACH, END)
    return p, at
if __name__ == '__main__':
    paint().save(sys.argv[1])
    if len(sys.argv) > 2:
        p, at = cast(); p.save(sys.argv[2])
        for n, w in at.items(): print(n, w)
