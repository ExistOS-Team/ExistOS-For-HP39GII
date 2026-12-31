#pragma once
// Private to CalcLabArchive.h. A companion per LDT2 slot keeps old firmware
// able to read every raw observation. Committing a selection never edits
// that active slot: prepare and verify the inactive companion, then write
// its exact LDT2 generation. Both halves of the old active slot survive a
// torn save or a different, unknown file at a reserved companion path.
namespace lab_archive {
constexpr char fitMagic[4]={'L','D','F',1};
constexpr size_t fitMaskOffset=13,fitCrcOffset=fitMaskOffset+lab_book::rows/8;
using FitBytes=char[fitCrcOffset+4];
inline const char *fitPath(const CalcStorageId &id){return id.alternate?"/labfit2.dat":"/labfit1.dat";}

inline TagStatus readFitOpen(FIL *file,FitBytes &bytes){
 const FSIZE_t size=f_size(file);
 if(size<sizeof(fitMagic))return TagStatus::Foreign;
 UINT got=0,want=size==sizeof(bytes)?sizeof(bytes):sizeof(fitMagic);
 if(f_read(file,bytes,want,&got)!=FR_OK||got!=want)return TagStatus::IoError;
 if(memcmp(bytes,fitMagic,sizeof(fitMagic)))return TagStatus::Foreign;
 if(size!=sizeof(bytes)||uint8_t(bytes[12])>=lab_model::modelCount||
    get32(bytes+fitCrcOffset)!=calcStorageCrc32(bytes,fitCrcOffset))return TagStatus::Invalid;
 return TagStatus::Match; // validated format ownership, not yet bound to an LDT2
}
inline TagStatus readFit(FIL *file,const CalcStorageId &id,FitBytes &bytes){
 const auto opened=f_open(file,fitPath(id),FA_READ);
 if(opened==FR_NO_FILE)return TagStatus::Missing;
 if(opened!=FR_OK)return TagStatus::IoError;
 const auto status=readFitOpen(file,bytes);
 return f_close(file)==FR_OK?status:TagStatus::IoError;
}
inline bool fitIdentity(const FitBytes &bytes,const CalcStorageId &id){
 return id.checksummed&&get32(bytes+4)==id.generation&&get32(bytes+8)==id.crc;
}
inline bool fitBound(const FitBytes &bytes,const CalcStorageId &id,const lab_book::Book &book){
 return fitIdentity(bytes,id)&&uint8_t(bytes[12])==book.model;
}
inline bool fitRowsValid(const char *mask,unsigned count){
 for(unsigned i=count;i<lab_book::rows;++i)if(uint8_t(mask[i>>3])&(1U<<(i&7)))return false;
 return true;
}
inline void loadFit(FIL *file,const CalcStorageId &id,lab_book::Book &book){
 FitBytes bytes{};
 const auto status=readFit(file,id,bytes);
 if(status==TagStatus::Invalid||status==TagStatus::IoError){
  book.selection=lab_book::Selection::Unavailable;return;
 }
 if(status!=TagStatus::Match||!fitIdentity(bytes,id))return;
 const auto model=uint8_t(bytes[12]);
 const bool recoverOrigin=book.model==unsigned(lab_model::Model::Linear)&&model==unsigned(lab_model::Model::Origin);
 if((model!=book.model&&!recoverOrigin)||!fitRowsValid(bytes+fitMaskOffset,book.n)){
  book.selection=lab_book::Selection::Unavailable;return;
 }
 // LDT2 represents Origin as Linear for old firmware. A complete matching
 // LDF generation can recover that explicit meaning even when the single
 // legacy model record now points to another generation or is missing.
 if(recoverOrigin){book.model=model;book.originTagLost=false;}
 memcpy(book.excluded,bytes+fitMaskOffset,sizeof(book.excluded));
 book.selection=lab_book::Selection::Saved;
}

struct FitPrepare {
 const lab_book::Book &book;
 bool failed=false,protectedPath=false;
 static bool run(void *ctx,FIL *file,const CalcStorageId &id){
  auto &prepare=*static_cast<FitPrepare *>(ctx);
  prepare.failed=true;prepare.protectedPath=false;
  FitBytes want{},found{};
  memcpy(want,fitMagic,sizeof(fitMagic));
  put32(want+4,id.generation);put32(want+8,id.crc);want[12]=char(prepare.book.model);
  memcpy(want+fitMaskOffset,prepare.book.excluded,sizeof(prepare.book.excluded));
  put32(want+fitCrcOffset,calcStorageCrc32(want,fitCrcOffset));

  const char *path=fitPath(id);
  // A new target is created exclusively. An existing one is rechecked
  // on the SAME handle we would write; never reopen in truncating mode.
  const auto opened=f_open(file,path,FA_READ|FA_WRITE);
  if(opened==FR_OK){
   const auto state=readFitOpen(file,found);
   if(state!=TagStatus::Match){
    prepare.protectedPath=state!=TagStatus::IoError;
    (void)f_close(file);return false;
   }
   if(!memcmp(found,want,sizeof(want))){
    prepare.failed=f_close(file)!=FR_OK;return !prepare.failed;
   }
   if(f_lseek(file,0)!=FR_OK){(void)f_close(file);return false;}
  }else if(opened!=FR_NO_FILE||f_open(file,path,FA_CREATE_NEW|FA_WRITE)!=FR_OK)return false;

  UINT written=0;
  const bool ok=f_write(file,want,sizeof(want),&written)==FR_OK&&written==sizeof(want);
  if(ok)(void)f_sync(file);
  if(f_close(file)!=FR_OK||!ok)return false;
  prepare.failed=readFit(file,id,found)!=TagStatus::Match||memcmp(found,want,sizeof(want))!=0;
  return !prepare.failed;
 }
};
} // namespace lab_archive
