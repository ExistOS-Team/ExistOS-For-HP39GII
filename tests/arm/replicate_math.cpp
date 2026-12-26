#include "../../System/applications/user/calc/CalcReplicateFit.h"
#include <boost/math/distributions/fisher_f.hpp>
#include <algorithm>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
using namespace calc_stats;
static void check(bool ok,const char *s){if(!ok){std::fprintf(stderr,"FAIL %s\n",s);std::exit(1);}}
static RepFit go(const std::vector<double>&xx,const std::vector<double>&yy){
 auto x=xx,y=yy; CalcStats s{};check(summarize(x.data(),y.data(),x.size(),1,s),"summarize");return replicateFit(s);
}
static bool near(double a,long double b,long double tol=2e-10L){
 return std::fabs((long double)a-b)<=tol*std::max(1e-280L,std::fabs(b));
}
int main(){
 using V=std::vector<double>;
 V x{0,0,1,1,2,2},y{0,2,5,7,4,6};
 auto v=go(x,y);check(v.state==RepStatus::Ok&&v.worst==2&&near(v.f,6)&&near(v.p,0.09172111331157184L),"closed form");
 check(go(V{1,1,2,2},V{1,2,4,5}).state==RepStatus::Levels,"2 groups");
 check(go(V{1,2,3},V{1,2,4}).state==RepStatus::Repeats,"no replicates");
 check(go(x,V{0,0,6,6,5,5}).state==RepStatus::NoNoise,"zero noise, no F");
 check(go(x,V{0,0,0,0,0,0}).state==RepStatus::NoNoise,"all flat");
 check(go(x,V{1e151,0,6,7,3,4}).state==RepStatus::Range,"range");
 auto zero=go(x,V{-1,1,1,3,3,5});check(zero.f==0&&zero.p==1&&zero.worst==RepFit::noRow,"exact straight means");
 std::mt19937 gen(190722);unsigned solved=0;
 for(unsigned pass=0;pass<900;++pass){
  V xx,yy;unsigned g=3+gen()%5;double offsetX=pass%3==0?1e13:0,offsetY=pass%4==0?1e12:0;
  const double scale=pass%5==0?1e-75:pass%5==1?1e75:1;
  for(unsigned k=0;k<g;++k) for(unsigned i=0,n=2+gen()%2;i<n;++i){
   xx.push_back(offsetX+.5*k);yy.push_back((offsetY+2*k*k+int(gen()%35)-17)*scale);}
  // Randomize order to verify nonconsecutive equal X levels.
  for(int i=int(xx.size())-1;i>0;--i){int j=gen()%(i+1);std::swap(xx[i],xx[j]);std::swap(yy[i],yy[j]);}
  // Independent oracle on translated actual binary64 inputs; avoid cancellation in long double at 1e13.
  std::map<double,std::vector<long double>> rows;long double X=0,Y=0;
  for(size_t i=0;i<xx.size();++i){X+=((long double)xx[i]-xx[0]);Y+=((long double)yy[i]-yy[0]);rows[xx[i]].push_back((long double)yy[i]-yy[0]);}
  X/=xx.size();Y/=xx.size();long double A=0,B=0;
  for(size_t i=0;i<xx.size();++i){long double dx=((long double)xx[i]-xx[0])-X,dy=((long double)yy[i]-yy[0])-Y;A+=dx*dx;B+=dx*dy;}
  long double within=0,between=0;
  for(auto &row:rows){long double m=0;for(auto y:row.second)m+=y;m/=row.second.size();for(auto y:row.second)within+=(y-m)*(y-m);
   long double delta=m-(Y+B/A*(((long double)row.first-xx[0])-X));between+=row.second.size()*delta*delta;}
  if(within==0||between==0)continue;
  auto c=go(xx,yy);const long double num=between/(g-2),den=within/(xx.size()-g),f=num/den;
  auto ref=boost::math::cdf(boost::math::complement(boost::math::fisher_f_distribution<long double>(g-2,xx.size()-g),f));
  check(c.state==RepStatus::Ok&&near(c.noise,std::sqrt(den))&&near(c.lack,std::sqrt(num))&&near(c.f,f)&&near(c.p,ref,1.5e-9),"random scaled reference");
  ++solved;
 }
 std::printf("PASS 7 fixed/domain + %u independently grouped, long double OLS, Boost F survival comparisons\n",solved);
}
