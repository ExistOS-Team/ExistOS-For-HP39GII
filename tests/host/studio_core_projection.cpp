// Compile this source twice against frozen R1 and Studio R2 include roots.
// Hash only mathematically meaningful/initialized values (never union padding).
#include "System/applications/user/workbench/AnalysisUI.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <cstdlib>
using namespace study::analysis;
static uint64_t h;
static void mix(const void *d,size_t n){auto p=(const unsigned char*)d;while(n--){h^=*p++;h*=1099511628211ull;}}
static unsigned seed=19773;
static unsigned rng(){seed=1664525u*seed+1013904223u;return seed;}
int main() {
  unsigned valid[4]={},unresolved[4]={};
  for(int m=0;m<360;++m)for(int k=0;k<4;++k){
    State v{};v.init();v.mode=Mode(k);v.cache.lo=k==3?0:.01;v.cache.hi=k==3?10:100;
    // Repeat each model for the four modes with a deterministic independent generator.
    seed=19773u+unsigned(m);
    for(int t=0;t<4;++t){v.model.a[t]=int(rng()%15)-7;v.model.b[t]=int(rng()%13)-6;}
    int n=1+m%3;for(int t=n+1;t<4;++t)v.model.a[t]=v.model.b[t]=0;
    if(!v.model.a[n])v.model.a[n]=1;
    if(m%6==0)v.model.b[1]=v.model.b[2]=v.model.b[3]=0;
    if(m%11==0)v.model.b[0]=v.model.b[1]=v.model.b[2]=v.model.b[3]=0;
    if(m%13==0){v.model.a[0]=2;v.model.a[1]=0;v.model.a[2]=1;v.model.a[3]=0;v.model.b[3]=0;}
    if(m%9==0){v.cache.lo=k==3?0:1e-6;v.cache.hi=1e6;}
    bool ok=v.curve();h=1469598103934665603ull;mix(&ok,sizeof(ok));mix(&v.cache.gaps,sizeof(v.cache.gaps));
    if(ok){
      ++valid[k];mix(&v.cache.box,sizeof(v.cache.box));mix(v.cache.discontinuity,sizeof(v.cache.discontinuity));
      if(k==3)mix(v.cache.roots,sizeof(v.cache.roots));else mix(v.cache.points,sizeof(v.cache.points));
    } else ++unresolved[k];
    std::printf("%d %d %016llx\n",m,k,(unsigned long long)h);
  }
  for(unsigned j=0;j<4;++j)std::fprintf(stderr,"mode %u: %u accepted, %u unresolved\n",j,valid[j],unresolved[j]);
}
