"""film_motion.py FILM:first:count:x:y:w:h ...: how far a box of the picture (960x540 places) moves from each picture to the next. In-betweens
that land halfway give equal steps in pairs; 0 and a full step in turn is 30 fps; a step and a step back is judder. Plan 0294."""
import sys,subprocess,numpy as np
W,H=960,540
def shift(a,b):
    w=np.hanning(a.shape[0])[:,None]*np.hanning(a.shape[1]); A=np.fft.rfft2((a-a.mean())*w); B=np.fft.rfft2((b-b.mean())*w)
    R=B*np.conj(A); c=np.fft.irfft2(R/(np.abs(R)+1e-3*np.abs(R).max()),a.shape); y,x=np.unravel_index(c.argmax(),c.shape)
    def sub(l,m,r): d=l-2*m+r; return 0 if d==0 else .5*(l-r)/d
    h,k=c.shape; fy=y+sub(c[(y-1)%h,x],c[y,x],c[(y+1)%h,x]); fx=x+sub(c[y,(x-1)%k],c[y,x],c[y,(x+1)%k])
    return (fx-k if fx>k/2 else fx),(fy-h if fy>h/2 else fy)
for spec in sys.argv[1:]:
    f,a,n,x,y,w,h=spec.split(':'); a,n,x,y,w,h=map(int,(a,n,x,y,w,h))
    p=subprocess.Popen(['ffmpeg','-v','error','-threads','1','-i',f,'-vf',f"select='between(n,{a},{a+n-1})',scale={W}:{H},crop={w}:{h}:{x}:{y}",'-fps_mode','passthrough','-pix_fmt','gray','-f','rawvideo','-'],stdout=subprocess.PIPE)
    last=None; S=[]
    while len(q:=p.stdout.read(w*h))==w*h:
        v=np.frombuffer(q,np.uint8).reshape(h,w).astype(float)
        if last is not None: S.append(shift(last,v))
        last=v
    S=np.array(S); print(f.split('/')[-1],a,x,y)
    for i in (0,1): print('  '+'xy'[i],' '.join(f'{t:.1f}' for t in S[:,i]))
