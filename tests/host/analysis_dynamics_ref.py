"""Independent random/reference comparison, fixed seed; run with built shared bridge."""
import ctypes as ct, itertools, sys, warnings
from collections import defaultdict
import numpy as np
from scipy import linalg, signal
import scipy

lib=ct.CDLL(sys.argv[1]); P=np.ctypeslib.ndpointer(dtype=np.float64,flags="C_CONTIGUOUS")
lib.analysis_roots.argtypes=[P,P];lib.analysis_roots.restype=ct.c_int
lib.analysis_locus.argtypes=[P,P,ct.c_double,P];lib.analysis_locus.restype=ct.c_int
lib.analysis_step.argtypes=[P,P,ct.c_double,P,ct.c_uint];lib.analysis_step.restype=ct.c_int
rng=np.random.default_rng(23018)
Stats=defaultdict(lambda:dict(accepted=0,rejected=0,worst=0.,case=""))
def stat(tag,err,case):
    row=Stats[tag]
    if err is None:
        row["rejected"]+=1;print(f"REJECT {tag}: {case}");return
    row["accepted"]+=1
    if err>row["worst"]:row.update(worst=err,case=case)
def roots_err(got,n,ref,scale):
    assert n==len(ref)
    if not n:return 0.
    z=got[:2*n:2]+1j*got[1:2*n:2]
    return min(max(abs(z[j]-ref[p[j]])/max(scale,abs(ref[p[j]])) for j in range(n)) for p in itertools.permutations(range(n)))
def coeff(p): return np.pad(np.array(p[::-1],dtype=np.float64),(0,4-len(p)))
def polyroots(p): return np.roots(np.trim_zeros(p[::-1],"f"))
def run(name,A,B,scale,T):
    # Model polynomial in normalized q=s/scale; reference solves this
    # independently to avoid needlessly ill-conditioned physical coordinates.
    physical_a=A/scale**np.arange(4)
    physical_b=B/scale**np.arange(4)
    norm=max(abs(physical_a).max(),abs(physical_b).max())
    a=np.ascontiguousarray(physical_a/norm);b=np.ascontiguousarray(physical_b/norm)
    out=np.zeros(6)
    for label,p,reference_p in [("poles",a,A),("zeros",b,B)]:
        ref=polyroots(reference_p)*scale
        n=lib.analysis_roots(p,out)
        stat(label,None if n<0 else roots_err(out,n,ref,scale),name)
    for K in (0.,.01,1.,10.,100.):
        refp=A+K*B;ref=polyroots(refp)*scale
        n=lib.analysis_locus(b,a,K,out)
        stat("locus",None if n<0 else roots_err(out,n,ref,scale),f"{name}/K={K}")
    num=61;out=np.zeros(num);t=np.linspace(0,T,num)
    # scipy.signal.tf2ss and independent scipy.linalg.expm augmented matrix.
    den=np.trim_zeros(A[::-1],"f");nn=np.trim_zeros(B[::-1],"f")
    if nn.size==0:nn=np.zeros(1)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore",signal.BadCoefficients)
        AA,BB,CC,DD=signal.tf2ss(nn,den)
    n=AA.shape[0];G=np.zeros((n+1,n+1));G[:n,:n]=AA;G[:n,n:n+1]=BB
    ref=np.array([float((DD[0,0]+CC@linalg.expm(G*tt)[:n,n])[0]) for tt in t])
    if not np.isfinite(ref).all(): raise AssertionError("nonfinite reference")
    ok=lib.analysis_step(b,a,float(T/scale),out,num)
    if ok:
        err=float(np.max(abs(out-ref)/np.maximum(1.,abs(ref))))
        stat("step",err,name)
    else:stat("step",None,name)

for n in (1,2,3):
    for i in range(120):
        real=rng.uniform(-2.,2.,n)
        if i%4==0:real=-abs(real)
        if i%3==1 and n>=2:
            r=real[0];v=rng.uniform(.001,2)
            p=[complex(r,v),complex(r,-v),*real[2:]]
        elif i%9==2 and n>=2:
            p=real.copy();p[1]=p[0] + (0 if i%2 else rng.choice([-1.,1.])*1e-7)
        else:p=real
        if i%17==0 and not (i%3==1 and n==2):p[-1]=0.
        A=coeff(np.poly(p).real)
        # proper and strictly proper (including direct feedthrough)
        m=rng.integers(0,n+1);B=coeff(rng.uniform(-2.,2.,m+1))
        if i%15==1:B=A*rng.uniform(-2.,2.) # complete cancellation
        if i%15==8 and len(p)>1 and np.isreal(p[-1]):
            B=coeff(np.poly([p[-1]])*rng.uniform(-2.,2.)) # common real root
        scale=10**rng.uniform(-5,5)
        T=float(rng.uniform(.2,8.))
        run(f"n={n}/i={i}/scale={scale:.3g}/Tnorm={T:.3g}",A,B,scale,T)
# Explicit time-window rejection, degree loss, and cancellation.
run("wide-osc-window",coeff([1,0,1]),coeff([1]),1.,60.)
run("degree-loss",coeff([1,1]),coeff([-1,0]),1.,3.)
run("unstable-factor-canceled",coeff([1,0,-1]),coeff([1,-1]),1.,8.)
run("triple-pole",coeff([1,3,3,1]),coeff([1]),1e3,8.)
run("near-triple-pole",coeff(np.poly([-1,-1+1e-5,-1-1e-5])),coeff([1]),1e-3,8.)
print(f"Reference NumPy {np.__version__}; SciPy {scipy.__version__}; RNG PCG64 seed=23018; 365 models")
for tag,row in Stats.items():
    print(f"{tag}: accepted={row['accepted']} rejected={row['rejected']} worst_norm_error={row['worst']:.9g} case={row['case']}")
assert Stats["step"]["worst"]<1e-8
# Multiple poles' position error is ill-conditioned: a triple root can
# split at O(eps^(1/3)) in either solver even though residual is excellent.
for tag in ("poles","zeros","locus"):assert Stats[tag]["worst"]<5e-5, Stats[tag]
