#include "CalcLabBook.h"
#include "CalcLabCsv.h"
#include "VerifiedCsv.h"
#include "CalcStorage.h"
#include "SystemFs.h"
#include <new>
#include <stdlib.h>
#include <string.h>
namespace lab_csv {
using lab_book::Book;
static_assert(lab_book::cols==4 && lab_book::rows==256,"CSV contract");
static constexpr unsigned lineCap=134;
static void path(unsigned slot,char (&file)[12],char (&temp)[12]){
    strcpy(file,"/DATA0.CSV");strcpy(temp,"/DATA0.TMP");file[5]=temp[5]=char('0'+(slot+1)%10);
}
static bool number(const char *s,double &v){
    if(!*s){v=NAN;return true;}
    const char *p=s;if(*p=='+'||*p=='-')++p;
    bool digit=false,nonzero=false;
    for(unsigned part=0;part<2;++part){
        if(part){if(*p!='.')break;++p;}
        while(*p>='0'&&*p<='9'){digit=true;nonzero|=*p++!='0';}
    }
    if(!digit)return false;
    if(*p=='e'||*p=='E'){
        ++p;if(*p=='+'||*p=='-')++p;if(*p<'0'||*p>'9')return false;
        while(*p>='0'&&*p<='9')++p;
    }
    if(*p)return false;
    char *end=nullptr;v=strtod(s,&end);
    return end==p&&std::isfinite(v)&&(!nonzero||v!=0);
}
struct Reader {
    Book &b;char line[lineCap];unsigned used=0,lines=0,width=0;uint8_t bad=0;
    Status endLine(){
        line[used]=0;if(used&&line[used-1]=='\r')line[--used]=0;
        char *p=line;
        static constexpr uint8_t utf8Bom[]={0xef,0xbb,0xbf};
        if(!lines&&used>=3&&!memcmp(p,utf8Bom,sizeof utf8Bom))p+=3;
        ++lines;
        double values[4];unsigned n=0;char header=0;
        for(;;){
            if(n>=4){bad=5;return Status::Format;}
            char *comma=strchr(p,',');if(comma)*comma=0;
            while(*p==' '||*p=='\t')++p;
            char *end=p+strlen(p);while(end>p&&(end[-1]==' '||end[-1]=='\t'))*--end=0;
            bad=uint8_t(n+1);
            if(lines==1&&!n&&(strcmp(p,"A")==0||strcmp(p,"X")==0))header=*p;
            if(header){
                if(p[0]!=(header=='X'&&n<2?char('X'+n):char('A'+n)))return Status::Format;
                if(p[1])return Status::Format;
            }else if(!number(p,values[n]))return Status::Format;
            ++n;if(!comma)break;p=comma+1;
        }
        if(!width)width=n;
        else if(n!=width){bad=uint8_t(n<width?n+1:width+1);return Status::Format;}
        used=0;bad=0;if(header)return Status::OK;
        if(b.n>=lab_book::rows)return Status::Full;
        for(unsigned c=0;c<n;++c)
            if(!b.set(b.n,c,values[c]))return Status::Memory;
        ++b.n;return Status::OK;
    }
    Report read(FIL &f,bool (*stop)()){
        char buf[128];size_t total=0;const auto expected=f_size(&f);
        for(;;){
            if(stop&&stop())return {Status::Stopped,0,0};
            UINT n=0;if(f_read(&f,buf,sizeof(buf),&n)!=FR_OK)return {Status::Io,0,0};
            total+=n;
            for(unsigned i=0;i<n;++i){
                const char ch=buf[i];
                if(ch=='\n'){const Status s=endLine();if(s!=Status::OK)return {s,uint16_t(lines),bad};}
                else if(!ch||used+1>=lineCap)return {Status::Format,uint16_t(lines+1),0};
                else line[used++]=ch;
            }
            if(n!=sizeof(buf))break;
        }
        if(total!=expected)return {Status::Io,0,0};
        if(used){const Status s=endLine();if(s!=Status::OK)return {s,uint16_t(lines),bad};}
        return {b.n?Status::OK:Status::Empty,0,0};
    }
};
static Report load(Book &dst,const char *name,bool (*stop)()){
    if(!dst.acceptsFreshTable())return {Status::Protected,0,0};
    FIL f;FRESULT fr=f_open(&f,name,FA_READ);
    if(fr!=FR_OK)return {fr==FR_NO_FILE?Status::NoFile:Status::Io,0,0};
    if(f_size(&f)>lineCap*(lab_book::rows+1U)){f_close(&f);return {Status::Full,0,0};}
    Book *tmp=new(std::nothrow) Book{};
    if(!tmp){f_close(&f);return {Status::Memory,0,0};}
    Reader r{*tmp};Report result=r.read(f,stop);
    if(f_close(&f)!=FR_OK)result={Status::Io,0,0};
    if(result.status==Status::OK)dst.takeFreshTable(*tmp);
    delete tmp;return result;
}
// Re-emit and byte-compare the complete close/reopened temporary. Only a
// fully verified, closed file can acquire the requested public filename.
struct CsvSource {const Book &b;bool (*stop)();};
static verified_csv::Result emit(verified_csv::Sink &sink,void *context){
    using verified_csv::Result;const auto &src=*static_cast<CsvSource*>(context);
    const auto &b=src.b;auto stop=src.stop;
    char row[110],v[32];static_assert(4*25+5<sizeof(row),"4 formatted doubles + separators");
    for(unsigned i=0;i<=b.n;++i){
        if(stop&&stop())return Result::Stopped;
        char *p=row;
        if(!i){memcpy(p,"A,B,C,D",7);p+=7;}
        else for(unsigned c=0;c<4;++c){
            if(c)*p++=',';
            const double x=b.value(i-1,c);
            if(std::isnan(x))continue;
            if(!std::isfinite(x))return Result::Format;
            calc_decimal::format(v,x,17);unsigned n=strlen(v);
            if(n>25)return Result::Format;
            memcpy(p,v,n);p+=n;
        }
        *p++='\r';*p++='\n';
        if(!sink.bytes(row,unsigned(p-row)))return Result::Io;
    }
    return Result::OK;
}
static Report save(const Book &b,const char *name,const char *tmp,bool (*stop)()){
    if(b.dirty||b.editingCell||b.loadBlocked)return {Status::Protected,0,0};
    if(!b.n)return {Status::Empty,0,0};
    CsvSource source{b,stop};using verified_csv::Result;
    auto result=verified_csv::publish(name,tmp,emit,&source);
    const auto status=result==Result::OK?Status::OK:result==Result::Exists?Status::Exists:
        result==Result::Stopped?Status::Stopped:result==Result::Format?Status::Format:Status::Io;
    return {status,0,0};
}
Report exchange(Book &b,unsigned slot,bool writing,bool (*stop)()){
    if(slot>=10||!SystemFSIsMounted())return {Status::Io,0,0};
    char name[12],tmp[12];path(slot,name,tmp);return writing?save(b,name,tmp,stop):load(b,name,stop);
}
}
