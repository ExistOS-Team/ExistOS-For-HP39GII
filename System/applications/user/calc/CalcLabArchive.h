#pragma once
#include "CalcStorage.h"
#include "SystemFs.h"
#include <cmath>
#include <cfloat>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// Include after CalcLabBook.h. The only caller is Calc's idle UI.
// FatFs FF_FS_REENTRANT=1 supplies the normal volume mutex. These two
// filenames have one writer; no CAS worker, shared variable or history.
namespace lab_archive {
constexpr CalcStoragePaths paths{"/labxy1.dat","/labxy2.dat",nullptr};
constexpr uint8_t magic[4]={'L','X','Y',1};
constexpr size_t overhead=21;
constexpr size_t max_payload=overhead+24*16;
constexpr uint64_t absent=UINT64_C(0x7ff8000000000000);
constexpr uint64_t exp_bits=UINT64_C(0x7ff0000000000000);
static_assert(sizeof(double)==8 && DBL_MANT_DIG==53 && DBL_MAX_EXP==1024,
              "LXY1 needs IEEE754 binary64");

// Versioned payload: LXY, version, count, uB(X), uB(Y), then row-major
// pairs, little-endian IEEE754. Explicit canonical missing value distinct
// from 0 (including negative zero). No native-struct or padding on disk.
inline bool value(const uint8_t *in,double &out,bool uncertainty=false) {
    uint64_t bits=0;
    for(unsigned i=0;i<8;++i)bits|=uint64_t(in[i])<<(i*8);
    if((bits&exp_bits)==exp_bits && bits!=absent)return false;
    memcpy(&out,&bits,8);
    return !uncertainty || std::isnan(out) || (out>=0 && out<=1e150 && (!out || out>=1e-150));
}
inline bool storeValue(uint8_t *out,double in,bool uncertainty=false) {
    if(!std::isnan(in)&&(!std::isfinite(in)||(uncertainty&&(in<0||in>1e150||(in&&in<1e-150)))))return false;
    uint64_t bits;
    if(std::isnan(in))bits=absent;
    else memcpy(&bits,&in,8);
    for(unsigned i=0;i<8;++i)out[i]=uint8_t(bits>>(8*i));
    return true;
}
// Never write the version-one files: read only when the new generation
// does not exist. Validate every cell before publishing a replacement.
constexpr CalcStoragePaths newPaths{"/labdata1.dat","/labdata2.dat",nullptr};
constexpr uint8_t newMagic[4]={'L','D','T',2};
constexpr size_t newOverhead=4+2+4+8*lab_book::cols;
constexpr size_t newMax=newOverhead+lab_book::rows*lab_book::cols*8;
// Old readers continue to see a perfectly ordinary Linear LDT2. Origin
// is an optional distinct 16-byte versioned record, bound to the selected
// verified #Calc1 generation and its CRC, not hidden in reserved bytes or
// observations. The record has its own CRC and is never a data prerequisite.
constexpr char tagPath[]="/labmodel.dat";
constexpr size_t tagBytes=16;
constexpr char tagMagic[4]={'L','D','M',1};
enum class TagStatus:uint8_t { Missing, Foreign, Invalid, IoError, Mismatch, Match };
inline uint32_t get32(const char *p){
 uint32_t x=0;for(unsigned i=0;i<4;++i)x|=uint32_t(uint8_t(p[i]))<<(8*i);return x;
}
inline void put32(char *p,uint32_t x){
 for(unsigned i=0;i<4;++i)p[i]=char(uint8_t(x>>(8*i)));
}
// The path is not proof of ownership: only a complete LDM1 record with
// correct CRC may be updated. Never destroy a foreign, short, corrupt or
// inaccessible file. A user can rename a conflicting file and retry.
inline TagStatus readTagOpen(FIL *file,const CalcStorageId &id){
 const FSIZE_t size=f_size(file);
 if(size<sizeof(tagMagic))return TagStatus::Foreign;
 char bytes[tagBytes];UINT got=0;
 const UINT want=size==tagBytes?tagBytes:sizeof(tagMagic);
 if(f_read(file,bytes,want,&got)!=FR_OK||got!=want)return TagStatus::IoError;
 if(memcmp(bytes,tagMagic,4))return TagStatus::Foreign;
 if(size!=tagBytes||get32(bytes+12)!=calcStorageCrc32(bytes,12))return TagStatus::Invalid;
 return id.checksummed&&get32(bytes+4)==id.generation&&get32(bytes+8)==id.crc?
      TagStatus::Match:TagStatus::Mismatch;
}
inline TagStatus readTag(FIL *file,const CalcStorageId &id){
 const FRESULT opened=f_open(file,tagPath,FA_READ);
 if(opened==FR_NO_FILE)return TagStatus::Missing;
 if(opened!=FR_OK)return TagStatus::IoError;
 const auto status=readTagOpen(file,id);
 return f_close(file)==FR_OK?status:TagStatus::IoError;
}
inline bool writeTag(FIL *file,const CalcStorageId &id,TagStatus prior){
 if(!id.checksummed)return false;
 if(prior==TagStatus::Missing){
  // A same-name file created since discovery must not be truncated.
  if(f_open(file,tagPath,FA_CREATE_NEW|FA_WRITE)!=FR_OK)return false;
 }else if(prior==TagStatus::Mismatch){
  // Revalidate ownership on the SAME non-truncating open handle prior to
  // seeking to the beginning and updating the fixed-length record.
  if(f_open(file,tagPath,FA_READ|FA_WRITE)!=FR_OK)return false;
  const auto status=readTagOpen(file,id);
  if(status==TagStatus::Match)return f_close(file)==FR_OK;
  if(status!=TagStatus::Mismatch||f_lseek(file,0)!=FR_OK){f_close(file);return false;}
 }else return false;
 char bytes[tagBytes];memcpy(bytes,tagMagic,4);put32(bytes+4,id.generation);put32(bytes+8,id.crc);
 put32(bytes+12,calcStorageCrc32(bytes,12));
 UINT written=0;const bool ok=f_write(file,bytes,tagBytes,&written)==FR_OK&&written==tagBytes;
 if(ok)(void)f_sync(file);
 if(f_close(file)!=FR_OK||!ok)return false;
 return readTag(file,id)==TagStatus::Match;
}
} // namespace lab_archive
#include "CalcLabArchiveReader.h"
namespace lab_archive {
inline CalcLoadStatus read(lab_book::Book *book){
 if(!SystemFSIsMounted())return CalcLoadStatus::Failed;
 CalcStorageId id{};
 auto status=readOne(newPaths,newMax,book,book?&id:nullptr);
 const bool older=status==CalcLoadStatus::Missing;
 if(older)status=readOne(paths,max_payload,book,book?&id:nullptr);
 if(book){book->storedId=status==CalcLoadStatus::Loaded&&id.checksummed;
  book->storedGeneration=id.generation;book->storedCrc=id.crc;}
 if(!older&&status==CalcLoadStatus::Loaded&&book&&book->model==unsigned(lab_model::Model::Linear)){
  FIL file{};const auto tag=readTag(&file,id);
  if(tag==TagStatus::Match)book->model=unsigned(lab_model::Model::Origin);
  else book->originTagLost=tag==TagStatus::Invalid||tag==TagStatus::IoError;
 }
 return status;
}
inline CalcLoadStatus load(lab_book::Book &book){return read(&book);}
// A write can be reported successful by FatFs but not survive as the
// intended contents. Confirm the selected generation through the normal
// CRC-checked reader, in small chunks, before clearing the UI's dirty state.
// On read error, the new generation may or may not be complete on media;
// do not destroy it or the prior verified slot to guess at the outcome.
enum class SaveStatus:uint8_t { Protected, Unconfirmed, Confirmed, ModelUnconfirmed, ModelConflict };
struct Check {
 const uint8_t *expect;size_t size,offset=0;bool same=true;
 static void consume(void *ctx,const char *chunk,size_t n) {
  auto &q=*static_cast<Check*>(ctx);
  if(!chunk){q.offset=0;q.same=true;return;}
  if(q.offset>q.size||n>q.size-q.offset){q.same=false;return;}
  if(memcmp(q.expect+q.offset,chunk,n))q.same=false;
  q.offset+=n;
 }
};
inline bool confirmData(FIL *file,const uint8_t *data,size_t size,CalcStorageId &id){
 char scratch[256];Check check{data,size};
 const CalcStorageReader reader{scratch,sizeof(scratch),&check,Check::consume};
 const auto verified=calcStorageStreamId(file,newPaths,newMax,reader,id);
 return verified==CalcLoadStatus::Loaded&&id.checksummed&&check.same&&check.offset==size;
}
inline SaveStatus save(const lab_book::Book &book,bool committedCellsOnly=false){
 if(book.n>lab_book::rows||book.model>=lab_model::modelCount||(book.dirty&&!committedCellsOnly)||!SystemFSIsMounted()||readOne(newPaths,newMax,nullptr)==CalcLoadStatus::Failed)return SaveStatus::Protected;
 const size_t size=newOverhead+book.n*lab_book::cols*8;
 auto *data=static_cast<uint8_t *>(malloc(size));if(!data)return SaveStatus::Protected;
 const bool origin=book.model==unsigned(lab_model::Model::Origin);
 memcpy(data,newMagic,4);data[4]=uint8_t(book.n);data[5]=uint8_t(book.n>>8);data[6]=book.xcol;data[7]=book.ycol;
 data[8]=origin?uint8_t(lab_model::Model::Linear):book.model;data[9]=0;
 bool ok=true;
 for(unsigned c=0;c<4&&ok;++c)ok=storeValue(data+10+8*c,book.ub[c],true);
 for(unsigned i=0;i<book.n&&ok;++i)for(unsigned c=0;c<4&&ok;++c)ok=storeValue(data+newOverhead+8*(i*4+c),book.value(i,c));
 if(!ok){free(data);return SaveStatus::Protected;}
 FIL file{};
 if(!calcStorageSave(&file,newPaths,reinterpret_cast<const char *>(data),size,newMax)){
  free(data);return SaveStatus::Unconfirmed;
 }
 CalcStorageId id{};
 if(!confirmData(&file,data,size,id)){free(data);return SaveStatus::Unconfirmed;}
 SaveStatus result=SaveStatus::Confirmed;
 if(origin||book.model==unsigned(lab_model::Model::Linear)){
  const auto tag=readTag(&file,id);
  if(tag==TagStatus::IoError)result=SaveStatus::ModelUnconfirmed;
  else if(origin){
   // A matching record already establishes the intended choice. Otherwise
   // write the small tag only after validating the compatible primary data.
   if(tag==TagStatus::Foreign||tag==TagStatus::Invalid)result=SaveStatus::ModelConflict;
   else if(tag!=TagStatus::Match&&!writeTag(&file,id,tag))result=SaveStatus::ModelUnconfirmed;
  }else if(tag==TagStatus::Match){
   // Origin -> Linear may be byte-identical in the legacy primary record,
   // hence ordinary save deduplication would reattach the old Origin tag.
   // Force a *new* legal base generation (no metadata/tombstone write).
   // The previous verified base generation is retained by the storage layer.
   CalcStorageId next{};
   if(!calcStorageSaveNext(&file,newPaths,reinterpret_cast<const char *>(data),size,newMax)||
       !confirmData(&file,data,size,next)||next.generation!=id.generation+1u)
    result=SaveStatus::ModelUnconfirmed;
   else id=next;
  }
 }
 if(result==SaveStatus::Confirmed){book.storedId=id.checksummed;book.storedGeneration=id.generation;book.storedCrc=id.crc;}
 free(data);return result;
}
}
