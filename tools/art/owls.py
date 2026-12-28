"""OWLS: an old hay barn at dusk, and the owls as a sheet of painted poses.

    owls.py PLACE.png CAST.png     then tools/bake_backdrop.py each into tests/board/backdrops/owls.nbd and
                                   owls_cast.nbd

It prints each pose's window of the sheet and where its feet stand in it, as worlds/OwlsFace.cpp holds them. The face
draws the moon, the stars, the owls, the cat and WAIT's evening, which recolours the sky's seven colours (the last of
P16). Three colours of the sheet are a lane's own: itself, lit and in shade.
"""
import math
import sys

import numpy as np
from PIL import Image

W, H, PX = 320, 180, 3
yy, xx = np.mgrid[0:H, 0:W]
def hexc(c): return (c >> 16 & 255, c >> 8 & 255, c & 255)
def snap(a):  # each colour as the panel has it (gfx::rgb565)
    n = np.array((31, 63, 31))
    return np.round(np.round(a / 255. * n) * 255. / n).astype(np.uint8)
def save(a, path): Image.fromarray(snap(a)).resize((W * PX, H * PX), 0).save(path)
C=lambda x:np.array(hexc(x),float)
P16=[0x17141e,0x2a2029,0x3d2b30,0x55392f,0x6e4c33,0x976f3b,0xc79c4d,0xecc878,0xffeaa8,0x28345c,0x4c4c78,0x8c6484,0xd08c7c,0xecb484,0x343c58,0x1e2438]
WALL,WOOD,HAY=[C(P16[i]) for i in(0,1,2,3)],[C(P16[i]) for i in(1,3,4,5,6)],[C(P16[i]) for i in(2,4,5,6,7)];SKY=[C(P16[i]) for i in(9,10,11,12,13)]
D0,D1,DT,BEAM=30,108,36,106;LX,LY=300,58
BAY=np.array([[0,8,2,10],[12,4,14,6],[3,11,1,9],[15,7,13,5]])/16.;B4=BAY[yy%4,xx%4]
def near(a,pal):
    p=np.array([hexc(c) for c in pal],float);d=((a[...,None,:]-p)**2*np.array([.9,1.2,.7])).sum(-1);return p[d.argmin(-1)]
def tones(v,cs,w=.14):
    v=np.clip(v,0,.999)*(len(cs)-1)+.5;k=np.floor(v);f=v-k;up=(f>1-w)&((f-1+w)/(2*w)>B4);dn=(f<w)&((w-f)/(2*w)>B4)
    return np.array(cs)[np.clip(k+up-dn,0,len(cs)-1).astype(int)]
