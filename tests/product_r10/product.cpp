// Host oracles and a tiny file-boundary fake; no real device or user files.
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <algorithm>
#include "CalcLabBook.h"
#include "CalcLabCsv.h"
#include "ClockDivider.h"
#include "CalcTraceLine.h"
#include "CalcStorage.h"
#include "SystemFs.h"
using S=lab_csv::Status;
using B=lab_book::Book;
static std::map<std::string,std::string> disk;
struct Handle{std::string file;size_t off;};
static std::map<FIL*,Handle> handles;
enum Fault {None,Read,Write,Sync,Close,Corrupt,Short,Rename};static Fault fault=None;
static bool mount=true;
extern "C" bool SystemFSIsMounted(){return mount;}
extern "C" FRESULT f_stat(const TCHAR *p,FILINFO*){return disk.count(p)?FR_OK:FR_NO_FILE;}
extern "C" FRESULT f_open(FIL *f,const TCHAR *p,BYTE mode){
    assert(!handles.count(f));
    if(mode==(FA_CREATE_NEW|FA_WRITE)){if(disk.count(p))return FR_EXIST;disk[p]="";}
    else{assert(mode==FA_READ);if(!disk.count(p))return FR_NO_FILE;}
    memset(f,0,sizeof(*f));f->obj.objsize=disk.at(p).size();handles[f]={p,0};return FR_OK;
}
extern "C" FRESULT f_read(FIL *f,void *out,UINT ask,UINT *n){
    auto &h=handles.at(f);const auto &s=disk.at(h.file);
    if(fault==Read)return FR_DISK_ERR;
    *n=std::min(size_t(ask),s.size()-h.off);if(fault==Short&&*n)--*n;
    memcpy(out,s.data()+h.off,*n);h.off+=*n;
    if(fault==Corrupt&&*n&&h.file.find(".TMP")!=std::string::npos)static_cast<char*>(out)[0]^=1;
    return FR_OK;
}
extern "C" FRESULT f_write(FIL *f,const void *p,UINT len,UINT *n){
    auto &h=handles.at(f);auto &s=disk.at(h.file);assert(h.off==s.size());
    *n=fault==Write?len-1:len;s.append(static_cast<const char*>(p),*n);h.off+=*n;return FR_OK;
}
extern "C" FRESULT f_sync(FIL*f){assert(handles.count(f));return fault==Sync?FR_DISK_ERR:FR_OK;}
extern "C" FRESULT f_close(FIL*f){assert(handles.erase(f)==1);return fault==Close?FR_DISK_ERR:FR_OK;}
extern "C" FRESULT f_rename(const TCHAR*a,const TCHAR*b){
    if(fault==Rename)return FR_DISK_ERR;
    if(disk.count(b))return FR_EXIST;assert(disk.count(a));auto x=std::move(disk[a]);disk.erase(a);disk[b]=std::move(x);return FR_OK;
}
extern "C" FRESULT f_unlink(const TCHAR*p){assert(disk.erase(p)==1);return FR_OK;}
static bool stop(){return true;}
static void csv(){
    B b;
    disk["/DATA1.CSV"]="\xef\xbb\xbfX,Y\r\n-0, 1.25\r\n2,\n,3.0e-2";
    auto r=lab_csv::exchange(b,0,false,nullptr);assert(r.status==S::OK&&b.n==3&&b.changed&&std::signbit(b.value(0,0))&&b.value(0,0)==0&&b.value(0,1)==1.25);
    assert(std::isnan(b.value(1,1))&&std::isnan(b.value(2,0))&&b.value(2,1)==.03&&std::isnan(b.value(0,3)));
    assert(lab_csv::exchange(b,0,false,nullptr).status==S::Protected);
    std::string original=disk["/DATA1.CSV"];assert(lab_csv::exchange(b,0,true,nullptr).status==S::Exists&&disk["/DATA1.CSV"]==original);
    for(Fault v:{Write,Sync,Close,Corrupt,Rename}){disk.erase("/DATA2.TMP");fault=v;
        assert(lab_csv::exchange(b,1,true,nullptr).status!=S::OK);assert(!disk.count("/DATA2.CSV"));assert(handles.empty());}
    fault=None;disk.erase("/DATA2.TMP");disk["/DATA2.TMP"]="foreign";
    assert(lab_csv::exchange(b,1,true,nullptr).status==S::Exists&&disk["/DATA2.TMP"]=="foreign");disk.erase("/DATA2.TMP");
    assert(lab_csv::exchange(b,1,true,stop).status==S::Stopped&&!disk.count("/DATA2.CSV"));
    assert(lab_csv::exchange(b,1,true,nullptr).status==S::OK);
    assert(disk["/DATA2.CSV"].find("A,B,C,D\r\n-0,1.25,,\r\n2,,,\r\n")==0);
    // 1024 cells with actual binary64 extremes and signed zero, not formatted-answer equality.
    B big,back;
    for(unsigned j=0;j<256;++j)for(unsigned k=0;k<4;++k){
        int e=int((j*197+k*113)%2021)-1010;double x=std::ldexp((j*7+k+1)/449.,e);
        if(k==0&&j%11==0)x=std::numeric_limits<double>::denorm_min();if(k==1&&j%11==0)x=std::numeric_limits<double>::max();
        if(k==2&&j%11==0)x=-0.;if(k==3&&j%11==0)x=NAN;assert(big.set(j,k,x));}
    big.n=256;assert(lab_csv::exchange(big,2,true,nullptr).status==S::OK);
    assert(lab_csv::exchange(back,2,false,nullptr).status==S::OK&&back.n==256);
    for(unsigned j=0;j<256;++j)for(unsigned k=0;k<4;++k){double x=big.value(j,k),y=back.value(j,k);assert(std::isnan(x)?std::isnan(y):!memcmp(&x,&y,8));}
    for(auto s:{"1,2\n3,X","\"1\",2","1,2\n3,4,5","1,2,3,4,5","A,B\n1,2\n3,NAN","1e999,1","1e-999,2","A,Y\n1,2","9,5\r6"}){
        B clean;disk["/DATA4.CSV"]=s;auto q=lab_csv::exchange(clean,3,false,nullptr);assert(q.status==S::Format&&q.row&&clean.n==0&&!clean.changed);}
    for(Fault v:{Read,Short,Close}){B clean;disk["/DATA4.CSV"]="1,2\n3,4\n";fault=v;assert(lab_csv::exchange(clean,3,false,nullptr).status==S::Io&&clean.n==0&&!clean.changed);assert(handles.empty());}
    fault=None;B clean;disk["/DATA4.CSV"]="A,B,C,D\n";for(int i=0;i<257;i++)disk["/DATA4.CSV"]+="1,2,,\n";
    auto many=lab_csv::exchange(clean,3,false,nullptr);assert(many.status==S::Full&&many.row==258&&!clean.n);
    assert(lab_csv::exchange(clean,9,false,nullptr).status==S::NoFile);
    assert(lab_csv::exchange(clean,3,false,stop).status==S::Stopped&&!clean.n);
    mount=false;assert(lab_csv::exchange(clean,0,false,nullptr).status==S::Io);mount=true;
    assert(handles.empty());
}
static void clocktests(){
    namespace cd=study::clock_divider;cd::Result r{};
    assert(cd::uart(22.4,1e6,false,r)&&r.ticks==2&&fabs(r.error+30)<1e-12);
    assert(cd::uart(72,115200,false,r)&&r.ticks==39&&fabs(r.actual-115384.61538461539)<1e-8);
    assert(cd::timer(72,1000,72,25,r)&&r.ticks==1000&&r.high==250&&r.error==0.);
    assert(cd::timer(.065536,1,1,100,r)&&r.ticks==65536&&r.high==65536);
    assert(cd::timer(72,1000,72,0,r)&&!r.high);
    assert(!cd::timer(72,1e-9,1,50,r)&&!cd::timer(72,1e9,1,50,r)&&!cd::timer(72,1000,2.5,10,r)&&!cd::timer(72,1000,2,101,r));
    assert(!cd::uart(1e300,1e-290,false,r)&&!cd::uart(0,115200,false,r)&&!cd::uart(100,NAN,true,r));
    for(unsigned n=1;n<64;++n)for(unsigned fraction=1;fraction<100;++fraction){
        const double d=n+fraction/100.;assert(cd::best(d,1,128,true,r));double ref=HUGE_VAL;
        for(unsigned i=1;i<=128;++i)ref=std::min(ref,fabs(d/i-1));assert(fabs(fabs(r.error)/100.-ref)<3e-15);}
}
static void geometry(){
    trace_line::Frame f{};char s[128];trace_line::Point a,b;
    f.x=f.y=1;f.m=2;f.chain=true;assert(trace_line::equation(f,s,sizeof(s),false)&&!strcmp(s,"y=2*(x-1)+1"));
    assert(trace_line::segment(f,-2,2,-2,2,a,b));assert(fabs(a.y-2*a.x+1)<1e-14&&fabs(b.y-2*b.x+1)<1e-14);
    f.normal=true;assert(trace_line::equation(f,s,sizeof(s),false)&&!strcmp(s,"y=-0.5*(x-1)+1"));
    assert(trace_line::segment(f,-2,2,-2,2,a,b)&&a.x==-1&&a.y==2&&b.x==2&&fabs(2*b.y+b.x-3)<1e-14);
    f.m=f.x=f.y=0;assert(trace_line::equation(f,s,sizeof(s),false)&&!strcmp(s,"x=0"));assert(trace_line::segment(f,-1,1,-2,2,a,b)&&a.x==0&&b.x==0&&a.y==-2&&b.y==2);
    f.normal=false;assert(trace_line::equation(f,s,sizeof(s),false)&&!strcmp(s,"y=0"));
    f.x=-2;f.y=-3;f.m=0.125;assert(trace_line::equation(f,s,sizeof(s),true)&&strstr(s,"(x+2.0)")&&strstr(s,"-3.0"));
    f.normal=true;f.m=1e-200;assert(trace_line::equation(f,s,sizeof(s),true)&&s[0]=='x');
    f.m=std::numeric_limits<double>::max();assert(trace_line::equation(f,s,sizeof(s),true)&&s[0]=='x');
    f.error="unstable";assert(!trace_line::equation(f,s,sizeof(s),true)&&!trace_line::segment(f,-1,1,-1,1,a,b));
}
int main(){csv();clocktests();geometry();puts("PASS: CSV 1024-cell bitwise round trip, malformed and FAT fault fences; 6237 clock nearest-frequency comparisons; tangent/normal lines and clipping");}
