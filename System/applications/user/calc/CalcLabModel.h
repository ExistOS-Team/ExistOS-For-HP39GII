#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cfloat>
#include <utility>
namespace lab_book { struct Book; }
// Numerical routines are independent of LCD, FatFs and CAS slots.
namespace lab_model {
template<class B, class = void> struct MaskCheck {
    static bool excluded(const B &, unsigned) { return false; }
};
template<class B> struct MaskCheck<B, decltype((void)std::declval<const B&>().isExcluded(0u))> {
    static bool excluded(const B &b, unsigned i) { return b.isExcluded(i); }
};
template<class B> inline bool rowExcluded(const B &b, unsigned i, bool ignoreMask) {
    return !ignoreMask && MaskCheck<B>::excluded(b, i);
}
// Preserve the six LDT2 model identifiers; the origin-constrained model is 6.
enum class Model:uint8_t { Linear, Quadratic, Cubic, Logarithmic, Exponential, Power, Origin };
constexpr unsigned modelCount=7;
inline bool throughOrigin(Model m){return m==Model::Origin;}
inline unsigned firstCoeff(Model m){return throughOrigin(m)?1u:0u;}
inline unsigned degree(Model m){return m==Model::Cubic?3:m==Model::Quadratic?2:1;}
inline unsigned parameterCount(Model m){return degree(m)+1-firstCoeff(m);}
inline bool logX(Model m){return m==Model::Logarithmic||m==Model::Power;}
inline bool logY(Model m){return m==Model::Exponential||m==Model::Power;}
inline const char *name(Model m){switch(m){
case Model::Linear:return "Linear";case Model::Quadratic:return "Quadratic";case Model::Cubic:return "Cubic";case Model::Logarithmic:return "Logarithmic";case Model::Exponential:return "Exponential";case Model::Origin:return "Through origin";default:return "Power";}}
inline bool admissible(double x){return std::isfinite(x)&&fabs(x)<=1e150&&(!x||fabs(x)>=1e-150);}
struct Fit{
 Model model=Model::Linear;uint16_t used=0,missing=0,groups=0;
 bool valid=false,originalValid=false;
 // Original worksheet index, never an ordinal in a compacted vector. Fits
 // can omit incomplete X/Y pairs. 256 does not denote an actual row.
 uint16_t worstRow=256,worstLevel=256; // earliest physical row of the strongest replicated-level discrepancy
 double center=0,scale=1,yScale=1,beta[4]{},sse=NAN,r2=NAN,rmse=NAN,noise=NAN,lack=NAN,f=NAN;
 // Original basis: c0,c1,c2,c3; for exp/power c0=A, c1=k.
 // SE is fit-space OLS covariance propagated into this basis (delta
 // method for exp/log-amplitude), undefined if no residual degrees of freedom.
 double coeff[4]{},se[4]={NAN,NAN,NAN,NAN};
 double originalPredict(double x)const {
  if(!originalValid||!admissible(x)||(logX(model)&&x<=0))return NAN;
  if(model==Model::Exponential)return coeff[0]*exp(coeff[1]*x);
  if(model==Model::Power)return coeff[0]*exp(coeff[1]*log(x));
  const double v=logX(model)?log(x):x;
  int p=degree(model);double y=coeff[p];while(p--)y=y*v+coeff[p];return y;
 }
 double predict(double x)const {
  if(!valid||!admissible(x)||(logX(model)&&x<=0))return NAN;
  double t=((logX(model)?log(x):x)-center)/scale;
  int p=degree(model);double y=0;
  if(throughOrigin(model))y=beta[0]*t;
  else {y=beta[p];while(p--)y=y*t+beta[p];}
  y*=yScale;if(logY(model))y=exp(y);
  return std::isfinite(y)?y:NAN;
 }
};
// Result stored in a worksheet. The moment accumulator is deliberately
// separate: no scratch data survives in the permanent Book or aliases uB.
struct Measure {
 uint16_t used=0,missing=0;double mean=0,m2=0,uA=NAN,uB=NAN,combined=NAN;
};
struct Moments {
 uint16_t used=0,missing=0;
 double origin=0,scale=0,offsetMean=0,scaledM2=0,sum=0,correction=0;
 // Callers restrict finite inputs to the worksheet's +/-1e150 measurement
 // domain. Sums and centered square sums of <=256 such samples fit binary64.
 void add(double v){
  if(!std::isfinite(v)){++missing;return;}
  if(!used)origin=v;
  ++used;
  const double t=sum+v;
  correction+=fabs(sum)>=fabs(v)?(sum-t)+v:(v-t)+sum;sum=t;
  const double d=v-origin,mag=fabs(d);
  if(mag>scale){
   const double ratio=scale/mag;offsetMean*=ratio;scaledM2*=ratio*ratio;scale=mag;
  }
  if(scale){
   const double z=d/scale,delta=z-offsetMean;
   offsetMean+=delta/used;scaledM2+=delta*(z-offsetMean);
  }
 }
 double mean()const{return used?(sum+correction)/used:0;}
 // The norm remains usable even when M2 would underflow (near-equal
 // samples at 1e-150). Multiply by scale after taking the square root.
 double residualNorm()const{return sqrt(fmax(0.,scaledM2))*scale;}
 Measure finish(double ub)const{
  const double norm=residualNorm();
  Measure r;r.used=used;r.missing=missing;r.mean=mean();r.m2=norm*norm;r.uB=ub;
  if(used>1)r.uA=norm/sqrt(double(used-1)*used);
  if(std::isfinite(r.uA)&&std::isfinite(ub))r.combined=hypot(r.uA,ub);
  return r;
 }
};
// Optional bounded index for actual repeated-X diagnostics on larger,
// unsorted laboratory runs. Exact binary64 equality decides membership;
// the hash only chooses where to look. Visiting from the last physical row
// builds each group's forward, stable original-row list (including +/-0).
struct GroupIndex {
 uint8_t *next=nullptr;unsigned distinct=0;
 ~GroupIndex(){free(next);}
 template<class B> __attribute__((noinline)) void make(const B &b,unsigned xc,unsigned yc,bool ignore){
  if(b.n<32||b.n>256)return;
  unsigned cap=64;while(cap<2u*b.n)cap*=2;
  next=static_cast<uint8_t*>(calloc(1,b.n+cap+cap/8));if(!next)return;
  uint8_t *head=next+b.n,*seen=head+cap;
  for(unsigned i=b.n;i--;){
   if(rowExcluded(b,i,ignore))continue;
   const double x=b.value(i,xc);if(!std::isfinite(x)||!std::isfinite(b.value(i,yc)))continue;
   uint64_t bits=0;if(x!=0)memcpy(&bits,&x,sizeof(bits));
   uint32_t h=uint32_t(bits)^uint32_t(bits>>32);h^=h>>16;h*=0x7feb352du;h^=h>>15;
   unsigned k=h&(cap-1);for(;;k=(k+1)&(cap-1)){
    const uint8_t mask=uint8_t(1u<<(k&7));auto &used=seen[k>>3];
    if(!(used&mask)){used|=mask;++distinct;next[i]=uint8_t(i);head[k]=uint8_t(i);break;}
    if(b.value(head[k],xc)==x){next[i]=head[k];head[k]=uint8_t(i);break;}
   }
  }
 }
};
// Split post-QR expansion & replicate pure-error pass into a separate noinline
// helper so lab_model::fit() does not hold r[4][5] + a[4][4] + inv[4][4] +
// Moments + visited[8] simultaneously on the 4 KiB UI task stack!
template<class B> __attribute__((noinline)) void fitDetails(
        const B &b, unsigned xc, unsigned yc, Model m,
        const double r[4][6], double errFit, double originalScale, double originalResidualNorm, Fit &f, bool ignoreMask=false){
 const unsigned p=parameterCount(m);
 // Expand normalized powers in original (x or ln(x)) basis by
 // repeated multiplication with affine T. Avoid explicit large binomials.
 double a[4][4]{},inv[4][4]{};a[0][0]=throughOrigin(m)?f.yScale/f.scale:f.yScale;
 const double shift=-f.center/f.scale,stretch=1/f.scale;
 for(unsigned k=1;k<p;++k)for(unsigned j=0;j<=k;++j)
  a[j][k]=(j?a[j-1][k-1]*stretch:0)+(j<k?a[j][k-1]*shift:0);
 f.originalValid=true;
 for(unsigned j=0;j<p;++j){
  double c=0;for(unsigned k=j;k<p;++k)c+=a[j][k]*f.beta[k];
  f.coeff[j+firstCoeff(m)]=c;if(!std::isfinite(c))f.originalValid=false;
 }
 if(logY(m)&&f.originalValid){
  f.coeff[0]=exp(f.coeff[0]);if(!(f.coeff[0]>0)||!std::isfinite(f.coeff[0]))f.originalValid=false;
  // First row Jacobian dA/d(log A)=A. Other row is unchanged.
  for(unsigned k=0;k<p;++k)a[0][k]*=f.coeff[0];
 }
 if(f.originalValid&&f.used>p){
  // R^-1; covariance of normalized OLS beta = sigma² R^-1 R^-T.
  for(unsigned k=0;k<p;++k)for(int j=int(p)-1;j>=0;--j){
   double q=unsigned(j)==k?1:0;
   for(unsigned l=j+1;l<p;++l){q-=r[j][l]*inv[l][k];}
   inv[j][k]=q/r[j][j];
  }
  const double sigma=errFit/sqrt(double(f.used-p));
  for(unsigned j=0;j<p;++j){
   double norm=0;
   for(unsigned k=0;k<p;++k){double q=0;for(unsigned l=0;l<p;++l)q+=a[j][l]*inv[l][k];norm=hypot(norm,q);}
   if(std::isfinite(norm)&&std::isfinite(sigma*norm))f.se[j+firstCoeff(m)]=sigma*norm;
  }
 }
 // Expanded representation can be ill-conditioned even though normalized
 // fit is valid (e.g. cubic around x=1e12). Refuse misleading original
 // equation if it cannot reproduce fitted values across the input domain.
 if(f.originalValid)for(unsigned i=0;i<b.n;++i){
  if(rowExcluded(b,i,ignoreMask))continue;
  double x=b.value(i,xc),y=b.value(i,yc);if(!std::isfinite(x)||!std::isfinite(y))continue;
  double expected=f.predict(x),actual=f.originalPredict(x);
  if(!std::isfinite(actual)||fabs(expected-actual)>1e-9*fmax(fmax(fabs(expected),originalScale),1e-150)+32*DBL_MIN){f.originalValid=false;break;}
 }
 if(!f.originalValid)for(double &v:f.se)v=NAN;
 // Replicate groups (exact X) compute pure error on original scale.
 // F-test only justified for original-scale least-squares polynomial/line.
 if(logY(m))return;
 // Strictly ordered, complete X levels cannot contain replicates. Determine
 // this on the accepted original pairs only. Missing/excluded rows neither
 // break order nor become observations. Unsorted or tied series take the
 // original general grouping path. No extra row buffer or heap allocation.
 bool asc=true,desc=true,seen=false;double last=0;
 for(unsigned i=0;i<b.n&&(asc||desc);++i){
  const double x=b.value(i,xc);
  if(rowExcluded(b,i,ignoreMask)||!std::isfinite(x)||!std::isfinite(b.value(i,yc)))continue;
  if(seen){asc=asc&&x>last;desc=desc&&x<last;}seen=true;last=x;
 }
 if(asc||desc){
  f.groups=f.used;
  if(f.used>p){
   // Keep the same hypot-scaled norm used before squaring; SSE itself
   // can underflow. Reconstructed RMSE * sqrt(n) is not bit-identical.
   // The general singleton-group pass below is avoidable when the caller
   // supplies the original, unsquared residual norm.
   const double norm=originalResidualNorm/sqrt(double(f.used-p));f.lack=norm*norm;
  }
  return;
 }
 GroupIndex groups;groups.make(b,xc,yc,ignoreMask);
 if(groups.next&&groups.distinct==f.used){
  // General singleton-group SSE follows original physical row order, just
  // like originalResidualNorm. Preserve the unsorted general path's old
  // worstLevel discriminator (different from the monotonic contract above).
  f.groups=f.used;
  if(f.used>p){const double v=originalResidualNorm/sqrt(double(f.used-p));f.lack=v*v;}
  if(f.worstRow<b.n&&fabs(b.value(f.worstRow,yc)-f.predict(b.value(f.worstRow,xc)))>64*DBL_EPSILON*originalScale)
   f.worstLevel=f.worstRow;
  return;
 }
 uint32_t visited[8]{};double pureNorm=0,lackNorm=0,peak=0;
 for(unsigned i=0;i<b.n;++i){
  if(rowExcluded(b,i,ignoreMask))continue;
  double x=b.value(i,xc),y=b.value(i,yc);
  if(!std::isfinite(x)||!std::isfinite(y)||(visited[i/32]&(1u<<(i%32))))continue;
  Moments group{};++f.groups;
  if(groups.next){
   for(unsigned j=i;;j=groups.next[j]){visited[j/32]|=1u<<(j%32);group.add(b.value(j,yc));if(groups.next[j]==j)break;}
  }else for(unsigned j=i;j<b.n;++j)if(!rowExcluded(b,j,ignoreMask)&&b.value(j,xc)==x&&std::isfinite(b.value(j,yc))){visited[j/32]|=1u<<(j%32);group.add(b.value(j,yc));}
  pureNorm=hypot(pureNorm,group.residualNorm());
  const double d=group.mean()-f.predict(x),weighted=sqrt(double(group.used))*d;
  lackNorm=hypot(lackNorm,weighted);
  if(fabs(weighted)>peak&&fabs(d)>64*DBL_EPSILON*originalScale){
   peak=fabs(weighted);f.worstLevel=uint16_t(i);
  }
 }
 if(f.used>f.groups){pureNorm/=sqrt(double(f.used-f.groups));f.noise=pureNorm*pureNorm;}
 if(f.groups>p){lackNorm/=sqrt(double(f.groups-p));f.lack=lackNorm*lackNorm;}
 if(f.used>f.groups&&f.groups>p&&pureNorm>0){double z=lackNorm/pureNorm;z*=z;if(std::isfinite(z))f.f=z;}
}
// Normalization and operation order are shared by the ordinary fit and multi-response comparator.
__attribute__((noinline)) inline void qrPush(double r[4][6],double*row,unsigned p,unsigned len,unsigned start=0){
  for(unsigned j=start;j<p;++j){double a=r[j][j],v=row[j],h=hypot(a,v);
   if(!h)continue;
   double c=a/h,s=v/h;
   // The eliminated column is never read again; retain the exact
   // rounded diagonal expression, omit only its dead lower component.
   r[j][j]=c*a+s*v;
   for(unsigned k=j+1;k<len;++k){double q=r[j][k],w=row[k];r[j][k]=c*q+s*w;if(j+1<p)row[k]=-s*q+c*w;}
  }
}
__attribute__((noinline)) inline bool qrSolve(const double r[4][6],unsigned p,unsigned rhs,double*beta){
 for(int j=int(p)-1;j>=0;--j){
  if(fabs(r[j][j])<=64*DBL_EPSILON*r[0][0])return false;
  double z=r[j][rhs];for(unsigned k=j+1;k<p;++k)z-=r[j][k]*beta[k];beta[j]=z/r[j][j];
  if(!std::isfinite(beta[j]))return false;
 }
 return true;
}
// Book must provide n and value. Streaming normalized QR via Givens
// rotations avoids a normal-equations matrix, no n-sized buffers.
template<class B> Fit fit(const B &b, unsigned xc,unsigned yc,Model m,bool details=true,bool ignoreMask=false){
 Fit f{};f.model=m;double lo=HUGE_VAL,hi=-HUGE_VAL,ys=0,originalScale=0;
 const bool origin=throughOrigin(m);const unsigned p=parameterCount(m);
 const bool lx=logX(m),ly=logY(m);
 const size_t cacheN=(lx||ly)&&b.n>=16?(size_t(lx?b.n:0)+size_t(ly?b.n:0)):0;
 double *logBuf=cacheN?static_cast<double*>(malloc(cacheN*sizeof(double))):nullptr;
 struct FreeBuf{double *p;~FreeBuf(){free(p);}} ownLog{logBuf};
 double *lxBuf=(logBuf&&lx)?logBuf:nullptr;
 double *lyBuf=(logBuf&&ly)?(logBuf+(lx?b.n:0)):nullptr;
 for(unsigned i=0;i<b.n;++i){
  if(rowExcluded(b,i,ignoreMask))continue;
  double x=b.value(i,xc),y=b.value(i,yc);
  if(!std::isfinite(x)||!std::isfinite(y)){++f.missing;continue;}
  if(!admissible(x)||!admissible(y)||(lx&&x<=0)||(ly&&y<=0))return f;
  originalScale=fmax(originalScale,fabs(y));
  if(lx){x=log(x);if(lxBuf)lxBuf[i]=x;}
  if(ly){y=log(y);if(lyBuf)lyBuf[i]=y;}
  lo=fmin(lo,x);hi=fmax(hi,x);ys=fmax(ys,fabs(y));++f.used;
 }
 if(f.used<p||(!origin&&!(hi>lo)))return f;
 f.center=origin?0:lo*.5+hi*.5;f.scale=fmax(fabs(lo-f.center),fabs(hi-f.center));f.yScale=ys?ys:1;
 if(!(f.scale>0))return f;
 double r[4][6]{};
 for(unsigned i=0;i<b.n;++i){
  if(rowExcluded(b,i,ignoreMask))continue;
  double x=b.value(i,xc),y=b.value(i,yc);
  if(!std::isfinite(x)||!std::isfinite(y))continue;
  if(lx)x=lxBuf?lxBuf[i]:log(x);
  if(ly)y=lyBuf?lyBuf[i]:log(y);
  double row[5]={1,0,0,0,0},t=(x-f.center)/f.scale;
  if(origin)row[0]=t;else for(unsigned j=1;j<p;++j)row[j]=row[j-1]*t;
  row[p]=y/f.yScale;
  qrPush(r,row,p,p+1);
 }
 if(!qrSolve(r,p,p,f.beta))return f;
 f.valid=true;Moments mv{};double err=0,errFit=0,largest=-1,zeroNorm=0;
 for(unsigned i=0;i<b.n;++i){
  if(rowExcluded(b,i,ignoreMask))continue;
  double x=b.value(i,xc),y=b.value(i,yc);if(!std::isfinite(x)||!std::isfinite(y))continue;
  // All accepted X domain checks happened before QR. Predict once
  // from this normalized coordinate and reuse that *same* Horner value
  // for coefficient variance. A summary-only comparison has no such SE.
  const double tx=((lx?(lxBuf?lxBuf[i]:log(x)):x)-f.center)/f.scale;
  double yf=f.beta[p-1];if(origin)yf*=tx;else for(int j=int(p)-2;j>=0;--j)yf=yf*tx+f.beta[j];
  double pred=yf*f.yScale;if(ly)pred=exp(pred);
  if(!admissible(pred)){f.valid=false;return f;}double d=y-pred;
  // One comparison inside the existing, original-Y prediction pass. Equal
  // magnitudes keep the earliest physical row; +0/-0 is still an observation.
  const double mag=fabs(d);if(mag>largest){largest=mag;f.worstRow=i;}
  err=hypot(err,d);if(origin)zeroNorm=hypot(zeroNorm,y);else mv.add(y);
  if(details)errFit=hypot(errFit,(ly?(lyBuf?lyBuf[i]:log(y)):y)/f.yScale-yf);
 }
 free(ownLog.p);ownLog.p=nullptr;
 f.sse=err*err;f.rmse=err/sqrt(double(f.used));
 // R^2(0) for the constrained model: denominator sum(y^2), not centered SST.
 const double totalNorm=origin?zeroNorm:mv.residualNorm();if(totalNorm>0){const double ratio=err/totalNorm;f.r2=1-ratio*ratio;}
 if(details)fitDetails(b,xc,yc,m,r,errFit,originalScale,err,f,ignoreMask);
 return f;
}
// Borrow only the observation blocks and mask during the synchronous fit.
// Native Data, Sheet, and materialized formula columns now run ONE instantiation
// on the original double values. No ownership, mutation, filtering or renumbering.
struct ObservationView {
 const double (*block[16])[4];
 const uint8_t *mask;
 unsigned n;
 bool isExcluded(unsigned r) const { return ((mask[r>>3]>>(r&7))&1u)!=0; }
 double value(unsigned r,unsigned c) const {
  if(r>=n||c>=4||!block[r>>4])return NAN;
  return block[r>>4][r&15u][c];
 }
};
inline Fit fit(const lab_book::Book &b,unsigned x,unsigned y,Model m,bool details=true,bool ignoreMask=false);

}
