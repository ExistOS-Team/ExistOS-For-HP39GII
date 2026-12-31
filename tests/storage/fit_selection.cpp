#include "CalcLabBook.h"
#include "CalcLabArchive.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using std::string;
using Disk=std::map<string,string>;
using lab_book::Book;
using lab_book::Selection;
using lab_archive::SaveStatus;
using Status=CalcLoadStatus;
static Disk disk;
static std::map<FIL*,string> handles;
static string partial,readError,closeError;
static unsigned reads=0,bytes=0,baseReads=0,baseBytes=0,opens=0,baseOpens=0;
static unsigned faultAt=0; static bool shortFault=false;
static size_t budget=SIZE_MAX;
static std::vector<string> writes;
static void loadImage(const Disk &img){
 assert(handles.empty());disk=img;writes.clear();partial.clear();readError.clear();budget=SIZE_MAX;closeError.clear();faultAt=0;shortFault=false;
}
extern "C" bool SystemFSIsMounted(){return true;}
FRESULT f_open(FIL *f,const TCHAR *p,BYTE mode){
 ++opens;if(string(p).find("/labdata")==0)++baseOpens;
 assert(!handles.count(f));
 if(mode&(FA_CREATE_NEW|FA_CREATE_ALWAYS)){
  assert(handles.empty());
  if((mode&FA_CREATE_NEW)&&disk.count(p))return FR_EXIST;
  disk[p].clear();
 }else if(!disk.count(p))return FR_NO_FILE;
 *f={};f->flag=mode;f->obj.objsize=disk.at(p).size();handles.emplace(f,p);return FR_OK;
}
FRESULT f_read(FIL *f,void *target,UINT n,UINT *got){
 assert(f->flag&FA_READ);
 const auto &path=handles.at(f), &v=disk.at(path);
  ++reads;const bool base=path.find("/labdata")==0;if(base)++baseReads;
 *got=0;if(path==readError||(reads==faultAt&&!shortFault))return FR_DISK_ERR;
 *got=std::min<size_t>(n,v.size()-f->fptr);if(reads==faultAt&&shortFault&&*got)--*got;
 bytes+=*got;if(base)baseBytes+=*got;memcpy(target,v.data()+f->fptr,*got);
 f->fptr+=*got;return FR_OK;
}
FRESULT f_write(FIL *f,const void *src,UINT n,UINT *put){
 assert(f->flag&FA_WRITE);
 const auto &path=handles.at(f);
 *put=path==partial?std::min<size_t>(budget,n):n;if(path==partial)budget-=*put;
 auto &v=disk.at(path);v.replace(f->fptr,*put,static_cast<const char*>(src),*put);
 f->fptr+=*put;f->obj.objsize=v.size();if(*put)writes.push_back(path);return FR_OK;
}
FRESULT f_lseek(FIL *f,FSIZE_t offset){assert(handles.count(f)&&offset<=f_size(f));f->fptr=offset;return FR_OK;}
FRESULT f_close(FIL *f){
 bool fail=handles.at(f)==closeError;assert(handles.erase(f)==1);return fail?FR_DISK_ERR:FR_OK;
}
FRESULT f_sync(FIL *f){assert(handles.count(f));return FR_OK;}

