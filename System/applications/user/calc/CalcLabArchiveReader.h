#pragma once
// Private to CalcLabArchive.h: needs the shared LXY/LDT2 format and ownership rules.
namespace lab_archive {
// Stage directly into the eventual worksheet blocks while the existing
// generation/CRC reader verifies bounded chunks. No giant payload copy.
// A switch to the alternate candidate resets *all* provisional state.
// Nothing touches the caller's table until format, length and CRC all pass.
struct TableInput {
 using Page=double (*)[lab_book::cols];
 lab_book::Book *dest;Page pages[lab_book::blocks]{};
 CalcStorageReader *reader=nullptr;char*bounce=nullptr;unsigned bounceSize=0;bool direct=false;
 uint8_t header[newOverhead]{},tail[8],at=0,need=4,partial=0,shift=2,xc=0,yc=1,model=0;
 uint16_t n=0,cells=0;bool broken=false,ready=false;double ub[4]{};
 explicit TableInput(lab_book::Book*d):dest(d){}
 void clearPages(){for(auto &p:pages){free(p);p=nullptr;}}
 ~TableInput(){clearPages();}
 bool reserve(unsigned id,bool initialize){
  auto &p=pages[id];if(p)return true;
  p=static_cast<Page>(malloc(lab_book::blockRows*lab_book::cols*sizeof(double)));if(!p)return false;
  if(initialize)for(unsigned i=0;i<lab_book::blockRows;++i)for(unsigned c=0;c<lab_book::cols;++c)p[i][c]=NAN;
  return true;
 }
 void reset(){clearPages();direct=false;at=0;need=4;partial=0;shift=2;xc=0;yc=1;model=0;n=cells=0;broken=ready=false;}
 bool head(){
  if(need==4){if(!memcmp(header,magic,4)){need=overhead;shift=1;return true;}
   if(memcmp(header,newMagic,4))return false;need=newOverhead;return true;}
  const bool legacy=shift==1;n=legacy?header[4]:(unsigned(header[5])<<8)|header[4];
  if(n>(legacy?24:lab_book::rows))return false;
  if(!legacy){xc=header[6];yc=header[7];model=header[8];
   if(xc>=4||yc>=4||xc==yc||model>=lab_model::modelCount||header[9])return false;}
  for(unsigned c=0;c<4;++c){ub[c]=NAN;if(c<(1u<<shift)&&!value(header+(legacy?5:10)+8*c,ub[c],true))return false;}
  ready=true;return true;
 }
 bool sample(const uint8_t*in){
  if(cells>=(unsigned(n)<<shift))return false;
  if(!dest){
   // The wire format is little endian even on a big endian reader.
   // Only exponent-all-ones needs further validation (canonical quiet NaN).
   if((in[7]&0x7f)==0x7f&&(in[6]&0xf0)==0xf0&&
      (in[7]!=0x7f||in[6]!=0xf8||in[0]||in[1]||in[2]||in[3]||in[4]||in[5]))return false;
   ++cells;return true;
  }
  double v;if(!value(in,v))return false;
  {
   const unsigned row=cells>>shift,c=cells&((1u<<shift)-1);
   if(!c&&!(row%lab_book::blockRows)&&!reserve(row/lab_book::blockRows,shift==1||n-row<lab_book::blockRows))return false;
   pages[row/lab_book::blockRows][row%lab_book::blockRows][c]=v;
  }
  ++cells;return true;
 }
 void next(){
  if(!reader)return;
  direct=false;reader->chunk=bounce;reader->capacity=bounceSize;
  if(broken)return;
  if(!ready){reader->chunk=(char*)header+at;reader->capacity=need-at;return;}
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  // Only LDT2 already has exactly the final native 16x4 layout. LXY and
  // foreign endpoints use the ordinary chunked scalar path. The FAT CRC
  // consumes the bytes before this callback validates the representations.
  const unsigned total=unsigned(n)*lab_book::cols,block=lab_book::blockRows*lab_book::cols;
  if(dest&&shift==2&&cells<total){
   const unsigned id=cells/block,remain=(total-cells)<block?(total-cells):block;
   if(!reserve(id,remain<block)){broken=true;return;}
   direct=true;reader->chunk=reinterpret_cast<char*>(pages[id]);reader->capacity=remain*8;}
#endif
 }
 bool acceptDirect(const uint8_t*p,size_t nbytes) {
  if(nbytes!=reader->capacity)return false;
  // Check canonical NaN vs infinities/other NaNs without executing FP on
  // unverified data; no decode, row store, or byte copy on this path.
  for(unsigned i=0;i<nbytes;i+=8){uint32_t hi,lo;memcpy(&hi,p+i+4,4);
   if((hi&0x7ff00000u)==0x7ff00000u){memcpy(&lo,p+i,4);if(hi!=0x7ff80000u||lo)return false;}}
  cells+=nbytes/8;return true;
 }
 static void consume(void*ctx,const char*src,size_t len){
  auto&s=*static_cast<TableInput*>(ctx);
  if(!src){s.reset();s.next();return;}if(s.broken)return;
  struct Advance{TableInput&s;~Advance(){s.next();}} advance{s};
  if(s.direct){s.broken=!s.acceptDirect(reinterpret_cast<const uint8_t*>(src),len);return;}
  const uint8_t*p=reinterpret_cast<const uint8_t*>(src);
  while(len&&!s.ready){
   const size_t missing=s.need-s.at,t=len<missing?len:missing;if(p!=s.header+s.at)memcpy(s.header+s.at,p,t);p+=t;len-=t;s.at+=t;
   if(s.at==s.need&&!s.head()){s.broken=true;return;}
  }
  while(len){
   if(!s.partial&&len>=8){if(!s.sample(p)){s.broken=true;return;}p+=8;len-=8;continue;}
   const size_t missing=8-s.partial,t=len<missing?len:missing;memcpy(s.tail+s.partial,p,t);p+=t;len-=t;s.partial+=t;
   if(s.partial==8){s.partial=0;if(!s.sample(s.tail)){s.broken=true;return;}}
  }
 }
 bool publish(){
  if(broken||!ready||partial||cells!=(unsigned(n)<<shift))return false;
  if(dest){
   dest->clear();for(unsigned i=0;i<lab_book::blocks;++i){dest->block[i]=pages[i];pages[i]=nullptr;}
   dest->n=n;dest->xcol=xc;dest->ycol=yc;dest->model=model;for(unsigned c=0;c<4;++c)dest->ub[c]=ub[c];
   dest->focus(0,0);++dest->revision;
  }
  return true;
 }
};
inline bool decode(const uint8_t*data,size_t size,lab_book::Book*book){
 if(!data)return false;TableInput in(book);TableInput::consume(&in,reinterpret_cast<const char*>(data),size);return in.publish();
}
inline CalcLoadStatus readOne(const CalcStoragePaths&p,size_t capacity,lab_book::Book*book,CalcStorageId*id=nullptr){
 FIL file{};char scratch[128];TableInput in(book);
 CalcStorageReader reader{scratch,sizeof(scratch),&in,TableInput::consume};
 in.reader=&reader;in.bounce=scratch;in.bounceSize=sizeof(scratch);
 const auto status=id?calcStorageStreamId(&file,p,capacity,reader,*id):calcStorageStream(&file,p,capacity,reader);
 return status==CalcLoadStatus::Loaded&&!in.publish()?CalcLoadStatus::Failed:status;
}
} // namespace lab_archive
