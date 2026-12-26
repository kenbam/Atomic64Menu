# The see-through shell with the circuit board inside, as an 8-bit image with a palette that the menu fills in.
# 0-239 dark to plastic to white, 240-247 gold, 248-255 red light
import numpy as np, sys
rng=np.random.default_rng(64); W,H=640,480
Y,X=np.mgrid[0:H,0:W].astype(np.float32)
def rr(x0,y0,x1,y1,r):  # signed distance to a rounded rectangle, negative inside
    cx,cy=(x0+x1)/2,(y0+y1)/2; qx=np.abs(X-cx)-(x1-x0)/2+r; qy=np.abs(Y-cy)-(y1-y0)/2+r
    return np.hypot(np.maximum(qx,0),np.maximum(qy,0))+np.minimum(np.maximum(qx,qy),0)-r
def m(d,s=1.0): return np.clip(0.5-d/s,0,1)
def blur(a,n):
    for _ in range(n):
        p=np.pad(a,1,mode='edge'); a=(p[:-2,1:-1]+p[2:,1:-1]+p[1:-1,:-2]+p[1:-1,2:]+4*p[1:-1,1:-1])/8
    return a
def board():
    a=np.full((H,W),74,np.float32); gold=np.zeros((H,W),np.float32)
    def seg(x0,y0,x1,y1,w,v):
        dx,dy=x1-x0,y1-y0; L=max(1e-3,np.hypot(dx,dy)); t=np.clip(((X-x0)*dx+(Y-y0)*dy)/L/L,0,1)
        d=np.hypot(X-x0-t*dx,Y-y0-t*dy)-w; k=m(d,1.2); a[:]=a*(1-k)+v*k
    for bus in range(17):       # bundles of lines with 45 degree bends
        x,y=rng.integers(-40,W),rng.integers(-20,H); n=rng.integers(3,9); hor=rng.random()<.5
        pts=[(x,y)]
        for k in range(4):
            l=rng.integers(40,190); s=rng.choice([-1,1])
            x,y=(x+l,y) if (k%2==0)==hor else (x+s*0,y+l) ; pts.append((x,y)); x,y=x+22,y+s*22; pts.append((x,y))
        for i in range(n):
            o=i*5.5
            for (p,q),(r,s) in zip(pts,pts[1:]): seg(p+(o if not hor else 0),q+(o if hor else 0),r+(o if not hor else 0),s+(o if hor else 0),0.9,104)
    for _ in range(120):        # vias
        x,y=rng.integers(0,W),rng.integers(0,H); d=np.hypot(X-x,Y-y); k=m(d-3.4); a[:]=a*(1-k)+128*k; k=m(d-1.3); a[:]=a*(1-k)+30*k
    def chip(x,y,w,h):
        for px in range(x+6,x+w-4,8):
            for yy in (y-7,y+h): k=m(rr(px,yy,px+4,yy+7,1)); a[:]=a*(1-k)+150*k
        for py in range(y+6,y+h-4,8):
            for xx in (x-7,x+w): k=m(rr(xx,py,xx+7,py+4,1)); a[:]=a*(1-k)+150*k
        k=m(rr(x,y,x+w,y+h,3)); a[:]=a*(1-k)+30*k; k=m(np.hypot(X-x-10,Y-y-10)-3); a[:]=a*(1-k)+52*k
        k=m(np.abs(rr(x+5,y+5,x+w-5,y+h-5,2))-.6); a[:]=a*(1-k)+40*k
    for c in ((60,96,108,96),(214,262,132,120),(470,330,96,74),(440,60,74,74),(300,90,60,92),(30,320,120,60),(560,180,60,110)): chip(*c)
    for i in range(9):          # capacitors
        x,y=rng.integers(20,W-20),rng.integers(20,H-20); d=np.hypot(X-x,Y-y); k=m(d-11); a[:]=a*(1-k)+58*k; k=m(np.abs(d-10)-1); a[:]=a*(1-k)+140*k; k=m(np.abs(X-x)-1.2)*m(d-8); a[:]=a*(1-k)+110*k
    return blur(a,3)            # the plastic is not perfectly clear