static constexpr const char *d1="/labdata1.dat",*d2="/labdata2.dat",*f1="/labfit1.dat",*f2="/labfit2.dat";
static void points(Book &b,unsigned n=4,unsigned outlier=3){
 b.n=n;
 for(unsigned i=0;i<n;++i){
  assert(b.set(i,0,i)&&b.set(i,1,i==outlier?100.:2*i+1.)&&b.set(i,2,i+2));
 }
 b.touch();b.focus(0,0);
}
static void expect(Book &b,unsigned excluded,unsigned n=4){
 assert(lab_archive::load(b)==Status::Loaded&&b.n==n);
 assert(b.excludedCount()==unsigned(excluded<b.n));
 if(excluded<b.n)assert(b.isExcluded(excluded));
}
static void good(Book &b){assert(lab_archive::save(b)==SaveStatus::Confirmed&&handles.empty());}
static uint32_t gen(const char *p){return std::stoul(disk.at(p).substr(7,8),nullptr,16);}
static string snapshot(unsigned generation,const string &body){
 char prefix[18],tail[11];
 snprintf(prefix,sizeof(prefix),"#Calc1 %08x ",generation);
 const string both=string(prefix)+body;uint32_t h=~0U;
 for(unsigned char c:both){
  h^=c;for(unsigned i=0;i<8;++i)h=(h>>1)^((h&1)?0xedb88320U:0);
 }
 snprintf(tail,sizeof(tail),"%08x\n",~h);return string(prefix)+tail+body;
}
static string oldTable(){
 uint8_t raw[21+4*16]={'L','X','Y',1,4};
 assert(lab_archive::storeValue(raw+5,.125,true)&&lab_archive::storeValue(raw+13,-0.,true));
 for(unsigned i=0;i<4;++i){
  assert(lab_archive::storeValue(raw+21+16*i,i));
  assert(lab_archive::storeValue(raw+29+16*i,i==3?100.:2*i+1.));
 }
 return snapshot(3,string(reinterpret_cast<char *>(raw),sizeof raw));
}
static void slope(Book &b,double m,double intercept){
 auto f=b.fit();assert(f.valid&&std::abs(f.coeff[1]-m)<1e-10&&std::abs(f.coeff[0]-intercept)<1e-10);
}


