#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>
#include "resident_loader_shim.h"
#include "prox_resident_retirement.h"
#include "resident_preinstall.h"

static const char vsh[] = "flash0:/kd/_vshctrl.prx";
static const char active[] = "flash0:/kd/_proxq-f37898c30b13.prx";
static const char target[] = "flash0:/kd/_proxq-123456789abc.prx";
static const char stale[] = "flash0:/kd/_proxq-fedcba123456.prx";
static const char foreign[] = "flash0:/kd/_proxq-fedcba123457.prx";
static const char recovery[] = "flash0:/kd/_proxq-fedcba123456.prx.prox-new";
static const char committed[] = "ms0:/PROXDIAG/.dedicated-committed";
static DIR *directory;
static int writable, assigns, removes, fail_remove, fail_sync;

int prox_file_check(const char *path, unsigned size, const char *hash, int executable)
{
    assert(!strcmp(path,target) && size==4200 && !strcmp(hash,"test") && !executable);
    return 0;
}

int sceIoGetstat(const char *path, SceIoStat *info)
{
    struct stat st;
    if (stat(path,&st))
        return errno==ENOENT ? (int)0x80010002 : -1;
    info->st_size=st.st_size;
    info->st_mode=S_ISREG(st.st_mode) ? 1 : 2;
    return 0;
}

int sceIoDopen(const char *path)
{
    assert(writable && !directory && !strcmp(path,"flash0:/kd"));
    directory=opendir(path);
    return directory ? 1 : -1;
}

int sceIoDread(int fd,SceIoDirent *info)
{
    assert(fd==1 && directory);
    struct dirent *entry=readdir(directory);
    if (!entry) return 0;
    assert(strlen(entry->d_name)<sizeof(info->d_name));
    strcpy(info->d_name,entry->d_name);
    char path[512];
    snprintf(path,sizeof(path),"flash0:/kd/%s",entry->d_name);
    return sceIoGetstat(path,&info->d_stat) ? -1 : 1;
}

int sceIoDclose(int fd)
{
    assert(fd==1 && directory);
    int result=closedir(directory);
    directory=NULL;
    return result;
}

int sceIoOpen(const char *path,int flags,int mode)
{
    assert(flags==PSP_O_RDONLY && !mode);
    return open(path,O_RDONLY);
}

int sceIoRead(int fd,void *buf,unsigned bytes) { return (int)read(fd,buf,bytes); }
int sceIoClose(int fd) { return close(fd); }

int sceIoRemove(const char *path)
{
    assert(writable && !directory && (strcmp(path,stale)==0 || strcmp(path,active)==0));
    if (fail_remove) return -1;
    ++removes;
    return unlink(path);
}

int sceIoUnassign(const char *device)
{
    assert(!strcmp(device,"flash0:") && !directory);
    return 0;
}

int sceIoAssign(const char *device,const char *block,const char *fs,int mode,void *args,long length)
{
    assert(!strcmp(device,"flash0:") && !strcmp(block,"lflash0:0,0") && !strcmp(fs,"flashfat0:"));
    assert((mode==IOASSIGN_RDONLY || mode==IOASSIGN_RDWR) && !args && !length);
    writable=mode==IOASSIGN_RDWR;
    ++assigns;
    return 0;
}

int sceIoSync(const char *device,unsigned int flag)
{
    assert(!strcmp(device,"flash0:") && !flag && writable);
    return fail_sync ? -1 : 0;
}

static void put(const char *path,const void *data,size_t size)
{
    FILE *f=fopen(path,"wb");
    assert(f && fwrite(data,1,size,f)==size && !fclose(f));
}

static void worker(const char *path,const char *build)
{
    unsigned char data[4200]={0x7f,'E','L','F',1,1,1,[16]=0xa0,0xff,8,0};
    const char markers[]="PROX-RESIDENT-FLASH0-V1\0PROX-NATIVE-QUERY-V3";
    memcpy(data+4090,markers,sizeof(markers));
    memcpy(data+4090+sizeof(markers),build,19);
    put(path,data,sizeof(data));
}

