#include "CalcResponseBridge.h"
#include "CalcLabBook.h"
#include "../workbench/AnalysisUI.h"
#include "VerifiedCsv.h"
#include <new>
#include <stdio.h>
namespace response_bridge {
using namespace study;
using namespace analysis;
struct Sweep {
    const State &s; bool (*stop)();
    sys::Model norm{}; double w_step=1.0;
    bool begin(){
        if(!s.sweepAvailable()||!sys::normalize(s.model,norm))return false;
        if(s.mode!=Step){w_step=exp((log(s.cache.hi)-log(s.cache.lo))/double(samples-1));}
        return true;
    }
    void row(unsigned i,double &w_cur,double (&v)[3])const{
        const double f=double(i)/(samples-1);
        if(s.mode==Step){
            v[0]=i==0?0.0:i+1==samples?s.cache.hi:s.cache.hi*f;
        }else{
            if(i==0)w_cur=s.cache.lo;
            else if(i+1==samples)w_cur=s.cache.hi;
            else w_cur*=w_step;
            v[0]=w_cur;
        }
        v[1]=v[2]=NAN;
        if(s.mode==Step){v[1]=s.cache.step[i];return;}
        sys::Cx h;
        if(s.mode==Bode&&State::atAxisFrequency(v[0],s.cache.bode.axisZero))return;
        if(!sys::detail::freqNorm(norm,v[0],h))return; // singular frequency stays missing
        if(s.mode==Nyquist){v[1]=h.r;v[2]=h.i;return;}
        if(!h.r&&!h.i)return; // 0 dB and 0 degrees would both be false
        v[1]=State::gainDb(h.r,h.i);v[2]=atan2(h.i,h.r)*(180.0/3.14159265358979323846);
    }
};
Status toBook(const State &s,lab_book::Book &dst,bool (*stop)()){
    if(!dst.acceptsFreshTable())return Status::Occupied;
    Sweep sweep{s,stop};if(!sweep.begin())return Status::Invalid;
    // Only the transient source and its 16-row blocks exist while assembling
    // the transaction. dst is untouched on cancellation or any allocation failure.
    auto *tmp=new(std::nothrow) lab_book::Book{};
    if(!tmp)return Status::Memory;
    Status result=Status::OK;
    double w_cur=s.cache.lo;
    for(unsigned i=0;i<samples;++i){
        if(stop&&stop()){result=Status::Stopped;break;}
        double v[3];sweep.row(i,w_cur,v);
        for(unsigned c=0;c<3;++c){
            if(isnan(v[c]))continue;
            if(!isfinite(v[c])||!lab_model::admissible(v[c])){result=Status::Invalid;break;}
            if(!tmp->set(i,c,v[c])){result=Status::Memory;break;}
        }
        if(result!=Status::OK)break;
        ++tmp->n;
    }
    if(result==Status::OK)dst.takeFreshTable(*tmp,s.mode==Phase?2:1);
    delete tmp;return result;
}
using verified_csv::Result;
static Result emit(verified_csv::Sink &dst,void *context){
    const auto &sweep=*static_cast<const Sweep*>(context);const auto &s=sweep.s;
    const char *header=s.mode==Step?"time_s,step_y":s.mode==Nyquist?"omega_rad_s,real_H,imag_H":"omega_rad_s,gain_dB,phase_deg";
    static const char tail[]=",model_kind,b0,b1,b2,b3,a0,a1,a2,a3\r\n";
    if(!dst.bytes(header,strlen(header))||!dst.bytes(tail,sizeof(tail)-1))return Result::Io;
    char params[231],n[32];char *p=params;
    *p++=',';const char *kind=!s.tuned?"plant":s.closedView()?"closed":"loop";strcpy(p,kind);p+=strlen(kind);
    for(unsigned c=0;c<8;++c){
        const double x=c<4?s.model.b[c]:s.model.a[c-4];
        calc_decimal::format(n,x,17);size_t l=strlen(n);
        if(l>25||p-params+1+l+2>=sizeof params)return Result::Format;
        *p++=',';memcpy(p,n,l);p+=l;
    }
    *p++='\r';*p++='\n';
    double w_cur=s.cache.lo;
    for(unsigned i=0;i<samples;++i){
        if(sweep.stop&&sweep.stop())return Result::Stopped;
        double v[3];sweep.row(i,w_cur,v);char row[82],*q=row;
        for(unsigned c=0;c<(s.mode==Step?2u:3u);++c){
            if(c)*q++=',';
            if(isnan(v[c]))continue;
            if(!isfinite(v[c]))return Result::Format;
            calc_decimal::format(n,v[c],17);size_t l=strlen(n);
            if(l>25)return Result::Format;
            memcpy(q,n,l);q+=l;
        }
        if(!dst.bytes(row,unsigned(q-row))||!dst.bytes(params,unsigned(p-params)))return Result::Io;
    }
    return Result::OK;
}
Status toCsv(const State &s,char (&published)[13],bool (*stop)()){
    Sweep sweep{s,stop};published[0]=0;if(!sweep.begin())return Status::Invalid;
    const char *prefix=s.mode==Step?"STEP":s.mode==Nyquist?"NYQ":"BODE";
    for(unsigned i=1;i<=9;++i){
        char name[13],temp[13];
        snprintf(name,sizeof(name),"/%s%u.CSV",prefix,i);strcpy(temp,name);
        strcpy(strrchr(temp,'.')+1,"TMP");
        switch(verified_csv::publish(name,temp,emit,&sweep)){
        case Result::Exists: continue; case Result::Io:return Status::Io;
        case Result::Stopped:return Status::Stopped; case Result::Format:return Status::Invalid;
        case Result::OK:strcpy(published,name);return Status::OK;
        }
    }
    return Status::SlotsFull;
}
}
