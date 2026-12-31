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
    // Ordinary integer instrument/worksheet fields need no general strtod.
    // Nine digits fit int32 exactly and convert to binary64 without rounding.
    // An exponent, decimal point, long field or invalid suffix uses the same
    // strict legacy parser; preserve the sign bit even for the literal "-0".
    unsigned u=0;const char *q=p;
    while (*q>='0' && *q<='9' && q-p<9) u=u*10+unsigned(*q++-'0');
    if(q!=p && !*q){v=*s=='-'?-double(u):double(u);return true;}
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
// Files preview accepts conventional one-record-per-line CSV/TSV. Reject
// excess fields, embedded line breaks, malformed quotes, controls and long
// headers rather than silently interpreting arbitrary mixed tables as data.
char delimiter(const char *path){
    if(!path)return 0;const char *e=strrchr(path,'.');
    if(!e||strlen(e)!=4)return 0;
    auto lower=[](char c){return c>='A'&&c<='Z'?char(c+32):c;};
    if(lower(e[1])=='c'&&lower(e[2])=='s'&&lower(e[3])=='v')return ',';
    if(lower(e[1])=='t'&&lower(e[2])=='s'&&lower(e[3])=='v')return '\t';
    return 0;
}
namespace {
constexpr unsigned namedLineCap=4*(2*labelBytes+3)+5;
static bool validLabel(const char *p){
    while(*p){
        const unsigned c=(uint8_t)*p++;
        if(c<32||c==127)return false;
        if(c<128)continue;
        unsigned n,v,min;
        if(c>=0xc2&&c<=0xdf){n=1;v=c&31;min=0x80;}
        else if(c>=0xe0&&c<=0xef){n=2;v=c&15;min=0x800;}
        else if(c>=0xf0&&c<=0xf4){n=3;v=c&7;min=0x10000;}
        else return false;
        while(n--){unsigned d=(uint8_t)*p;if((d&0xc0)!=0x80)return false;++p;v=(v<<6)|(d&63);}
        if(v<min||v>0x10ffff||(v>=0xd800&&v<=0xdfff)||(v>=0x80&&v<=0x9f))return false;
    }
    return true;
}
// A malformed numeric first row is NOT silently treated as a header. A
// user can explicitly select row 1 as a header and verify it on screen.
static bool looksNumeric(const char *p){
    if(!*p)return false;
    if((*p>='0'&&*p<='9')||*p=='.'||*p=='+'||*p=='-')return true;
    char tiny[9]{};unsigned i=0;
    for(;p[i]&&i<sizeof(tiny)-1;++i){char c=p[i];tiny[i]=c>='A'&&c<='Z'?char(c+32):c;}
    return !p[i]&&(!strcmp(tiny,"nan")||!strcmp(tiny,"inf")||!strcmp(tiny,"infinity"));
}
static void record(Extrema &e,double v,unsigned line){
    if(!std::isfinite(v))return;
    if(!e.used||v<e.low){e.low=v;e.firstLow=uint16_t(line);}
    if(!e.used||v>e.high){e.high=v;e.firstHigh=uint16_t(line);}
    ++e.used;
}
struct NamedReader {
    // Exactly one sink: stage editable cells OR collect source extrema.
    Book *b;Range *summary;Preview &info;Header choice;char sep;
    char line[namedLineCap],fields[4][labelBytes+1];
    unsigned used=0,lines=0;uint8_t bad=0;bool any=false;
    // Split and unescape bounded fields; spaces outside quotes are syntax,
    // spaces inside a quoted header are preserved. Numeric whitespace follows
    // the legacy reader. Only TSV TAB separates columns (not trimming).
    bool split(char *p,unsigned &n){
        n=0;
        for(;;){
            bad=uint8_t(n+1);if(n>=4)return false;
            auto space=[this](char ch){return ch==' '||(ch=='\t'&&sep!='\t');};
            while(space(*p))++p;
            char *out=fields[n];unsigned len=0;
            if(*p=='"'){
                ++p;bool closed=false;
                while(*p){char ch=*p++;
                    if(ch=='"'){if(*p!='"'){closed=true;break;}++p;}
                    if(len>=labelBytes)return false;out[len++]=ch;
                }
                if(!closed)return false;while(space(*p))++p;
                if(*p&&*p!=sep)return false;
            }else{
                while(*p&&*p!=sep){if(*p=='"'||len>=labelBytes)return false;out[len++]=*p++;}
                while(len&&space(out[len-1]))--len;
            }
            out[len]=0;if(!validLabel(out))return false;
            ++n;if(!*p)break;++p;
        }
        return true;
    }
    Status endLine(){
        line[used]=0;if(used&&line[used-1]=='\r')line[--used]=0;
        char *p=line;if(!lines&&used>=3&&!memcmp(p,"\xef\xbb\xbf",3))p+=3;
        ++lines;unsigned n=0;
        if(!split(p,n))return bad>4?Status::Full:Status::Format;
        if(lines==1){
            info.width=uint8_t(n);
            bool label=false,numeric=false;
            for(unsigned c=0;c<n;++c)if(*fields[c]){double v;
                const bool asNumber=number(fields[c],v)||looksNumeric(fields[c]);
                numeric|=asNumber;label|=!asNumber;}
            info.header=choice==Header::First||(choice==Header::Automatic&&label&&!numeric);
            if(info.header){for(unsigned c=0;c<n;++c)strcpy(info.label[c],fields[c]);used=bad=0;return Status::OK;}
        }else if(n!=info.width){bad=uint8_t(n<info.width?n+1:info.width+1);return Status::Format;}
        const unsigned row=b?b->n:summary->rows;
        if(row>=(b?lab_book::rows:rangeRows))return Status::Full;
        for(unsigned c=0;c<n;++c){
            bad=uint8_t(c+1);double v;
            // Decimal and scientific notation only. Embedded/excess whitespace
            // inside a quoted number is rejected rather than normalized.
            if(!number(fields[c],v))return Status::Format;
            if(std::isfinite(v))any=true;else ++info.missing;
            if(b){if(!b->set(row,c,v))return Status::Memory;}
            else record(summary->field[c],v,lines);
        }
        if(b)++b->n;else ++summary->rows;
        used=bad=0;return Status::OK;
    }
    Report read(FIL &f,bool (*stop)()){
        char buf[128];size_t total=0;const auto expected=f_size(&f);
        for(;;){
            if(stop&&stop())return {Status::Stopped,0,0};
            UINT n=0;if(f_read(&f,buf,sizeof(buf),&n)!=FR_OK)return {Status::Io,0,0};
            total+=n;
            for(unsigned i=0;i<n;++i){const char ch=buf[i];
                if(ch=='\n'){const auto s=endLine();if(s!=Status::OK)return {s,uint16_t(lines),bad};}
                else if(!ch||used+1>=namedLineCap)return {Status::Format,uint16_t(lines+1),0};
                else line[used++]=ch;
            }
            if(n!=sizeof(buf))break;
        }
        if(total!=expected)return {Status::Io,0,0};
        if(used){const auto s=endLine();if(s!=Status::OK)return {s,uint16_t(lines),bad};}
        return {(b?b->n&&any:summary->rows!=0)?Status::OK:Status::Empty,0,0};
    }
};
}
static Report readNamed(Book *stage,Range *summary,const char *name,Header choice,Preview &info,bool (*stop)()){
    info=Preview{};const char sep=delimiter(name);
    if(!sep)return {Status::Format,0,0};
    if(!SystemFSIsMounted())return {Status::Io,0,0};
    auto *reader=new(std::nothrow) NamedReader{stage,summary,info,choice,sep};
    if(!reader)return {Status::Memory,0,0};
    FIL f;const FRESULT fr=f_open(&f,name,FA_READ);
    Report r{fr==FR_NO_FILE?Status::NoFile:Status::Io,0,0};
    if(fr==FR_OK){
        const unsigned limit=stage?lab_book::rows:rangeRows;
        r=f_size(&f)>namedLineCap*(limit+1U)?Report{Status::Full,0,0}:reader->read(f,stop);
        if(f_close(&f)!=FR_OK)r={Status::Io,0,0};
    }
    delete reader;return r;
}
Report preview(Book &stage,const char *name,Header choice,Preview &info,bool (*stop)()){
    stage.clear();const auto r=readNamed(&stage,nullptr,name,choice,info,stop);
    if(r.status!=Status::OK)stage.clear();return r;
}
Report scanRange(const char *name,Header choice,Preview &info,Range &range,bool (*stop)()){
    range=Range{};const auto r=readNamed(nullptr,&range,name,choice,info,stop);
    if(r.status!=Status::OK)range=Range{};return r;
}
void stagedRange(const Book &b,const Preview &info,Range &range){
    range=Range{};range.rows=b.n;
    for(unsigned c=0;c<info.width;++c)for(unsigned i=0;i<b.n;++i)
        record(range.field[c],b.value(i,c),i+1+unsigned(info.header));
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
