"""Folly's people, for any scene's cast sheet; docs/PEOPLE.md says who they are and why they look so. The animals are pets.py's.
A person is a few round shapes in space (balls, rods) that flow into each other, seen three-quarters on and lit by one lamp, whose shadows are worked out; what
is seen is set down in four flat tones of each stuff, a tone a pixel, no patch under four. Only the face is set by hand, at marks on the head. So a pose is a call with
numbers, and its light, its foreshortening and its elbows follow. Units are art pixels at the large size, from the feet: x to their left, y up, z the way they face.
    fig = view(smith(at=1), w, h, foot, u=1, yaw=-.55, light=LEFT)      u .5: the small size; yaw: to our right is plus; past a quarter turn they look away
    lay(sheet, fig, x, y, own(sheet's colours))
python3 people.py OUT.png draws them all."""
import math, os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from collections import Counter
import numpy as np
LEFT, RIGHT = (-.6, .75, .55), (.6, .75, .55)   # where the lamp is
def V(*a): return np.array(a,np.float32)
def nrm(v): v=np.asarray(v,np.float32); return v/np.linalg.norm(v)
class Prim:
    def __init__(s,kind,a,b=None,r=1,r2=None,scale=None,rot=None): s.kind,s.a,s.b,s.r,s.r2,s.scale,s.rot=kind,V(*a),None if b is None else V(*b),r,r if r2 is None else r2,scale,rot
    def d(s,p):
        if s.kind=='ball':   # an ellipsoid
            q=p-s.a
            if s.rot is not None: q=q@s.rot
            e=V(*s.scale); k0=np.linalg.norm(q/e,axis=1); k1=np.linalg.norm(q/(e*e),axis=1); return k0*(k0-1)/np.maximum(k1,1e-6)
        if s.kind=='rod':    # from a to b, r to r2
            ba=s.b-s.a; pa=p-s.a; h=np.clip(pa@ba/max(1e-6,ba@ba),0,1); return np.linalg.norm(pa-h[:,None]*ba,axis=1)-(s.r+(s.r2-s.r)*h)
        if s.kind=='box':    # half sizes in scale, rounded by r
            q=p-s.a
            if s.rot is not None: q=q@s.rot
            q=np.abs(q)-V(*s.scale)+s.r; return np.linalg.norm(np.maximum(q,0),axis=1)+np.minimum(q.max(1),0)-s.r
        if s.kind=='ring':   # round the axis b, radius r, thick r2
            n=nrm(s.b); q=p-s.a; h=q@n; return np.hypot(np.linalg.norm(q-h[:,None]*n,axis=1)-s.r,h)-s.r2
def ball(c,rx,ry=None,rz=None,rot=None): return Prim('ball',c,scale=(rx,ry or rx,rz or rx),rot=rot)
def rod(a,b,r,r2=None): return Prim('rod',a,b,r,r2)
def box(c,hx,hy,hz,r=1,rot=None): return Prim('box',c,r=r,scale=(hx,hy,hz),rot=rot)
def ring(c,axis,R,r): return Prim('ring',c,axis,R,r)
def path(pts): return [rod(a[:3],b[:3],a[3],b[3]) for a,b in zip(pts,pts[1:])]
def Rx(a): c,s=math.cos(a),math.sin(a); return np.array([[1,0,0],[0,c,-s],[0,s,c]],np.float32)
def Ry(a): c,s=math.cos(a),math.sin(a); return np.array([[c,0,s],[0,1,0],[-s,0,c]],np.float32)
def Rz(a): c,s=math.cos(a),math.sin(a); return np.array([[c,-s,0],[s,c,0],[0,0,1]],np.float32)
def elbow(shoulder,hand,upper,fore,pole):   # where a real one goes: off the line from shoulder to hand toward `pole` (down, out and back)
    a,b=V(*shoulder),V(*hand); d=np.linalg.norm(b-a); assert d<=upper+fore+.2,'too far: %.1f of %.1f'%(d,upper+fore); u=(b-a)/d
    x=(upper**2-fore**2+d*d)/(2*d); h=math.sqrt(max(0,upper**2-x*x)); p=V(*pole); p=p-(p@u)*u; return tuple(a+u*x+nrm(p)*h)
