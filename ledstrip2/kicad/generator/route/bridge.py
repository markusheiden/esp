"""bridge.py board net layerlist: try straight / L-shaped locked tracks between two unconnected clusters."""
import sys, itertools, pcbnew
F=pcbnew.FromMM; mm=pcbnew.ToMM
b=pcbnew.LoadBoard(sys.argv[1]); net=sys.argv[2]
A=[tuple(map(float,p.split(','))) for p in sys.argv[3].split(';')]
B=[tuple(map(float,p.split(','))) for p in sys.argv[4].split(';')]
layers=[b.GetLayerID(l) for l in sys.argv[5].split(',')]
CL=F(0.17)
def obstacles(layer):
    o=[]
    for t in b.GetTracks():
        if t.GetNetname()==net: continue
        if t.GetClass()=='PCB_VIA' or t.GetLayer()==layer: o.append(t.GetEffectiveShape(layer))
    for fp in b.GetFootprints():
        for p in fp.Pads():
            if p.GetNetname()==net: continue
            if p.IsOnLayer(layer): o.append(p.GetEffectiveShape(layer))
            elif p.HasHole(): o.append(p.GetEffectiveHoleShape())
    return o
def ok(seg,obs,w):
    s=pcbnew.SHAPE_SEGMENT(pcbnew.VECTOR2I(F(seg[0][0]),F(seg[0][1])),pcbnew.VECTOR2I(F(seg[1][0]),F(seg[1][1])),F(w))
    return not any(s.Collide(o,CL) for o in obs)
best=None
for layer in layers:
    obs=obstacles(layer)
    for w in (1.0,0.8,0.6,0.5,0.4):
        for a,c in itertools.product(A,B):
            for mid in (None,(a[0],c[1]),(c[0],a[1])):
                segs=[(a,c)] if mid is None else [(a,mid),(mid,c)]
                if all(ok(s,obs,w) for s in segs):
                    L=sum(((s[0][0]-s[1][0])**2+(s[0][1]-s[1][1])**2)**.5 for s in segs)
                    cand=(-w,L,layer,segs)
                    if best is None or cand[:2]<best[:2]: best=cand
        if best and -best[0]==w: break
print('best',best and (-best[0],round(best[1],2),b.GetLayerName(best[2]),best[3]))
if best and len(sys.argv)>6:
    for s in best[3]:
        t=pcbnew.PCB_TRACK(b); t.SetLayer(best[2]); t.SetNet(b.FindNet(net)); t.SetWidth(F(-best[0]))
        t.SetStart(pcbnew.VECTOR2I(F(s[0][0]),F(s[0][1]))); t.SetEnd(pcbnew.VECTOR2I(F(s[1][0]),F(s[1][1]))); b.Add(t)
    b.Save(sys.argv[6])
