#include "VerifiedCsv.h"
#include "SystemFs.h"
#include "filesystem/fatfs/ff.h"
#include <string.h>
namespace verified_csv {
bool Sink::bytes(const void *data,unsigned length){
    FIL *f=static_cast<FIL*>(file);
    const auto *p=static_cast<const unsigned char*>(data);
    if(!reading){UINT done=0;return f_write(f,p,length,&done)==FR_OK&&done==length;}
    unsigned char actual[80];
    while(length){
        unsigned n=length<sizeof(actual)?length:sizeof(actual);UINT done=0;
        if(f_read(f,actual,n,&done)!=FR_OK||done!=n||memcmp(actual,p,n))return false;
        p+=n;length-=n;
    }
    return true;
}
Result publish(const char *name,const char *temp,Emit emit,void *ctx){
    if(!SystemFSIsMounted()||!name||!temp||!emit||!strcmp(name,temp))return Result::Io;
    FRESULT fr=f_stat(name,nullptr);
    if(fr!=FR_NO_FILE)return fr==FR_OK?Result::Exists:Result::Io;
    FIL f;fr=f_open(&f,temp,FA_CREATE_NEW|FA_WRITE);
    if(fr!=FR_OK)return fr==FR_EXIST?Result::Exists:Result::Io;
    Sink sink{};sink.file=&f;sink.reading=false;
    Result s=emit(sink,ctx);
    if(s==Result::OK&&f_sync(&f)!=FR_OK)s=Result::Io;
    // A failed close may leave the handle live. Don't unlink underneath it.
    if(f_close(&f)!=FR_OK)return Result::Io;
    if(s==Result::OK){
        if(f_open(&f,temp,FA_READ)!=FR_OK)s=Result::Io;
        else{
            sink.reading=true;s=emit(sink,ctx);
            unsigned char b;UINT n=0;
            if(s==Result::OK&&(f_read(&f,&b,1,&n)!=FR_OK||n))s=Result::Io;
            if(f_close(&f)!=FR_OK)return Result::Io;
        }
    }
    if(s==Result::OK){
        fr=f_rename(temp,name);
        if(fr==FR_OK)return Result::OK;
        s=fr==FR_EXIST?Result::Exists:Result::Io;
    }
    (void)f_unlink(temp); // exclusively created here
    return s;
}
}
