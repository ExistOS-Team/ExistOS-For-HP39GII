// Run the production FatFs library against a blank host RAM volume only.
// Count its sector requests, not flash wall time or physical writes.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <algorithm>
#include <cstdint>
#include <stdlib.h>

static size_t allocation_ceiling=SIZE_MAX;
static size_t max_copy_request=0;
static void *copy_malloc(size_t size) {
    if (size>allocation_ceiling) return nullptr;
    max_copy_request=std::max(max_copy_request,size);
    return std::malloc(size);
}
#define malloc copy_malloc
#include "FileOps.h"
#undef malloc
#include "filesystem/fatfs/diskio.h"

static constexpr size_t SS=FF_MAX_SS, SECTORS=8192;
static std::vector<BYTE> volume(SS*SECTORS);
static FATFS fs{};
static unsigned reads, writes, data_read, data_write, read_calls, write_calls;
static void reset_counts() {
    reads=writes=data_read=data_write=read_calls=write_calls=0;
}
extern "C" {
int ff_cre_syncobj(BYTE,FF_SYNC_t *obj){*obj=nullptr;return 1;}
int ff_del_syncobj(FF_SYNC_t){return 1;}
int ff_req_grant(FF_SYNC_t){return 1;}
void ff_rel_grant(FF_SYNC_t){}
void *ff_memalloc(UINT n){return std::malloc(n);}
void ff_memfree(void *p){std::free(p);}
DSTATUS disk_status(BYTE){return 0;}
DSTATUS disk_initialize(BYTE){return 0;}
DRESULT disk_read(BYTE, BYTE *dst,LBA_t sector,UINT count){
    assert(sector<SECTORS && count<=SECTORS-sector);
    ++read_calls;reads+=count;
    if(sector>=fs.database)data_read+=count;
    memcpy(dst,&volume[SS*sector],SS*count);
    return RES_OK;
}
DRESULT disk_write(BYTE,const BYTE *src,LBA_t sector,UINT count){
    assert(sector<SECTORS && count<=SECTORS-sector);
    ++write_calls;writes+=count;
    if(sector>=fs.database)data_write+=count;
    memcpy(&volume[SS*sector],src,SS*count);
    return RES_OK;
}
DRESULT disk_ioctl(BYTE,BYTE cmd,void *p){
    switch(cmd) {
    case CTRL_SYNC: return RES_OK;
    case GET_SECTOR_COUNT: *static_cast<LBA_t *>(p)=SECTORS;return RES_OK;
    case GET_SECTOR_SIZE: *static_cast<WORD *>(p)=SS;return RES_OK;
    case GET_BLOCK_SIZE: *static_cast<DWORD *>(p)=1;return RES_OK;
    case CTRL_TRIM: return RES_OK;
    default: return RES_PARERR;
    }
}
}
static void format(DWORD cluster){
    assert(f_mount(nullptr,"",0)==FR_OK);
    fs={};std::fill(volume.begin(),volume.end(),0);
    MKFS_PARM options={(BYTE)(FM_FAT|FM_SFD),1,1,512,cluster};
    BYTE buf[SS];
    assert(f_mkfs("",&options,buf,sizeof(buf))==FR_OK);
    assert(f_mount(&fs,"",1)==FR_OK);
    assert(fs.csize*SS==cluster);
}
static void workflow(DWORD cluster,size_t length,size_t limit){
    format(cluster);
    std::vector<unsigned char> content(length),out(length);
    for(size_t i=0;i<length;++i) content[i]=BYTE(i*13u+(i>>7));
    FIL f{};UINT done;
    assert(f_open(&f,"/example.txt",FA_CREATE_NEW|FA_WRITE)==FR_OK);
    assert(f_write(&f,content.data(),content.size(),&done)==FR_OK && done==length);
    assert(f_close(&f)==FR_OK);
    assert(f_mkdir("/notes")==FR_OK);
    reset_counts();
    allocation_ceiling=limit;max_copy_request=0;
    assert(fileops::copy("/example.txt","/notes/example.txt")==fileops::Result::Ok);
    printf("cluster %u size %zu budget %zu maxCopyMalloc %zu reads %u writes %u readCalls %u writeCalls %u dataReads %u dataWrites %u\n",
           cluster,length,limit,max_copy_request,reads,writes,read_calls,write_calls,data_read,data_write);
    assert(max_copy_request<=limit);
    assert(f_open(&f,"/notes/example.txt",FA_READ)==FR_OK && f_size(&f)==length);
    assert(f_read(&f,out.data(),out.size(),&done)==FR_OK && done==length);
    assert(f_close(&f)==FR_OK && content==out);
    assert(f_open(&f,"/example.txt",FA_READ)==FR_OK && f_size(&f)==length);
    assert(f_read(&f,out.data(),out.size(),&done)==FR_OK && done==length);
    assert(f_close(&f)==FR_OK && content==out);
    assert(fileops::copy("/example.txt","/notes/example.txt")==fileops::Result::Exists);
}
int main(){
    for(DWORD sectorCount: {1u,4u}){
        for(size_t n:{0u,2047u,2048u,8191u,8192u,262145u}){
            for(size_t budget:{1024u,2048u,8192u}) workflow(sectorCount*SS,n,budget);
        }
    }
    assert(f_mount(nullptr,"",0)==FR_OK);
    puts("PASS real FatFs RAM volume copy fidelity, conflicts, small-buffer fallback");
}