class Body:
    def __init__(s): s.groups=[]; s.marks=[]; s.fr=[]; s.floor=-99
    def push(s,R,o): s.fr.append((np.asarray(R,np.float32),V(*o)))   # what is added from here on leans by R about o; pop() ends it
    def pop(s): s.fr.pop()
    def to(s,p):
        p=V(*p)
        for R,o in reversed(s.fr): p=R@(p-o)+o
        return p
    def spin(s):
        R=np.eye(3,dtype=np.float32)
        for q,_ in s.fr: R=R@q
        return R
    def add(s,mat,prims,k=2.,paint=None):
        if s.fr:
            R=s.spin()
            for q in prims:
                q.a=s.to(q.a)
                if q.kind=='ring': q.b=R@q.b
                elif q.b is not None: q.b=s.to(q.b)
                if q.kind in('ball','box'): q.rot=R if q.rot is None else R@q.rot
            if paint is not None:
                f,fr=paint,list(s.fr)
                def paint(p,m):
                    for R,o in fr: p=(p-o)@R+o
                    return f(p,m)
        s.groups.append((mat,prims,k,paint)); return len(s.groups)-1   # one volume of one stuff, its shapes flowing together over k; paint(p, mat) may give parts of it another stuff
    def mark(s,p,what): s.marks.append((s.to(p),what))
    def turn(s,R,o=(0,0,0)): s.R=R; return s
def field(groups,p,which=False):
    best=np.full(len(p),1e9,np.float32); who=np.zeros(len(p),np.int16)
    for i,(m,prims,k,paint) in enumerate(groups):
        g=None
        for q in prims:
            d=q.d(p)
            if g is None: g=d
            elif k>0: h=np.maximum(k-np.abs(g-d),0)/k; g=np.minimum(g,d)-h*h*k*.25
            else: g=np.minimum(g,d)
        c=g<best; best=np.where(c,g,best); who[c]=i
    return (best,who) if which else best