static void meter(){reads=bytes=baseReads=baseBytes=opens=baseOpens=0;writes.clear();faultAt=0;}
static void record(const char *label){
 printf("DATA_CASE %s reads=%u bytes=%u opens=%u base_reads=%u base_bytes=%u base_opens=%u writes=%lu\n",
       label,reads,bytes,opens,baseReads,baseBytes,baseOpens,(unsigned long)writes.size());
}
static void additional(){
 loadImage({});Book full;points(full,256,255);good(full);
 Disk seed=disk;assert(seed.at(d1).size()==25+lab_archive::newMax);
 {
  Book b;expect(b,256,256);
  meter();good(b);assert(disk==seed&&writes.empty()&&baseBytes==seed.at(d1).size());record("full_noop");
  b.focus(0,1);strcpy(b.raw,"321");b.dirty=true;assert(b.commit());
  meter();good(b);assert(disk.at(d1)==seed.at(d1)&&gen(d2)==2&&baseBytes==2*seed.at(d1).size()+25);record("full_change");
 }
 loadImage(seed);
 {
  Book b;expect(b,256,256);assert(b.toggleExclude(255));
  meter();good(b);assert(disk.at(d1)==seed.at(d1)&&gen(d2)==2);record("mask_only");
  auto masked=disk;meter();good(b);assert(masked==disk&&writes.empty()&&baseBytes==seed.at(d1).size()+25);record("mask_noop");
 }
 loadImage(seed);
 {
  Book b;expect(b,256,256);b.selectModel(unsigned(lab_model::Model::Origin));good(b);const auto origin=disk;
  b.selectModel(unsigned(lab_model::Model::Linear));
  meter();good(b);assert(baseBytes==2*seed.at(d1).size()+25);record("origin_linear");Book re;expect(re,256,256);assert(re.model==unsigned(lab_model::Model::Linear));
  assert(!origin.count(d2)&&disk.at(d1)==origin.at(d1)&&gen(d2)==2);
 }
 // A PC can change the selected file after a worksheet is opened. Never
 // reuse a boot-time ID or authorize overwrite of a valid-CRC unknown format.
 for(unsigned kind=0;kind<6;++kind){
  loadImage(seed);Book b;expect(b,256,256);string body=seed.at(d1).substr(25);
  if(kind==0)body[0]='X';else if(kind==1)body[6]=4;
  else if(kind==2)body[9]=1;else if(kind==3)body.resize(body.size()-1);
  else {unsigned at=lab_archive::newOverhead;body[at+7]=char(kind==4?0x7f:0xff);
        body[at+6]=char(kind==4?0xf0:0xf8);for(unsigned j=0;j<6;++j)body[at+j]=0;}
  disk[d2]=snapshot(5,body);const auto before=disk;meter();
  assert(lab_archive::save(b)==SaveStatus::Protected&&writes.empty()&&disk==before);
 }
 {
  loadImage(seed);Book b;expect(b,256,256);
  disk[d2]=snapshot(2,seed.at(d1).substr(25));const auto before=disk;
  readError=d1;meter();assert(lab_archive::save(b)==SaveStatus::Protected&&writes.empty()&&disk==before);
  readError.clear();closeError=d2;meter();assert(lab_archive::save(b)==SaveStatus::Protected&&writes.empty()&&disk==before);
 }
 // Every read step on both no-op and modified cases may return I/O error
 // or short read. A failure before the first write leaves both slots; a
 // failure after write leaves the prior complete slot and retryable data.
 for(bool change:{false,true}){
  loadImage(seed);unsigned n=0;
  { Book b;expect(b,256,256);if(change){b.focus(0,1);strcpy(b.raw,"321");b.dirty=true;assert(b.commit());}
    meter();good(b);n=reads;}
  for(bool shortRead:{false,true})for(unsigned f=1;f<=n;++f){
   loadImage(seed);Book b;expect(b,256,256);if(change){b.focus(0,1);strcpy(b.raw,"321");b.dirty=true;assert(b.commit());}
   meter();faultAt=f;shortFault=shortRead;
   const auto result=lab_archive::save(b);
   assert(handles.empty()&&disk.at(d1)==seed.at(d1));
   if(result==SaveStatus::Confirmed){
    // The optional model-tag file absence entails no f_read; a fired
    // verification read cannot be called successful for the base snapshot.
    fprintf(stderr,"unexpected confirmation fault %u/%u change=%d short=%d\n",f,n,change,shortRead);assert(false);
   }
   if(!writes.size())assert(disk==seed);
   faultAt=0;good(b);Book recovered;expect(recovered,256,256);
   assert(recovered.value(0,1)==(change?321.:1.));
  }
  printf("DATA_FAULTS change=%d reads=%u faults=%u\n",change,n,2*n);
 }
}
int main(){
 loadImage({});
 Book b;points(b);good(b);assert(gen(d1)==1&&!disk.count(f1)&&!disk.count(f2));
 const auto legacy=disk;
 {
  Book c;expect(c,4);assert(c.selection==Selection::Legacy);slope(c,29.9,-17.6);
  assert(c.toggleExclude(3)&&c.selectionDirty&&c.changed);slope(c,2.,1.);
  good(c);assert(gen(d2)==2&&disk.at(d1)==legacy.at(d1)&&disk.at(f2).size()==49&&!disk.count(f1));
  assert(disk.at(d1).substr(25)==disk.at(d2).substr(25));
  auto before=disk;writes.clear();good(c);assert(disk==before&&writes.empty());
 }
 const auto saved=disk;
 {
  const auto old=oldTable();loadImage({{"/labxy1.dat",old}});
  Book c;expect(c,4);assert(c.selection==Selection::Legacy&&c.ub[0]==.125&&std::signbit(c.ub[1]));
  assert(c.toggleExclude(3));good(c);Book migrated;expect(migrated,3);
  assert(disk.at("/labxy1.dat")==old&&migrated.xcol==0&&migrated.ycol==1);
  loadImage(saved);
 }
 {
  Book c;expect(c,3);slope(c,2.,1.);assert(c.selection==Selection::Saved&&c.value(3,1)==100.);
  c.focus(0,2);c.setAxisFromColumn(true);c.selectModel(unsigned(lab_model::Model::Quadratic));good(c);
  Book newAxes;expect(newAxes,3);
  assert(newAxes.xcol==2&&newAxes.ycol==1&&newAxes.model==unsigned(lab_model::Model::Quadratic));
  newAxes.selectModel(unsigned(lab_model::Model::Origin));good(newAxes);
  Book origin;expect(origin,3);assert(origin.model==unsigned(lab_model::Model::Origin));
  const auto originFirst=disk;
  // Simulate a second Origin save overwriting the single legacy tag and
  // then a torn newest base: the older LDF matches and owns its semantics.
  origin.focus(0,1);strcpy(origin.raw,"2");origin.dirty=true;assert(origin.commit());good(origin);
  disk[gen(d1)>gen(d2)?d1:d2].back()^=1;
  Book originRecovery;expect(originRecovery,3);assert(originRecovery.model==unsigned(lab_model::Model::Origin));
  loadImage(originFirst);
  expect(origin,3);
  origin.selectModel(unsigned(lab_model::Model::Linear));good(origin);
  Book linear;expect(linear,3);assert(linear.model==unsigned(lab_model::Model::Linear));
  linear.focus(0,1);assert(linear.sortColumn(false)&&linear.isExcluded(0));good(linear);
  Book sorted;expect(sorted,0);assert(sorted.value(0,1)==100.);
  sorted.focus(0,1);strcpy(sorted.raw,"99");sorted.dirty=true;assert(sorted.commit());good(sorted);
  Book edited;expect(edited,0);assert(edited.value(0,1)==99.);
  assert(edited.restoreAllPoints());good(edited);
  Book included;expect(included,4);assert(included.selection==Selection::Saved&&included.value(0,1)==99.);
 }
 {
  loadImage(saved);Book c;expect(c,3);assert(c.restoreAllPoints());
  partial=f1;budget=24;assert(lab_archive::save(c)==SaveStatus::FitUnconfirmed&&c.selectionDirty);
  assert(disk.at(d1)==saved.at(d1)&&disk.at(d2)==saved.at(d2)&&disk.at(f2)==saved.at(f2));
  Book old;expect(old,3);
 }
 {
  loadImage(saved);Book c;expect(c,3);assert(c.restoreAllPoints());
  partial=d1;budget=110;assert(lab_archive::save(c)==SaveStatus::Unconfirmed&&c.selectionDirty);
  assert(disk.at(d2)==saved.at(d2)&&disk.at(f2)==saved.at(f2)&&disk.at(f1).size()==49);
  Book old;expect(old,3);
  partial.clear();good(c);Book retry;expect(retry,4);assert(retry.selection==Selection::Saved);
 }
 {
  loadImage(saved);disk[f1]="An unrelated user file";const auto foreign=disk;
  Book c;expect(c,3);assert(c.restoreAllPoints());
  assert(lab_archive::save(c)==SaveStatus::FitConflict&&c.selectionDirty&&disk==foreign);
 }
 {
  loadImage(saved);Book c;expect(c,3);
  disk.erase(f2);assert(lab_archive::save(c)==SaveStatus::FitUnconfirmed&&c.selectionDirty);
  good(c);Book retry;expect(retry,3);
 }
 {
  loadImage(saved);disk[f2][15]^=1;
  Book c;expect(c,4);assert(c.selection==Selection::Unavailable&&!c.currentFit()&&!c.compareModels(nullptr));
  assert(lab_archive::save(c)==SaveStatus::FitUnavailable&&writes.empty());
  assert(c.restoreAllPoints());good(c);Book r;expect(r,4);slope(r,29.9,-17.6);
 }
 {
  loadImage(saved);disk[d2].back()^=1;
  Book fallback;expect(fallback,4);assert(fallback.selection==Selection::Legacy);slope(fallback,29.9,-17.6);
 }
 {
  loadImage(saved);
  Book b;expect(b,3);b.focus(1,0);strcpy(b.raw,"9e");b.dirty=b.editingCell=true;
  assert(b.restoreAllPoints());
  assert(lab_archive::save(b)==SaveStatus::Protected);
  assert(lab_archive::save(b,true)==SaveStatus::Confirmed&&b.dirty&&!strcmp(b.raw,"9e"));
  Book data;expect(data,4);assert(data.value(1,0)==1.);
 }
 {
  loadImage({});Book full;points(full,256,255);assert(full.toggleExclude(255));good(full);
  Book r;expect(r,255,256);assert(r.value(255,1)==100.&&r.value(254,1)==509.);
  r.focus(255,0);r.erase();good(r);Book shorter;expect(shorter,255,255);
 }
 additional();
 puts("PASS LDT2+LDF1: legacy payload unchanged, model/axes/sort/edit/reset, no-op, torn companion/base, protected foreign names, bad CRC, fallback, unfinished cell, true row 256");
}