def bevel(a,d,depth,lit=1.0,w=3.0):
    # Light from the top left on the edge of a recess (depth<0) or a raised part (depth>0)
    gy,gx=np.gradient(d); s=-(gx*.5+gy*.86)*np.sign(depth); k=np.exp(-(d/w)**2)
    return a+k*s*70*lit*-1*np.sign(-1)
def shell(trays,posts=True):
    a=board()
    # The curve of the shell: lighter where it bends up, a soft band of light across
    a*=1.12-0.28*((Y/H)-.15)**2*2-0.22*np.abs((X/W)-.5)**2*2
    for i in range(9):          # vents in the top
        k=m(rr(424+i*20,-10,434+i*20,14,5)); a=a*(1-k)+18*k
    band=np.exp(-((Y-0.13*X-10)/26)**2)*26+np.exp(-((Y-0.13*X-52)/5)**2)*20; a+=band*(Y<200)
    for (x0,y0,x1,y1,r,dark) in trays:
        d=rr(x0,y0,x1,y1,r); k=m(d,2); a=a*(1-k)+(a*dark)*k
        gy,gx=np.gradient(d); s=(gx*.45+gy*.9); e=np.exp(-(d/2.2)**2); a+=e*s*78; a-=np.exp(-((d+5)/4)**2)*(gy<-.3)*18
    if posts:
        for x,y in ((16,16),(624,16),(16,464),(624,464)):
            d=np.hypot(X-x,Y-y); k=m(d-11); a=a*(1-k)+(a*.6+40)*k; a+=np.exp(-((d-10)/1.6)**2)*(np.where(Y-y+X-x<0,80,20)); k=m(np.abs((X-x)+(Y-y))-2)*m(d-6); a=a*(1-k)+20*k
    d=rr(2,2,638,478,26); a+=np.exp(-((d+4)/2.4)**2)*np.where(Y<240,95,36); k=m(-d,2); a=a*(1-k)+4*k
    return a
def save(name,a):
    bay=np.array([[0,8,2,10],[12,4,14,6],[3,11,1,9],[15,7,13,5]])/16-.5
    a=np.clip(a+np.tile(bay,(H//4,W//4))*3,0,239).astype(np.uint8)
    open(name,'wb').write(a.tobytes())
out=sys.argv[1]
save(out+'/shell_list.tex',shell([(26,51,404,432,16,.40),(420,62,614,250,14,.55),(420,262,614,432,14,.40)]))
save(out+'/shell_disc.tex',shell([(26,54,614,206,16,.5),(26,214,614,366,16,.5),(26,374,614,428,14,.42)]))
save(out+'/shell_game.tex',shell([(26,24,290,428,18,.50),(302,24,614,428,16,.40)]))
# Gel pill, light and alpha
def pill(name,w,h):
    global X,Y; Y,X=np.mgrid[0:h,0:w].astype(np.float32); r=h/2-1; d=rr(1,1,w-1,h-1,r)
    v=150+60*(1-Y/h); v+=np.exp(-((Y-h*.24)/(h*.11))**2)*110*m(rr(7,3,w-7,h*.45,h*.2),2); v+=np.exp(-((Y-h*.86)/(h*.13))**2)*50; v-=np.exp(-(d/1.6)**2)*95
    al=m(d)*255; ia=np.stack([np.clip(v,0,255),al],-1).astype(np.uint8)
    open(name,'wb').write(ia.tobytes())
pill(out+'/pill.tex',368,25); pill(out+'/pill_s.tex',96,22); pill(out+'/disc.tex',22,22)
# Wood for the counter and the shelves
Y,X=np.mgrid[0:32,0:128].astype(np.float32); w=128+34*np.sin(Y*1.1+2.2*np.sin(X*2*np.pi/128)+rng.normal(0,.25,(32,1)))+18*np.sin(Y*2.7+1.2*np.sin(X*4*np.pi/128+1))+rng.normal(0,7,(32,128)); w[0]-=60; w[31]-=30
open(out+'/wood.tex','wb').write(np.clip(w,0,255).astype(np.uint8).tobytes())