def view(body, w, h, foot, u=1., yaw=0., light=LEFT, pitch=.12, ss=3, cut=(.18, .80)):
    """an array of names, a stuff and its tone a pixel (0 deep, 1 shade, 2 plain, 3 lit), '' where nothing is"""
    M=Rx(pitch)@Ry(yaw); n=ss
    X,Y=np.meshgrid((np.arange(w*n)+.5)/n,(np.arange(h*n)+.5)/n); vx=(X-foot[0])/u; vy=(foot[1]-Y)/u
    far=90.; o=np.stack([vx.ravel(),vy.ravel(),np.full(vx.size,far)],1).astype(np.float32)@M; dirn=V(0,0,-1)@M
    t=np.zeros(len(o),np.float32); live=np.arange(len(o)); hit=np.zeros(len(o),bool)
    for _ in range(60):
        d=field(body.groups,o[live]+t[live,None]*dirn); t[live]+=np.maximum(d*.92,.02); got=d<.06; hit[live[got]]=True; live=live[(~got)&(t[live]<2*far)]
        if not len(live): break
    ix=np.nonzero(hit)[0]; p=o[ix]+t[ix,None]*dirn; _,who=field(body.groups,p,True)
    e=.12; N=np.stack([field(body.groups,p+V(*a))-field(body.groups,p-V(*a)) for a in ((e,0,0),(0,e,0),(0,0,e))],1); N/=np.maximum(np.linalg.norm(N,axis=1,keepdims=True),1e-6)
    L=nrm(light)@M; lam=N@L; sh=np.zeros(len(p),bool)
    s=np.full(len(p),1.6,np.float32); q=p+N*.5; lv=np.nonzero(lam>0)[0]
    for _ in range(26):
        d=field(body.groups,q[lv]+s[lv,None]*L); b=d<.12; sh[lv[b]]=True; s[lv]+=np.maximum(d,.5); lv=lv[(~b)&(s[lv]<60)]
        if not len(lv): break
    ao=np.clip(field(body.groups,p+N*3.5)/3.5,0,1)
    tone=np.where((lam<cut[0])|sh,1,2); tone[(lam>cut[1])&~sh]=3; tone[(tone==1)&((lam<-.45)|(ao<.38))]=0; tone[(tone==2)&(ao<.25)]=1
    names=[]; ids={}
    mats=np.empty(len(p),object)
    for i,(m,_,_,paint) in enumerate(body.groups):
        k=who==i
        if k.any(): mats[k]=m; 
        if paint is not None and k.any(): mats[k]=paint(p[k],m)
    for m in sorted(set(mats)): ids[m]=len(names)+1; names.append(m)
    code=np.zeros(w*n*h*n,np.int32); code[ix]=[ids[m] for m in mats]; code[ix]=code[ix]*4+tone; grp=np.zeros(w*n*h*n,np.int32); grp[ix]=who+1
    dep=np.full(w*n*h*n,1e9,np.float32); dep[ix]=t[ix]
    blk=lambda a: a.reshape(h,n,w,n).transpose(0,2,1,3).reshape(h,w,n*n)
    cb=blk(code); db=blk(dep); out=np.zeros((h,w),np.int32); depth=np.full((h,w),1e9,np.float32)
    full=(cb>0).sum(2)
    for y,x in zip(*np.nonzero(full*2>=n*n)):
        c=cb[y,x]; c=c[c>0]; v,k=np.unique(c>>2,return_counts=True); m=v[k.argmax()]; q=np.sort(c[c>>2==m]&3); out[y,x]=m*4+q[len(q)//2]; depth[y,x]=np.median(db[y,x][cb[y,x]>0])
    out[int(foot[1]-body.floor*u)+1:]=0; out=clean(out)
    seen=np.full((h,w),'',object)
    for i,m in enumerate(names):
        for t in range(4): seen[out==(i+1)*4+t]=m+str(t)
    for q,mark in body.marks:
        v=M@q; mark(seen,int(math.floor(foot[0]+v[0]*u)),int(math.floor(foot[1]-v[1]*u)),far-v[2],depth,u<.8)
    return seen
def clean(a,least=4):   # patches of fewer pixels go with what is round them: a tone's first with its own stuff
    h,w=a.shape
    for _ in range(2):
        seen=np.zeros((h,w),bool)
        for y in range(h):
            for x in range(w):
                if a[y,x]==0 or seen[y,x]: continue
                v=a[y,x]; seen[y,x]=True; patch=[(y,x)]; near=Counter(); n=0
                while n<len(patch):
                    j,i=patch[n]; n+=1
                    for q,p in ((j-1,i),(j+1,i),(j,i-1),(j,i+1)):
                        if 0<=q<h and 0<=p<w:
                            if a[q,p]==v:
                                if not seen[q,p]: seen[q,p]=True; patch.append((q,p))
                            elif a[q,p]: near[int(a[q,p])]+=1
                if len(patch)<least and near:
                    own=[k for k in near if k>>2==v>>2]; to=max(own or near,key=lambda k:near[k])
                    for q in patch: a[q]=to
    return a

# ---- what they are made of: deep, shade, plain, lit. Shadows go toward plum, lights toward the lamp
RAMP=dict(skin=(0x7a4058,0xc07864,0xeeb08c,0xffdcb0),skin2=(0x5c3048,0x9c5850,0xd08864,0xf8bc88),mustard=(0x6c3c4c,0xb87040,0xecac44,0xffdc80),teal=(0x283458,0x2c6478,0x449c9c,0x94d4bc),mop=(0x2c1c34,0x44283c,0x684040,0x9c6450),
 denim=(0x242448,0x34386c,0x50588c,0x8088b0),boot=(0x3c1c34,0x642c38,0x984840,0xcc7454),blue=(0x242448,0x303c70,0x4c6498,0x88a4c4),leather=(0x3c1c34,0x6c3838,0xa05c44,0xd08c5c),copper=(0x5c1c30,0x983428,0xd45c2c,0xfc9c4c),
 kerchief=(0x6c2840,0xb04840,0xe87c4c,0xffb888),steel=(0x3c3c64,0x6c7498,0xa4b0c8,0xf8f4f0),wood=(0x3c1c34,0x6c3838,0xa4643c,0xdca05c),silver=(0x58507c,0x8c84a8,0xc8c0d0,0xf8f0ec),plum=(0x34184c,0x5c2860,0x8c4080,0xc070a0),
 cream=(0x7c607c,0xb898a0,0xecdcc8,0xfffcec),cello=(0x4c1c34,0x883830,0xc8602c,0xf8a04c),black=(0x1c1430,0x1c1430,0x2c2040,0x5c4868),brown=(0x34182c,0x64303a,0xa05848,0xe09868),hide=(0x2c1c3c,0x44304c,0x684a5c,0x9c7474),mitt=(0x74404c,0xa86c50,0xdca868,0xfce0a0),curl=(0x1c1430,0x2c1c3c,0x44304c,0x7c5464),red=(0x54183c,0x902c44,0xd04c48,0xfc8c6c),straw=(0x744048,0xb87848,0xecb858,0xffe49c),glow=(0xf8a048,0xffc868,0xffe8a0,0xfffce0),moss=(0x2c3454,0x44645c,0x7c9460,0xbccc84))
MARKS=dict(ink=0x241430,lash=0x4c2438,blush=0xe87c6c,mouth=0x8c3c48)
def dot(c, pts, small=None, tol=5.):   # pixels set by hand at a mark, where the mark is on this side; `small`: the ones for the small size
    def f(seen, x, y, z, depth, tiny):
        h, w = seen.shape
        if not (0 <= y < h and 0 <= x < w) or depth[y, x] < z - tol: return
        for q in small if tiny and small is not None else pts:
            dx, dy = q[:2]
            if 0 <= y + dy < h and 0 <= x + dx < w and seen[y + dy, x + dx]: seen[y + dy, x + dx] = q[2] if len(q) > 2 else c
    return f
EYE=lambda: dot('lash',[(0,0),(0,1),(0,2)],[(0,0),(0,1)])   # one soft upright stroke: round and shining, they stared
GLAD=lambda: dot('lash',[(-1,1),(0,0),(1,0),(2,1)],[(0,0),(1,0)])
SHUT=lambda: dot('lash',[(-1,1),(0,2),(1,2),(2,1)],[(-1,1),(0,1)])
SMILE=lambda c='mouth': dot(c,[(-1,0),(0,1),(1,1),(2,0)],[(0,0)])
CHEEK=lambda c='blush': dot(c,[(0,0),(1,0),(0,1),(1,1)],[(0,0)])
def arm(b,sh,hand,up,fore,pole,sleeve,r=(5,4.4,4.2),skin='skin',hr=3.8,bare=False,glove=None,cuff=.8):   # sleeve, forearm, hand; a thumb would be a pixel too many
    e=elbow(sh,hand,up,fore,pole); h=V(*hand); w=tuple(V(*e)+(h-V(*e))*cuff)
    if bare: b.add(sleeve,[rod(sh,tuple(V(*sh)+(V(*e)-V(*sh))*.6),r[0],r[0]*.98)],1); b.add(skin,[rod(sh,e,r[1]*.9,r[1]),rod(e,w,r[1],r[2])],2)
    else: b.add(sleeve,[rod(sh,e,r[0],r[1]),rod(e,w,r[1],r[2])],3)
    b.add(glove or skin,[ball(hand,hr)]+([rod(w,tuple(V(*w)+(h-V(*w))*.5),hr*.95,hr*.8)] if glove else []),2); return e

def you(right=(-13.5,18,2),left=(13.5,18,2),lean=0.,turn=0.,nod=0.,step=0.,wind=0.,rise=0.,sit=False):   # a drop: all coat, short legs, a mop. rise: on their toes; sit: on the ground, knees out
    b=Body(); r=rise-16 if sit else rise
    if sit:
        for x in (-1,1): b.add('denim',[rod((x*7,6,1),(x*18,7,10),5.4,5),rod((x*18,7,10),(x*5,4,18),5,4)],2); b.add('boot',[ball((x*3,4,19),6,4,4.4)])
    else:
      for x,z in ((-5.5,-step),(5.5,step)): b.add('denim',[rod((x,18+r,z*.4),(x,8+r*.4,z),4.8,4.3)]); b.add('boot',[ball((x*1.05,3.9,z+2.5),5.2,4.1,7.4),rod((x,4+r*.4,z-1),(x,9+r*.4,z-1),4.7,5.2)],2)
    b.push(Rx(lean),(0,20,0)); y=2+r
    b.add('mustard',[rod((0,37+y,0),(0,18+y,0),8,14),ball((0,16.4+y,0),14.6,3.6,13.4)],6)
    inv=b.spin().T; o=V(0,20,0); L=lambda p: tuple(inv@(V(*p)-o)+o)
    arm(b,(-9,37+y,0),L(right),12,12,(-.25,-1,-.5),'mustard',(4.8,4.9,5.2),hr=4.4,cuff=.5); arm(b,(9,37+y,0),L(left),12,12,(.25,-1,-.5),'mustard',(4.8,4.9,5.2),hr=4.4,cuff=.5)
    s,c=math.sin(wind),math.cos(wind); b.add('teal',[ring((0,43+y,0),(0,1,.1),7.4,3.5)]); b.add('teal',path([(-4,42+y,-7,3),(-7+1.5*s,34+y,-11.5,3.1),(-8+4*s,25+y+2*abs(s),-14.5-c,3.7)]),2)
    b.push(Ry(turn)@Rx(nod),(0,45+y,0)); h=56+y
    b.add('skin',[ball((0,h,1),12,11.6,11.6),ball((0,h-3,12.4),1.8,1.6,1.8)],1)
    b.add('mop',[ball((0,h+2.5,-1.6),13.4,12.2,12.8),ball((-7,h-4,-5.5),7,7.6,7),ball((7,h-4,-5.5),7,7.6,7),ball((0,h-7,-8),6.5,6,5)]+path([(-3,h+11,1,3.4),(-8,h+14.6,1,2.2),(-13,h+14.4,0,1)])+path([(5,h+10,5,4.5),(10.5,h+6.6,7,3),(13.6,h+2,6.4,1.4)])+path([(-5,h+9,7,5),(-10,h+5.5,8.5,3),(-13,h+1,7,1.4)])+path([(1,h+9,8,5),(4,h+5,11.6,2.2)])+path([(4,h-8,-9,4),(8,h-12.4,-9,1.2)])+path([(-4,h-8,-9,4),(-7,h-13,-10,1.2)]),2.5)
    if sit: b.floor=0
    return b
def smith(at=1.,shut=None,look=0.,breath=0.):   # a boulder: two great arms, a small steady face. at: 0 the hammer over the shoulder, 1 up, 2 on the iron
    K=[((-20,72,2),(.35,.62,-.7),-.04,0.),((-24,92,16),(.25,.85,-.45),-.10,.10),((-18,58,33),(-.12,-.40,.91),.26,-.10)]
    k=min(1,int(at)); t=at-k; A,B=K[k],K[k+1]; mixv=lambda a,c:V(*a)*(1-t)+V(*c)*t
    # the hand goes round its shoulder, not straight
    sh=V(-22,57,0); p,q=V(*A[0])-sh,V(*B[0])-sh; lp,lq=np.linalg.norm(p),np.linalg.norm(q); d=nrm(p/lp*(1-t)+q/lq*t+V(-.15,.1,0)*math.sin(math.pi*t)); hand=tuple(sh+d*(lp*(1-t)+lq*t)); way=nrm(mixv(A[1],B[1])); lean=A[2]*(1-t)+B[2]*t; nod=A[3]*(1-t)+B[3]*t
    b=Body(); shut=at>1.85 if shut is None else shut
    for x in (-10,10): b.add('denim',[rod((x,24,0),(x*1.1,8,0),9,7.5)]); b.add('boot',[ball((x*1.2,5,4),7.5,5.2,10.5)])
    b.push(Rx(lean),(0,24,0)); y=breath
    def apron(p,m): a=np.full(len(p),m,object); w=12.2+np.maximum(0,(46-p[:,1])*.34); a[(p[:,2]>1)&(np.abs(p[:,0])<w)&(p[:,1]<58+y)]='hide'; a[(p[:,2]>1)&(np.abs(np.abs(p[:,0])-10)<1.5)&(p[:,1]>=57+y)]='hide'; return a
    b.add('blue',[ball((0,45+y,0),22,20,17),ball((0,28,1),20,14,16),ball((-18,56+y,0),9.5),ball((18,56+y,0),9.5)],8,apron)
    inv=b.spin().T; o=V(0,24,0); L=lambda p: tuple(inv@(V(*p)-o)+o)
    h=V(*hand)
    arm(b,(-22,57+y,0),tuple(h),20,19,(-1,-.75,-.35),'blue',(8.4,6.8,8),'brown',8.4,True,'mitt')
    arm(b,(22,57+y,0),L((13,37,28)),20,19,(1,-.9,-.5),'blue',(8.4,6.8,8),'brown',8.4,True,'mitt')
    b.add('mitt',[ball(tuple(h+V(5.5,3,5)),4.2)]); w=nrm(way); b.add('wood',[rod(tuple(h-w*9),tuple(h+w*24),1.8)]); side=nrm(np.cross(V(1,0,0),w)); z=np.cross(side,w); Q=np.stack([side,w,z],1).astype(np.float32)
    b.add('steel',[box(tuple(h+w*25),12.5,4.4,4.4,1,Q),box(tuple(h+w*25+side*9.5),3.6,6.2,6.2,1,Q),box(tuple(h+w*25),3.4,5.2,5.2,1,Q)],0)
    b.push(Ry(look)@Rx(nod),(0,64+y,2)); hd=V(0,73+y,7)
    b.add('curl',[ball(tuple(hd+V(dx,dy,dz)),r) for dx,dy,dz,r in ((-12.5,0,-3,5.6),(-14.4,-6.6,-3,5.4),(-11,-12,-4,5.6),(12.5,0,-3,5.6),(14.4,-6.6,-3,5.4),(11,-12,-4,5.6),(-5,-12,-9,7),(5,-12,-9,7),(0,-4,-10,9),(0,3,-6,10))],1.2)
    b.add('brown',[ball(tuple(hd),12.4,11.6,11.6),ball(tuple(hd+V(0,-5,2)),10.8,7.6,9.6)],4); b.add('brown',[ball(tuple(hd+V(0,-2.6,12.2)),2.8,2.3,2.2)])
    b.add('kerchief',[ball(tuple(hd+V(0,7.4,-1.4)),13.2,8,12.8,Rx(-.18))],2); b.add('kerchief',path([(2,88+y,5,3),(8,92.5+y,5,2.5),(10,93+y,5,1.6)])+path([(2,88+y,5,3),(10.5,86.5+y,7,2.5),(12.5,85+y,7,1.6)]),1)
    for x in (-5.4,5.4): b.mark((x-.6,73+y,18.6),SHUT() if shut else EYE())
    b.mark((-.4,65.6+y,18.6),SMILE('ink')); return b
def cellist_seat(b,knee=13):   # the chair, and from the waist down
    b.add('wood',[box((0,24,-8),12,1.6,11,1)]); b.add('wood',[rod((x,24,z),(x*1.08,0,z*1.05),1.5) for x in (-10,10) for z in (-17,1)]); b.add('wood',[rod((x,24,-18),(x,56,-20),1.5) for x in (-9,9)]+[rod((-9,54,-20),(9,54,-20),2),rod((-9,46,-19.5),(9,46,-19.5),1.4)])
    b.add('plum',[ball((0,29,-5),12,7,11),rod((-7,29,0),(-knee,25,17),7.5,7),rod((7,29,0),(knee,25,17),7.5,7),rod((-knee,25,17),(-knee,9,17),7,8.6),rod((knee,25,17),(knee,9,17),7,8.6)],6)
    for x in (-knee,knee): b.add('cream',[rod((x,9,17),(x,4,17),3)]); b.add('boot',[ball((x*1.05,3,21),4.4,3.4,7.4)])
def cellist_back(b):
    b.add('teal',[rod((0,31,-6),(0,45,-5),9.4,8.2),rod((0,46,-5),(0,55,-3),9.2,8.4),ball((-7,56.5,-3),5.4),ball((7,56.5,-3),5.4)],6)
    b.add('cream',[ring((0,61.5,-1.6),(0,1,.25),4.6,2)]); b.add('skin',[rod((0,58,-3),(.5,70,0),4,3.8)])
def cellist_head(b,shut=True,side=0.):   # side: how far she holds it to the side; pushed on the neck, (0,66,0)
    P=lambda x,y,z:(side+x,77+y,2+z)
    b.add('skin',[ball(P(0,0,0),10.6,11,10.4),ball(P(0,-5,2),7.8,6.6,7.8)],4); b.add('skin',[ball(P(0,-2.4,10.6),1.8,1.9,2)])
    b.add('silver',[ball(P(0,3.6,-3),12,10.6,11),ball(P(-9,-.5,0),4,7.4,5),ball(P(9,-.5,0),4,7.4,5),ball(P(-5,8.2,5.4),6.6,3.6,4.6,Rz(.35)),ball(P(5,8,5.4),6.4,3.6,4.6,Rz(-.35))],2.5); b.add('silver',[ball(P(0,-6.5,-12),8,7,7)])
    for x in (-4.8,4.8): b.mark(P(x-.6,-.4,10.2),SHUT() if shut else EYE()); b.mark(P(x*1.55-.5,-4.6,8.6),CHEEK())
    b.mark(P(-.4,-6.6,9.8),dot('mouth',[(0,0),(1,0)],[(0,0)]))
def cellist(bow=0.,sway=0.,finger=0.,shut=True):   # a tall bend: long back, long neck, a silver cloud. bow: -1 at the frog, 1 at the tip
    b=Body()
    cellist_seat(b)
    a=V(1,10,25); c=V(-7,72,5); w=nrm(c-a); sd=nrm(np.cross(w,V(0,0,1))); fr=np.cross(sd,w)
    if fr[2]<0: fr,sd=-fr,-sd
    Q=np.stack([sd,w,fr],1).astype(np.float32); at=lambda q,s=0,f=0: tuple(a+w*q+sd*s+fr*f)
    b.add('cello',[ball(at(10),13,11,4.6,Q),ball(at(31),10.4,9.4,4.4,Q),box(at(21),7,9,3.9,2,Q)],3.5); b.add('black',[rod(at(24,0,5.4),at(62,0,3),1.7,1.4)]); b.add('cello',[rod(at(60,0,2),at(68,0,0),1.9,1.6),ball(at(70,0,1),2.6)]); b.add('wood',[rod(at(0),at(-11,0,1),.9)])
    v=nrm(V(1,.10-.05*bow,.06)); touch=V(*at(20,0,7.6)); hb=touch-v*(15+7*bow); b.add('cream',[rod(tuple(hb+v*1),tuple(hb+v*44),.62)],0); b.add('black',[rod(tuple(hb+V(0,1.8,0)),tuple(hb+v*44+V(0,1.3,0)),.75)],0)
    b.push(Rz(.05*sway)@Rx(.05),(0,30,-6))
    cellist_back(b)
    inv=b.spin().T; o=V(0,30,-6); L=lambda p: tuple(inv@(V(*p)-o)+o)
    arm(b,(-10,56.5,-2),L(hb),20,19,(-.8,-1,-.6),'teal',(5.2,4.6,4.4),'skin',3.7); arm(b,(10,56.5,-2),L(at(46+finger,1.5,3.6)),17,17,(1,-1,-.1),'teal',(5.2,4.6,4.4),'skin',3.7)
    b.push(Rz(-.12-.05*sway)@Rx(.06),(0,66,0)); cellist_head(b,shut,1.4); return b
def keeper(lamp=0.,step=0.):   # a post: long coat to the boots, a beard like a wave, a lantern. lamp: held out, 1 high, -1 low
    b=Body()
    for x,z in ((-5,-step),(5,step)): b.add('boot',[ball((x,4,z+3),5,4.2,8),rod((x,4,z),(x,14,z),4.6,4.6)],2)
    b.add('moss',[rod((0,66,0),(0,40,0),9.6,10.6),rod((0,40,0),(0,14,0),10.6,14),ball((-7,67,0),6),ball((7,67,0),6)],7)
    hand=(-23-3*lamp*(lamp<0),56+24*lamp,15); arm(b,(-10,66,0),hand,18,17,(-1,-1,-.4),'moss',(5.4,5,5.4),'skin2',3.9); arm(b,(10,66,0),(15,38,5),18,17,(1,-.5,-1),'moss',(5.4,5,5.4),'skin2',3.9)
    h=V(*hand); b.add('black',[ring(tuple(h-V(0,3.4,0)),(0,0,1),3,.7),rod(tuple(h-V(0,6.4,0)),tuple(h-V(0,8.4,0)),4.6,5),rod(tuple(h-V(0,18,0)),tuple(h-V(0,19,0)),5,5)],0); b.add('glow',[rod(tuple(h-V(0,10.4,0)),tuple(h-V(0,16.8,0)),5)])
    hd=V(0,83,3); b.add('skin2',[ball(tuple(hd),10.6,11,10.6),ball(tuple(hd+V(0,-1.8,11)),2.9,2.6,2.6),ball(tuple(hd+V(10.6,-1,-1)),2,3,2),ball(tuple(hd+V(-10.6,-1,-1)),2,3,2)],1)
    b.add('silver',[ball(tuple(hd+V(0,-9.6,4)),10,7.6,8.4),ball(tuple(hd+V(-1,-18,6.6)),7.4,8.6,5.4),ball(tuple(hd+V(-3.6,-5.4,10.6)),4.8,2.4,2.6,Rz(.3)),ball(tuple(hd+V(3.6,-5.4,10.6)),4.8,2.4,2.6,Rz(-.3)),ball(tuple(hd+V(0,1,-5)),11.4,8,8)],2)
    b.add('denim',[ball(tuple(hd+V(0,9.4,-1.4)),11.8,4.6,11.4),ball(tuple(hd+V(0,12.6,-1.6)),12.8,4.4,12.2),box(tuple(hd+V(0,8,10.6)),7,1,2.6,.9,Rx(.2))],2)
    for x in (-5,5): b.mark(tuple(hd+V(x-.6,2.8,10.2)),GLAD()); b.mark(tuple(hd+V(x*1.5-.5,-2.6,9)),CHEEK())
    return b
def postie(up=1.,wave=0.,step=2.):   # a ball: all bag and boots. up: the arm that waves, from the coat to over the cap; wave: from side to side
    b=Body()
    for x,z in ((-5,-step),(5,step)): b.add('cream',[rod((x,14,z*.5),(x,7,z),3.6,3.4)]); b.add('boot',[ball((x*1.05,3.6,z+2),5,3.9,7),rod((x,4,z-1),(x,7.6,z-1),4.4,4.8)],2)
    b.add('red',[ball((0,24,0),13.4,13.6,12.4),ball((0,15,0),13,4,12)],5)
    arm(b,(-9.5,31,1),(-18-3*up-4*wave,18+27*up-abs(wave),10-3*up),10.5,10.5,(-1,-.7,-.5),'red',(4.4,4.4,4.8),'skin',4.2,cuff=.55); arm(b,(9.5,31,1),(12,17,12),10.5,10.5,(1,-.6,-.6),'red',(4.4,4.4,4.8),'skin',4.2,cuff=.55)
    b.add('leather',[box((13,15,2),4.6,7,8.6,2)]); b.add('leather',path([(-8,34,8,1.4),(0,27,13,1.4),(9,20,11,1.4)]),0); b.add('cream',[box((12,23,4),1,4,5,.6,Rx(.3))])
    hd=V(0,46,2); b.add('skin',[ball(tuple(hd),12.2,11.4,11.6),ball(tuple(hd+V(0,-2.8,12)),1.7,1.6,1.6)],1)
    b.add('straw',[ball(tuple(hd+V(0,2.6,-2.4)),13.2,11.4,12),ball(tuple(hd+V(-10.6,-6,-1)),5,7,5.4),ball(tuple(hd+V(10.6,-6,-1)),5,7,5.4)]+path([(-8,50.6,8,3.2),(-1,52,10.4,2.8),(8,50.4,8,3)]),2)
    b.add('blue',[ball(tuple(hd+V(0,9.6,-1.6)),12.8,6.4,12.4),box(tuple(hd+V(0,6.4,12.4)),8,1,4,.9,Rx(.25))],2)
    for x in (-5,5): b.mark(tuple(hd+V(x-.6,-.2,11)),EYE()); b.mark(tuple(hd+V(x*1.6-.5,-4.8,9.4)),CHEEK())
    b.mark(tuple(hd+V(-.4,-6.4,10.8)),SMILE()); return b
def tone(name): return RAMP[name[:-1]][int(name[-1])] if name[-1] in '0123' else MARKS[name]
def own(have, also={}):   # a sheet's colour for each of ours: `have` its numbers by colour (0xrrggbb: number); the nearest one, unless `also` says which
    rgb = lambda c: np.array([c >> 16, c >> 8 & 255, c & 255], float)
    def to(name):
        if name in also: return also[name]
        q = rgb(tone(name)); return have[min(have, key=lambda c: ((rgb(c) - q) ** 2 * (3, 5, 2)).sum())]
    return to
def lay(sheet, seen, x, y, to, rows=None):   # a figure on a sheet at (x, y), as far down as `rows`; its window
    a = seen[:rows]; on = a != ''; h, w = a.shape; at = sheet.a[y:y + h, x:x + w]; assert not (at[on] > 3).any(), 'something is there already'
    at[on] = [to(n) for n in a[on]]; ys, xs = np.nonzero(on); return x + int(xs.min()), y + int(ys.min()), int(xs.max() - xs.min()) + 1, int(ys.max() - ys.min()) + 1
def picture(seen):
    im = np.zeros((*seen.shape, 4), np.uint8)
    for n in set(seen[seen != '']): c = tone(n); im[seen == n] = (c >> 16, c >> 8 & 255, c & 255, 255)
    return im
if __name__ == '__main__':
    from PIL import Image
    o = Image.new('RGBA', (360, 220), (74, 66, 104, 255))
    for u, foot in ((1., 130), (.5, 210)):
        for x, who, yaw in ((30, you(), math.pi - .7), (106, smith(1), -.5), (188, cellist(), -.45), (262, keeper(), -.35), (326, postie(), -.3)):
            q = Image.new('RGBA', o.size); q.paste(Image.fromarray(picture(view(who, 130, 130, (65, 124), u, yaw))), (x - 65, foot - 124)); o.alpha_composite(q)
    o.convert('RGB').resize((1440, 880), 0).save(sys.argv[1])
