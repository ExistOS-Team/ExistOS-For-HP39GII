#include <cassert>
#include <cstring>
#include <cstdio>
#include <cmath>
#include "Numeric.h"
#include "Measures.h"
#include "CalcPlotRpn.h"
#include "ExtendedSolver.h"
#include "FormulaSheet.h"
#include "ComplexRoots.h"
using namespace study;
static bool go(){return false;}
static bool stop(){return true;}
int main(){
  Answers out{};
  const double a[]={1,0,0,0,1}, b[]={1,0,0,0,0,0,-1}, c[]={1,0,1,0};
  assert(complexRoots(a,4,out,go)==Issue::OK&&out.n==4);
  for(unsigned i=0;i<4;i++){assert(fabs(fabs(out.x[i])-sqrt(.5))<1e-10);assert(fabs(fabs(out.im[i])-sqrt(.5))<1e-10);}
  assert(complexRoots(b,6,out,go)==Issue::OK&&out.n==6);
  for(unsigned i=0;i<6;i++)assert(fabs(hypot(out.x[i],out.im[i])-1)<1e-10);
  assert(complexRoots(c,3,out,go)==Issue::OK&&out.n==3);
  assert(complexRoots(a,4,out,stop)==Issue::Stopped);
  FormulaDraft f{};
  for(unsigned i=0;i<24;i++){
    assert(f.load(i)&&f.n>=2&&f.unknown==0);
    for(unsigned j=0;j<f.n;j++)assert(!*f.values[j]);
  }
  assert(f.load(6));assert(!strcmp(f.names[0],"U")&&!strcmp(f.names[1],"I")&&!strcmp(f.names[2],"R"));
  strcpy(f.values[1],"2");strcpy(f.values[2],"6");assert(f.solve(false,out,go)==Issue::OK&&out.n==1&&fabs(out.x[0]-12)<1e-8);
  f.unknown=2;strcpy(f.values[0],"12");assert(f.solve(false,out,go)==Issue::OK&&out.n==1&&fabs(out.x[0]-6)<1e-8);
  ExtendedDraft e{};
  assert(e.integrate(false,out,go)==Issue::OK&&e.rows==24&&e.phaseOK&&fabs(out.x[0]-exp(1.0))<1e-7);
  for(unsigned i=0;i<e.rows;++i)assert(e.samples[2][i]==e.samples[1][i]);
  for(unsigned i=0;i<e.rows;i++){assert(fabs(e.samples[1][i]-exp(e.samples[0][i]))<2e-6);if(i)assert(e.samples[0][i]>e.samples[0][i-1]);}
  strcpy(e.ode,"0");strcpy(e.param[1],"1e-50");
  assert(e.integrate(false,out,go)==Issue::OK&&out.x[0]==1e-50&&!e.rows&&!e.phaseOK);
  strcpy(e.param[1],"0");
  assert(e.integrate(false,out,go)==Issue::OK&&out.x[0]==0&&e.rows==24&&e.phaseOK);
  strcpy(e.param[0],"1e-50");
  assert(e.integrate(false,out,go)==Issue::OK&&out.x[0]==0&&!e.rows&&!e.phaseOK);
  strcpy(e.param[0],"0");strcpy(e.param[1],"1");
  strcpy(e.ode,"x+y");
  assert(e.integrate(false,out,go)==Issue::OK&&e.phaseOK);
  for(unsigned i=0;i<e.rows;i++)assert(fabs(e.samples[2][i]-(double(e.samples[0][i])+e.samples[1][i]))<1e-6);
  strcpy(e.param[0],"1");strcpy(e.param[3],"0");strcpy(e.ode,"y");
  assert(e.integrate(false,out,go)==Issue::OK&&e.phaseOK&&e.samples[0][0]==1&&e.samples[0][e.rows-1]==0);
  strcpy(e.param[0],"0");strcpy(e.param[3],"1");
  assert(f.loadExpression("x*x=4"));assert(f.n==1&&f.unknown==0);
  strcpy(f.favorites.slot[0],f.raw);assert(f.load(6));assert(f.loadFavorite(0)&&!strcmp(f.raw,"x*x=4"));
  // The current auto bracket searches around the seed, not just [0,100].
  // Both independent mathematical roots lie in that window.
  assert(f.solve(false,out,go)==Issue::OK&&out.n==2&&fabs(out.x[0]+2)<1e-8&&fabs(out.x[1]-2)<1e-8);
  assert(!f.loadExpression("x+y+z+a+b+c+d+e+f=9")&&!strcmp(f.raw,"x*x=4"));
  e.second=true;strcpy(e.ode,"-y");
  assert(e.integrate(false,out,go)==Issue::OK&&out.n==2&&fabs(out.x[0]-cos(1.0))<1e-7&&fabs(out.x[1]+sin(1.0))<1e-7);
  for(unsigned i=0;i<e.rows;i++)assert(fabs(hypot(e.samples[1][i],e.samples[2][i])-1)<2e-6);
  assert(e.integrate(false,out,stop)==Issue::Stopped&&!e.rows);
  puts("PASS: 24 blank formula templates, both Ohm reversals, separated complex roots, RK4 trajectory, underflow fences, phase and cancellation");
}