def barn():
    r=np.hypot(xx-LX,yy-LY);glow=.10*(r<40)+.12*(r<27)+.17*(r<16)
    light=np.exp(-((xx-LX)**2/9000.+(yy-LY)**2/5200.))*.50+glow;j=(((xx//11)*37)%5-2)*.035
    a=tones(light+.17+j,WALL+[C(P16[4]),C(P16[5])],.05);a[xx%11==0]=np.where((light>.42)[xx%11==0][:,None],WALL[1],WALL[0])
    for x in range(5,320,11):
        for y in(44,92):a[y,x]=WALL[0]
    for x0,x1,on in((-60,166,0),(392,166,1)):
        f=(xx-x0)/float(x1-x0);yr=40-46*f;q=(yy>=yr-9)&(yy<yr)&(f<=1.02)&(f>=0);a[q]=WOOD[1];a[(yy>=yr-2)&(yy<yr)&(f<=1.02)]=WOOD[2] if on else WALL[2];a[(yy>=yr-9)&(yy<yr-8)&(f<=1.02)]=WALL[1];a[(yy>=yr)&(yy<yr+2)&(f<=1.02)]=WALL[0]
    m=(xx>=D0)&(xx<D1)&(yy>=DT)&(yy<BEAM);s=np.array(SKY)[np.digitize(yy,(50,64,76,86))]
    for y0,c in((50,1),(64,2),(76,3),(86,4)):
        for k,lv in enumerate((.25,.5,.75)):q=(yy>=y0-6+2*k)&(yy<y0-4+2*k)&(B4<lv);s[q]=SKY[c]
    for y,x0,n,c in((58,66,30,1),(72,70,34,2),(82,34,30,3)):s[y,x0:x0+n]=SKY[c+1]
    a[m]=s[m];X=xx[0]
    a[m&(yy>=np.round(92+2.2*np.sin(X*.09)+1.4*np.sin(X*.21)))]=SKY[1];a[m&(yy>=np.round(99-3*np.sin((X-20)*.05)+np.sin(X*.3)))]=C(P16[14])
    for x,h_ in((37,12),(42,15),(47,10),(93,13),(98,17),(103,12)):
        for y in range(h_):a[99-h_+y,max(D0,x-y//3):min(D1,x+y//3+1)]=C(P16[15])
    a[m&(yy>=104)]=C(P16[15])
    a[DT-6:BEAM,D0-6:D0]=WOOD[1];a[DT-6:BEAM,D1:D1+6]=WOOD[1];a[DT-6:DT,D0-6:D1+6]=WOOD[1];a[DT-6:BEAM,D0-6]=a[DT-6:BEAM,D1+5]=WALL[1];a[DT:BEAM,D0-1]=a[DT:BEAM,D1]=SKY[2];a[DT-1,D0:D1]=WALL[1]
    # the wall goes on under the beam, in shade at the top
    lo=yy>=BEAM+10;a[lo]=tones(.21+.56*np.exp(-((xx-LX)**2/26000.))+j-.16*(yy<BEAM+16),WALL,1e-9)[lo];a[lo&(xx%11==0)]=WALL[0]
    for x in range(5,200,11):a[124,x]=WALL[0]
    for k,x in enumerate((64,78)):  # a ladder to the hay door
        for y in range(BEAM+10,152):q=x-(y-BEAM)//9;a[y,q:q+3]=WOOD[1];a[y,q+2]=WOOD[2]
    for y in range(BEAM+15,150,8):q=64-(y-BEAM)//9;a[y,q+3:q+14]=WOOD[2];a[y+1,q+3:q+14]=WOOD[0]
    for x0,x1,y0 in((0,58,142),(50,112,150),(108,176,146),(182,246,121),(170,240,136),(232,322,128)):
        q=(xx>=x0)&(xx<x1)&(yy>=y0);v=.16+.72*np.exp(-((xx-LX)**2/16000.+(yy-112)**2/5000.))+.17*((yy-y0)<3)-.12*(((yy-y0)%14)>12);h1=(((xx//3+yy*7)*2654435761+yy*yy*97+(xx//3)*(xx//3)*31)%4294967296)>>16
        v=v+.2*(h1%23==0)-.2*(h1%21==1);t=tones(v,HAY,.07);a[q]=t[q];a[q&((xx==x0)|(xx==x1-1))]=HAY[0]
        for x in(x0+(x1-x0)//4,x1-(x1-x0)//4):a[y0:180,x:x+1]=HAY[0]
        for x in range(x0+2,min(320,x1-2),5):a[y0-1-(x*7)%3:y0,x]=t[y0,x]
    X=np.arange(320)
    for y in range(BEAM,BEAM+10):a[y]=tones(np.broadcast_to(.34+.36*np.exp(-((X-LX)**2/12000.))+(.24 if y==BEAM else 0)-(.3 if y>=BEAM+8 else 0)-.10*((X*3+y*29)%41<6),(180,320)),WOOD,.05)[y]
    a[BEAM+10:BEAM+13]=WALL[0];a[BEAM+12:146,118:127]=WOOD[1];a[BEAM+12:146,125:127]=WOOD[2];a[BEAM+12:146,118]=WALL[1]
    a[0:LY-14,LX]=WALL[0];a[LY-14:LY-10,LX-3:LX+4]=WALL[1];a[LY-10:LY-8,LX-6:LX+7]=WALL[2];a[LY+8:LY+11,LX-6:LX+7]=WALL[2];a[LY-8:LY+8,LX-5:LX+6]=C(P16[6]);a[LY-6:LY+7,LX-3:LX+4]=C(P16[7]);a[LY-4:LY+6,LX-1:LX+2]=C(P16[8]);a[LY-8:LY+8,[LX-5,LX+5]]=WALL[1]
    return near(a,P16).astype(np.uint8)
# The owls. Three colours of the sheet are the lane's own: itself, lit and in shade (keys).
KL,KH,KS=(0,255,0),(0,255,255),(0,0,255)
CAST=[0x1c1418,0x3e2a28,0x5e3c2e,0x8c5c3c,0xb88652,0xe4bc7c,0xf8ecd8,0x36344a,0x56546c,0x807888,0xf2b83c,0xb8a494]
c_=[C(v) for v in CAST];INK_,BR0,BR1,BR2,BR3,BR4,PALE,CO0,CO1,CO2,YEL,GRY=c_
# four that live in northern Minnesota: great gray, long-eared, barred and northern saw-whet
KIND=dict(  # body, shade, light, face, face's edge, bars, eye, half breadth, height
 GRAY=(CO2,CO1,GRY,GRY,CO1,CO1,YEL,13.8,44),LONG=(BR2,BR1,BR3,BR4,BR0,BR0,YEL,10.8,42),BARRED=(BR2,BR1,BR3,GRY,BR1,BR1,INK_,13.,40),
 SAWWHET=(BR2,BR1,BR3,BR4,BR2,PALE,YEL,11.4,28),YOU=(CO1,CO0,CO2,CO2,CO0,CO0,YEL,12.6,37))
POSES=('left','half','front','away','sing','asleep','flap','slim');CW,CH=56,58;X0,FT=28,50
Yc,Xc=np.mgrid[0:CH,0:CW]
def owl(kind,pose):
    b,sh,li,fc,ed,br,ey,rx,ht=KIND[kind];sing=pose=='sing';zz=pose=='asleep';turn=dict(left=-1.,half=-.5,front=0.,away=.8,sing=-.6,asleep=0.,flap=.45,slim=-1.)[pose]
    if zz:ht-=5;rx+=1
    if sing:rx+=1
    if pose=='slim':rx*=.80;ht=round(ht*1.17)
    flap=pose=='flap'
    o=np.zeros((CH,CW,4));X,Y=Xc+.5,Yc+.5;x=X0;foot=FT;by=foot-ht*.42+1;ry=ht*.44;hr=rx;hy=foot-ht+ht*.27-(2 if sing or flap else 0)+(3 if zz else 0)
    def p(m,c):
        o[m,:3]=c;o[m,3]=255
    if flap:  # wings thrown up and out, five long feathers each
        for sd in(-1,1):
            for i in range(5):
                an=math.radians(-62+i*24);L=(17.5,18.5,18,16,13)[i]*(ht/42.)**.7;sx,sy_=x+sd*rx*.72,by-ry*.42;dx,dy=(X-sx)*sd,Y-sy_;al=dx*math.cos(an)+dy*math.sin(an);ac=-dx*math.sin(an)+dy*math.cos(an)
                q=(al>-1)&(al<L)&(abs(ac)<3.1*np.sqrt(np.clip(1-(np.clip(al,0,L)/L)**3,0,1)));p(q,(li if sd>0 else b) if i%2 else (b if sd>0 else sh));p(q&(al>L-4),br if kind!='SAWWHET' else GRY)
    t=(abs(X-x)<3.6)&(Y>=foot)&(Y<foot+7);p(t,sh);p(t&(Yc%3==0),br if kind!='SAWWHET' else GRY)
    body=((X-x)/rx)**2+((Y-by)/ry)**2<1;hed=((X-x)/hr)**2+((Y-hy)/(hr*.88))**2<1;m=body|hed;u=(X-x)/rx
    p(m,b);p(m&(u<-.42),sh);p(m&(u>.55),li);bb=body&(abs(u)<.62)&(Y>hy+hr*.7)
    if kind=='SAWWHET':p(bb,b);p(bb&((Xc+2*(Yc//3))%4<2)&(Yc%3!=0),br)
    else:p(bb,li);p(bb&((Xc-x)%4==0)&(Yc%4!=3),br);p(bb&(Yc%5==0)&((Xc-x)%4!=2),b)
    for s in(() if flap else (-1,1)):
        w=body&(((X-x-s*rx*.82)/(rx*.36))**2+((Y-by-1)/(ry*.86))**2<1);p(w,sh if s<0 else b);p(w&((Yc+(Xc*s)//2)%5==0),br if kind!='SAWWHET' else sh)
        if s>0:p(w&(X>x+rx*.86),li)
    low=m&(Y>hy+hr*.86+1)&(Y<foot-2)  # a pale breast in streaks
    if kind=='BARRED':q=low&(((X-x)/(rx*.65))**2+((Y-foot+17)/16.6)**2<1);p(q,PALE);p(q&((Xc-x)%4==1)&(Yc%7!=0),BR1)
    if kind=='SAWWHET':q=low&(((X-x)/(rx*.65))**2+((Y-foot+11)/11)**2<1);p(q,PALE);p(q&((Xc-x)//2%2==0)&(Yc%5!=0),BR2)
    fx=x+turn*hr*.42;fr=hr*.80
    for e,c in((0,ed),(1.1,fc)):
        for s in(-1,1):p((np.hypot(X-fx-s*fr*.46,Y-hy-.4)<fr*.66-e)&hed,c)
    p((abs(X-fx)<1.1)&(Y<hy-1)&hed,b)
    for i in range(2,int(fr)+1):
        for s in(-1,1):
            yb=int(hy-1.6-i*.42);xb=int(fx+s*(i-.5));q=np.zeros_like(hed);q[max(0,yb),min(CW-1,max(0,xb))]=1;p(q&hed,li)
    if kind=='GRAY':  # the rings of its great face, and its white moustache
        for s in(-1,1):d=np.hypot(X-fx-s*fr*.46,Y-hy-.4);p((d>3.9)&(d<4.9)&(d<fr*.66-1)&((X-fx)*s>0)&hed,CO1)
        k=int(hy)+6;n=abs(Xc-int(round(fx-.5)))
        if not sing:p(m&(((Yc==k)&(n<5))|((Yc==k-1)&((n==2)|(n==3)))),PALE)
    ex=round(fr*.46);put_=lambda y0,x0,c:(o.__setitem__((y0,x0,slice(0,3)),c),o.__setitem__((y0,x0,3),255))
    for s in(-1,1):
        cx=int(round(fx+s*ex-.5));cy=int(round(hy-.5))
        if zz:  # a lid hanging down
            for i,dy in((-2,0),(-1,1),(0,1),(1,1),(2,0)):put_(cy+dy+1,cx+i,INK_)
        elif sing:  # a smile the other way up
            for i,dy in((-2,1),(-1,0),(0,-1),(1,0),(2,1)):put_(cy+dy,cx+i,INK_)
        elif ey is INK_:
            for j in range(-1,3):
                for i in range(-1,3):
                    if (j in(-1,2))and(i in(-1,2)):continue
                    put_(cy+j,cx+i,INK_)
            put_(cy,cx+1,PALE)
        elif kind=='GRAY':  # small, in so large a face
            for j in(-1,0,1):
                for i in(-1,0,1):put_(cy+j,cx+i,YEL)
            put_(cy,cx,INK_);put_(cy,cx-s,INK_)
        else:
            for j in range(-2,3):
                for i in range(-2,3):
                    if abs(i)+abs(j)<4:put_(cy+j,cx+i,YEL if max(abs(i),abs(j))==2 or 0 else INK_)
            put_(cy-1,cx+1,PALE)
    bx=int(round(fx-.5));y0=int(round(hy+2))
    for d in range(3):put_(y0+d,bx,YEL if not zz else BR3)
    for i in(-1,1):put_(y0,bx+i,YEL if not zz else BR3)
    if sing:
        for d in(2,3,4):put_(y0+d,bx,INK_);put_(y0+d,bx+1,INK_)
        put_(y0+5,bx,YEL)
    if kind=='LONG':  # its tufts, close together over the eyes
        for s in(-1,1):
            for i in range(8):
                xq=int(x+turn*2+s*(3.2+i*.12)-.5);yq=int(hy-hr*.62-i+(3 if zz else 0))
                for k in((0,s) if i<6 else (0,)):put_(max(0,yq),xq+k,ed if k==0 else b)
    # a scarf in the owl's lane's colour
    if kind!='x':
        sy=hy+hr*.86;arc=sy+((X-x)/rx)**2*-2.2;sc=m&(Y>=arc-(1.6 if not sing else 2.4))&(Y<arc+(2.6 if not sing else 4.4))&(abs(u)<.93)
        p(sc,KL if not sing else KH);p(sc&(Y>=arc+(1.6 if not sing else 3.4)),KS if not sing else KL)
        if not sing:p(sc&((Xc+Yc)%5==0),KH)
        e=(X>=x+3)&(X<x+7)&(Y>=sy+1)&(Y<sy+9);p(e,KL if not sing else KH);p(e&(X<x+4),KS if not sing else KL);p(e&(Y>=sy+8)&(Xc%2==0),KS)
    mm=o[...,3]>0;ed_=np.zeros_like(m);ed_[:,:-1]=m[:,:-1]&~m[:,1:];ed_&=(X>x)&~np.isin(o[...,1],(255,));
    p(ed_,(BR4 if kind!='YOU' else CO2) if not zz else li)
    if zz:  # a tone down
        dn={tuple(k):v for k,v in zip([BR4,BR3,BR2,PALE,GRY,CO2],[BR3,BR2,BR1,GRY,CO2,CO1])}
        for yq in range(CH):
            for xq in range(CW):
                if o[yq,xq,3]:o[yq,xq,:3]=dn.get(tuple(o[yq,xq,:3]),o[yq,xq,:3])
    for s in(-2,2):
        for d in(-1,0,1):put_(foot+d,x+s-1,YEL if not zz else BR3);put_(foot+d,x+s,BR3)
    return o.astype(np.uint8)
FLOCK=('GRAY','LONG','BARRED','SAWWHET');ORDER=('YOU',)+FLOCK
BREATH=[['..HHH..','.HHHHH.','HHHHHHL','HHHHHLL','.HLLLL.'],['....HHH...','.HHHHHHH..','HHHHHHHHL.','HHHHHHHLL.','.HHLLLLL..','...L....HH','........LL'],['....HH.....','.HHHHHH....','HHHHLLL.HH.','.LLL...HHLL','........LL.']]
# The mouse runs from you to them while you play and back while they answer. b s its coat and its shade, e ear, i eye, n
# nose, t tail, p belly, C c K a scarf in your lane's colour.
MOUSE=dict(
 run0=['............ss..','...........see..','.t...bbbbKcbbbb.','t...bbbbbKCbbibb','t..bbbbbbKcbbbbn','.ttbbbbbbbcKbb..','...sbppppppc....','..ss......bb....','.s..........b...'],
 run1=['............ss..','...........see..','.....bbbbKcbbbb.','.tt.bbbbbKCbbibb','t..bbbbbbKcbbbbn','.ttbbbbbbbcKbb..','...sbppppppc....','....ssb..bb.....','......s.b.......'],
 sits=['.....ss.ss..','.....eebee..','.....bbbbb..','....bbbbibb.','....bbbbbbbn','...bbKcCcK..','..bbbbbppcb.','..bbbbpppb..','.tbbbbpppb..','t.sbbbppbb..','.ttssbbsbbb.'])
MOON=[[(np.hypot(i-6,j-6)<6.6)*(1+(np.hypot(i-8,j-5)>6.2)) for i in range(13)] for j in range(13)]
USED={k:(('front','away','sing') if k=='YOU' else ('left','half','front','sing','asleep','flap','slim')) for k in ORDER}
SH={(k,q):owl(k,q) for k in ORDER for q in USED[k]}
if __name__=='__main__':
    save(barn(),sys.argv[1]);sheet=np.full((180,320,3),(255,0,255),np.uint8);sheet[0,1:4]=[KL,KH,KS];txt=['what x y w h, then where its feet stand in it (x y), in art pixels'];items=[]
    for (k,q),v in SH.items():
        ys,xs=np.where(v[...,3]>0);y0,y1,x0,x1=ys.min(),ys.max()+1,xs.min(),xs.max()+1;items.append((f'{k}.{q}',v[y0:y1,x0:x1],X0-x0,FT-y0))
    items.sort(key=lambda i:-i[1].shape[0])
    for k,r in enumerate(BREATH):
        g=np.zeros((len(r),len(r[0]),4),np.uint8)
        for j,row in enumerate(r):
            for i,ch in enumerate(row):
                if ch!='.':g[j,i]=(*(KH if ch=='H' else KL),255)
        items.append((f'breath.{k}',g,len(r[0])//2,0))
    coat=dict(b=GRY,s=BR1,e=BR4,i=INK_,n=BR3,t=BR3,p=PALE,C=KH,c=KL,K=KS)
    for k,r in MOUSE.items():
        g=np.zeros((len(r),max(map(len,r)),4),np.uint8)
        for j,row in enumerate(r):
            for i,ch in enumerate(row):
                if ch!='.':g[j,i]=(*np.array(coat[ch]).astype(int),255)
        items.append((f'mouse.{k}',g,g.shape[1]//2,len(r)))
    g=np.zeros((13,13,4),np.uint8)
    for j,row in enumerate(MOON):
        for i,v in enumerate(row):
            if v:g[j,i]=(*(PALE if v==1 else BR4).astype(int),255)
    items.append(('moon',g,6,6));sh=[]  # shelves: tall things first, each where it still fits
    for n,g,fx,fy in items:
        h_,w_=g.shape[:2]
        for S in sh:
            if S[1]+w_<=320 and h_<=S[2]:break
        else:
            S=[(sh[-1][0]+sh[-1][2]) if sh else 1,0,h_];sh.append(S);assert S[0]+h_<=180,(n,'the sheet is full')
        y,x=S[0],S[1];S[1]+=w_;m=g[...,3]>0;sheet[y:y+h_,x:x+w_][m]=g[...,:3][m];txt.append(f'{n} {x} {y} {w_} {h_} {fx} {fy}')
    save(sheet,sys.argv[2]);print('\n'.join(txt))