static void put32(unsigned char *buffer, unsigned int value)
{
    for (unsigned int i=0;i<4;++i)
        buffer[i]=value>>(8*i);
}

static unsigned int make_vsh(unsigned char *image, unsigned int capacity)
{
    enum { PSP_HEADER=0x150 };
    unsigned char elf[128]={0x7f,'E','L','F',1,1,1,[16]=0xa0,0xff,8,0};
    memcpy(elf+64,active,sizeof(active));
    memcpy(image,"~PSP",4);
    memcpy(image+0xa,"VshCtrl",8);
    z_stream stream={0};
    assert(deflateInit2(&stream,Z_DEFAULT_COMPRESSION,Z_DEFLATED,31,8,Z_DEFAULT_STRATEGY)==Z_OK);
    stream.next_in=elf;
    stream.avail_in=sizeof(elf);
    stream.next_out=image+PSP_HEADER;
    stream.avail_out=capacity-PSP_HEADER;
    assert(deflate(&stream,Z_FINISH)==Z_STREAM_END);
    unsigned int size=PSP_HEADER+stream.total_out;
    put32(image+0x28,sizeof(elf));
    put32(image+0x2c,size);
    put32(image+0xb0,size-PSP_HEADER);
    assert(deflateEnd(&stream)==Z_OK);
    return size;
}

int main(void)
{
    unsigned char image[512]={0};
    unsigned int size=make_vsh(image,sizeof(image));
    char temp[]="/tmp/prox-preinstall-XXXXXX";
    assert(mkdtemp(temp) && !chdir(temp) && !mkdir("flash0:",0700) && !mkdir("flash0:/kd",0700));
    assert(!mkdir("ms0:",0700) && !mkdir("ms0:/PROXDIAG",0700));
    put(vsh,image,(size_t)size);
    worker(active,"pro-x-f37898c30b13");
    worker(target,"pro-x-123456789abc");
    worker(stale,"pro-x-fedcba123456");
    worker(foreign,"pro-x-fedcba123456");
    const char *incoming="pro-x-123456789abc";
    put(committed,"pending",7);
    assert(prox_resident_cleanup_before_install(incoming)==-1 && !assigns && !removes);
    assert(!unlink(committed));
    put(recovery,"pending",7);
    assert(prox_resident_cleanup_before_install(incoming)==-1 && !writable && !removes);
    assert(!unlink(recovery));
    put(vsh,"unrecognized",12);
    int previous=assigns;
    assert(prox_resident_cleanup_before_install(incoming)==-2 && assigns==previous && !removes);
    put(vsh,image,(size_t)size);
    fail_remove=1;
    assert(prox_resident_cleanup_before_install(incoming)==-1 && !writable && !removes);
    fail_remove=0;
    assert(prox_resident_cleanup_before_install(incoming)==1 && !writable && removes==1);
    assert(access(stale,F_OK) && !access(active,F_OK) && !access(target,F_OK) && !access(foreign,F_OK));
    assert(prox_resident_cleanup_before_install(incoming)==0 && !writable && removes==1);
    fail_sync=1;
    assert(prox_resident_cleanup_before_install(incoming)==-1 && !writable);
    fail_sync=0;
    writable=1;
    assert(prox_resident_retire(incoming,4200,"test")==1 && removes==2);
    assert(access(active,F_OK) && !access(target,F_OK) && !access(foreign,F_OK));
    writable=0;
    assert(!unlink(vsh));
    worker(stale,"pro-x-fedcba123456");
    assert(prox_resident_cleanup_before_install(incoming)==1 && !writable && removes==3);
    puts("PASS: packed VshCtrl fixture identifies the active worker; stale-only pre-cleanup, post-cleanup, recovery guards and read-only restoration");
}
