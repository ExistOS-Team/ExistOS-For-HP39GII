"""Independent frequency / crossing reference, requires scipy + numpy.
Run: python test_analysis_freq_scipy.py /path/to/analysis-freq-host
"""
import math
import subprocess
import sys
import numpy as np
from scipy import signal
from scipy.optimize import brentq

rng = np.random.default_rng(20261223)
cases = [
    ([2],[1,1]), ([2],[0,1]), ([20],[1,3,3,1]),
    ([4],[5,2,1]), ([4.5],[5,2,1]),
    ([1,-1],[1,1]), ([0],[1,1]), ([-2],[1]), ([2],[1]),
    ([2],[1,1e-9]), ([2],[1,1e8]), ([1],[1,0,1]),
    ([2,1],[1,1]), ([1,0,1],[1,0,1]), ([2,0,1],[1,0,1]),
]
for _ in range(1000):
    d = rng.integers(1,4)
    n = rng.integers(0,d+1)
    # Independently vary sign and scale of each coefficient. Real RHP
    # and LHP poles, large disparity, nonminimum-phase cases all included.
    a = rng.choice([-1.,1.],d+1)*10**rng.uniform(-3,3,d+1)
    b = rng.choice([-1.,1.],n+1)*10**rng.uniform(-3,3,n+1)
    cases.append((b,a))
pad = lambda p: np.pad(np.array(p,dtype=float),(0,4-len(p)))
data = ''.join(' '.join(str(v) for v in np.r_[pad(b),pad(a)])+'\n' for b,a in cases)
result = subprocess.run([sys.argv[1],'batch'],input=data,text=True,capture_output=True,check=True)
lines = result.stdout.splitlines()
assert len(lines)==len(cases), result.stderr
W = np.array([0.,1e-6,.001,.3,1.,3.,100.,1e6,1e12])
nf=nm=complete=uncertain=0
multi=0
maxerr=0.
for idx,((b,a),line) in enumerate(zip(cases,lines)):
    vals=np.array([float(x) for x in line.split()])
    co,ng,gc,gu,np_,pc,pu=map(int,vals[:7]); complete+=co; uncertain+=bool(gu or pu)
    gm=vals[7:7+2*ng].reshape((-1,2))
    pm=vals[7+2*ng:7+2*ng+2*np_].reshape((-1,2))
    rec=vals[7+2*(ng+np_):].reshape((-1,2))
    # scipy.signal.freqresp uses an independent LTI frequency implementation.
    # scipy's transfer conversion warns for zero coefficients; direct eval
    # verifies those and known axis singularities independently below.
    aa=np.array(a); bb=np.array(b)
    with np.errstate(all='ignore'):
        _, ref=signal.freqresp((bb[::-1],aa[::-1]),w=W)
    for w,(r,i),z in zip(W,rec,ref):
        if np.isfinite(z):
            if not np.isfinite(r):
                # Deliberate singularity/cancellation threshold: verify by
                # independent polynomial conditioning at this point.
                den=abs(np.polyval(aa[::-1],1j*w))
                bound=np.polyval(abs(aa)[::-1],w)
                assert den <= 1.01e-13*bound,(idx,w,den,bound)
                continue
            err=abs((r+1j*i)-z)/max(1e-20,abs(z))
            maxerr=max(maxerr,err); assert err<2e-9,(idx,w,r,i,z,err)
            nf+=1
        else:
            assert not (np.isfinite(r) and np.isfinite(i)),(idx,w,z)
    # Independent convolution at j*w and -j*w, followed by eigenvalue
    # polynomial roots in omega (not the implementation's x=w^2).
    bj=pad(b)*(1j**np.arange(4)); aj=pad(a)*(1j**np.arange(4))
    bp=np.convolve(bj,bj.conj()); ap=np.convolve(aj,aj.conj())
    gainpoly=np.real(bp-ap); phasepoly=np.imag(np.convolve(bj,aj.conj()))
    def positive(poly):
        roots=np.polynomial.polynomial.polyroots(np.trim_zeros(poly,'b')) if np.any(poly) else []
        return sorted([z.real for z in roots if z.real>0 and abs(z.imag)<1e-7*z.real and 1e-6<z.real<1e6])
    def h(w):
        return np.polyval(bb[::-1],1j*w)/np.polyval(aa[::-1],1j*w)
    for candidates,poly,is_pm,is_uncertain,continuum in [(gm,gainpoly,True,gu,gc),(pm,phasepoly,False,pu,pc)]:
        refw=[]
        for w in positive(poly):
            with np.errstate(all='ignore'): z=h(w)
            if not np.isfinite(z): continue
            if abs(np.polyval(aa[::-1],1j*w))<1e-11*np.polyval(abs(aa)[::-1],w): continue
            if is_pm and abs(abs(z)-1)<1e-6: refw.append(w)
            if not is_pm and z.real < -1e-12 and abs(z.imag)<1e-5*abs(z.real): refw.append(w)
        if not is_uncertain and not continuum:
            assert len(candidates)==len(refw),(idx,candidates,refw,co,gu,pu)
        for w,v in candidates:
            z=h(w)
            if is_pm:
                assert abs(abs(z)-1)<2.01e-7
                expected=(np.angle(z,deg=True)+180+180)%360-180
                diff=(v-expected+180)%360-180
            else:
                assert z.real<0 and abs(z.imag)<1.01e-7*abs(z.real)
                diff=v+20*np.log10(-z.real)
            assert abs(diff)<2e-6,(idx,w,v,diff)
            if not is_uncertain and not continuum:
                nearest=min(refw,key=lambda x:abs(x-w))
                assert abs(w-nearest)<2e-7*w,(idx,w,nearest)
            # Refine ordinary transverse roots with an independent bracket
            # around 0.1% of the candidate rather than trusting eigenvalues.
            fun=(lambda x:abs(h(x))-1) if is_pm else (lambda x:h(x).imag)
            l,r=w*.999,w*1.001
            if fun(l)*fun(r)<0:
                rr=brentq(fun,l,r,xtol=max(1e-15,w*1e-13))
                assert abs(rr-w)<2e-7*w,(idx,rr,w)
            nm+=1
    multi+=bool(ng>1 or np_>1)
print(f"SciPy reference: {len(cases)} models, {nf} finite frequency points, {nm} margin points, {multi} multiple-crossing models, {complete} complete, {uncertain} cautious; maximum frequency relative error {maxerr:.3g}")
