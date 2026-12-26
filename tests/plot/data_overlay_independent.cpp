// Ordinary classroom measurement/fit overlay: independent coordinate oracle.
#include "CalcDataOverlay.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <cfloat>
#include <vector>
#include <array>

using calc_data::Bounds; using calc_data::Overlay;
struct Stroke {int x,y,u,v;bool fit;};
struct Capture {
    std::vector<Stroke> ink;
    void line(int x,int y,int u,int v,bool fit) {
        assert(0<=x&&x<256&&0<=u&&u<256&&0<=y&&y<98&&0<=v&&v<98);
        ink.push_back({x,y,u,v,fit});
    }
    unsigned count(bool fit) const{
        unsigned n=0;for(auto s:ink)n+=s.fit==fit;return n;
    }
};
const Bounds original{-6.5,6.5,-2.4,2.4};
static double px(const Bounds &v,double x) {
    return double((static_cast<long double>(x)-v.xmin)*255/
                  (static_cast<long double>(v.xmax)-v.xmin));
}
static double py(const Bounds &v,double y) {
    return double((v.ymax-static_cast<long double>(y))*97/
                  (static_cast<long double>(v.ymax)-v.ymin));
}
static void truth(const std::vector<double> &x,const std::vector<double> &y,
                  double &p0,double &p1) {
    long double mx=0,my=0,var=0,cov=0;
    for(unsigned i=0;i<x.size();++i){mx+=x[i];my+=y[i];}
    mx/=x.size();my/=x.size();
    double lo=x[0],hi=x[0];
    for(unsigned i=0;i<x.size();++i){
        lo=std::fmin(lo,x[i]);hi=std::fmax(hi,x[i]);
        var+=(x[i]-mx)*(x[i]-mx);cov+=(x[i]-mx)*(y[i]-my);
    }
    const long double slope=cov/var;
    p0=double(my+slope*(lo-mx));p1=double(my+slope*(hi-mx));
}
static CalcStats stats(std::vector<double> x,std::vector<double> y){
    CalcStats s;
    assert(x.size()==y.size() && calc_stats::summarize(x.data(),y.data(),x.size(),2,s));
    return s;
}
static unsigned checkMarkers(const Overlay &s,const Bounds &v,const Capture &c){
    std::vector<Stroke> marks;
    for(auto k:c.ink)if(!k.fit)marks.push_back(k);
    unsigned count=0;
    for(unsigned i=0;i<s.n;++i){
        const double x=s.pair[i][0],y=s.pair[i][1];
        if(x<v.xmin||x>v.xmax||y<v.ymin||y>v.ymax)continue;
        assert(marks.size()>=4*(count+1));
        auto a=marks[4*count],b=marks[4*count+1],d=marks[4*count+2],e=marks[4*count+3];
        // Each open diamond has a centre determined independently from the
        // user's current X/Y limits; the four edges close in source row order.
        assert(fabs(a.x-px(v,x))<=.51&&fabs(a.v-py(v,y))<=.51);
        assert(a.u==b.x&&a.v==b.y&&b.u==d.x&&b.v==d.y&&d.u==e.x&&d.v==e.y&&e.u==a.x&&e.v==a.y);
        ++count;
    }
    assert(marks.size()==4*count);return count;
}
int main(){
    for(const auto &data : std::vector<std::array<std::vector<double>,2>>{
        {{{-4,-1,1,5},{-7,-1,3,11}}},
        {{{5,1,-3,1,0},{-2,4,6,7,1}}},
        {{{1e15,1e15+2,1e15+1,1e15+4},{-1e15,-1e15+2,-1e15+1,-1e15+5}}},
        {{{-3e-150,-1e-150,1e-150,2e-150},{1e-150,2e-150,-1e-150,-3e-150}}}
    }){
        auto s=stats(data[0],data[1]);
        Overlay o;assert(o.load(s,0,original,256,98));
        assert(o.hasFit&&o.fitEnabled&&o.rDefined&&!o.fromTable&&o.xSlot==0&&o.ySlot==1);
        assert(o.original.xmin==original.xmin&&o.original.ymax==original.ymax);
        for(unsigned i=0;i<o.n;++i)assert(o.pair[i][0]==data[0][i]&&o.pair[i][1]==data[1][i]);
        double a,b;truth(data[0],data[1],a,b);
        // Reconstruct the robust fit in long double independently; the
        // absolute precision bound matters for large offsets.
        assert(fabs(o.fitY0-a)<=4*DBL_EPSILON*std::fmax(fabs(a),fabs(b))+1e-300);
        assert(fabs(o.fitY1-b)<=4*DBL_EPSILON*std::fmax(fabs(a),fabs(b))+1e-300);
        Capture c;calc_data::draw(o,o.fitted,256,98,c);
        assert(checkMarkers(o,o.fitted,c)==o.n&&c.count(true)>0);
        assert(o.toggleFit());Capture points;calc_data::draw(o,o.fitted,256,98,points);
        assert(points.count(true)==0&&checkMarkers(o,o.fitted,points)==o.n);
        o.enabled=false;Capture hidden;calc_data::draw(o,o.fitted,256,98,hidden);
        assert(hidden.ink.empty());
        printf("PASS source list fit and exact original row order, n=%u\n",unsigned(o.n));
    }
    for(const auto &data:std::vector<std::array<std::vector<double>,2>>{
        {{{2,2,2},{-5,0,7}}},
        {{{-3,0,4},{2,2,2}}},
        {{{3},{-4}}}
    }){
        auto s=stats(data[0],data[1]);Overlay o;
        assert(o.load(s,8,original,256,98)&&!o.rDefined);
        bool horizontal=s.x.low!=s.x.high;
        assert(o.hasFit==horizontal&&o.fitEnabled==horizontal);
        Capture c;calc_data::draw(o,o.fitted,256,98,c);
        assert(checkMarkers(o,o.fitted,c)==o.n);
        if(horizontal){
            assert(o.fitY0==2&&o.fitY1==2);
            for(auto edge:c.ink)if(edge.fit)assert(edge.y==edge.v);
        }else assert(c.count(true)==0&&!o.toggleFit());
        printf("PASS constant/one-point shape, fit=%d r undefined\n",int(horizontal));
    }
    auto s=stats({-4,-1,1,5},{-7,-1,3,11});
    Overlay table;assert(table.loadTable(s,3,original,256,98));
    assert(table.fromTable&&table.xSlot==3&&table.ySlot==0);
    const Bounds narrow{-1.5,1.5,-2,2};
    Capture c;calc_data::draw(table,narrow,256,98,c);
    assert(checkMarkers(table,narrow,c)==1);
    for(auto e:c.ink)if(e.fit){
        for(auto xy:{std::array<int,2>{e.x,e.y},std::array<int,2>{e.u,e.v}}){
            double x=narrow.xmin+(narrow.xmax-narrow.xmin)*xy[0]/255;
            double y=narrow.ymax-(narrow.ymax-narrow.ymin)*xy[1]/97;
            assert(fabs(y-(2*x+1))<.1); // independent pixel quantization
        }
    }
    Capture outside;calc_data::draw(table,Bounds{20,21,20,21},256,98,outside);
    assert(outside.ink.empty());
    CalcStats enormous{};enormous.n=2;enormous.ySlot=2;
    enormous.pair[0][0]=-DBL_MAX;enormous.pair[1][0]=DBL_MAX;
    enormous.pair[0][1]=1;enormous.pair[1][1]=2;
    Overlay refused;assert(!refused.load(enormous,0,original,256,98));
    enormous.ySlot=0;assert(!refused.load(enormous,0,original,256,98));
    printf("PASS clipped fit, no extrapolation, table provenance, unrepresentable range refusal\n");
}
