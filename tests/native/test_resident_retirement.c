#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "prox_resident_retirement.h"
#include "resident_loader_shim.h"

static DIR *directory;
static int target_verified, read_fail, removed;
static const char current[] = "flash0:/kd/_proxq-123456789abc.prx";
static const char obsolete[] = "flash0:/kd/_proxq-fedcba123456.prx";
static const char other[] = "flash0:/kd/_proxq-fedcba123457.prx";

int prox_file_check(const char *p, unsigned int n, const char *digest, int executable)
{
    assert(!strcmp(p,current) && n==100 && !strcmp(digest,"fixture") && !executable);
    assert(!directory && !removed);
    return target_verified ? 0 : -1;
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
    assert(target_verified && !directory && !strcmp(path,"flash0:/kd"));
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
    assert(!strcmp(path,obsolete) || !strcmp(path,other));
    assert(flags==PSP_O_RDONLY && !mode);
    return open(path,O_RDONLY);
}
int sceIoRead(int fd,void *buf,unsigned int bytes)
{
    return read_fail ? -1 : (int)read(fd,buf,bytes);
}
int sceIoClose(int fd) { return close(fd); }
int sceIoRemove(const char *path)
{
    assert(!directory && target_verified && !strcmp(path,obsolete) && !removed);
    ++removed;
    return unlink(path);
}

static void put(const char *path,const void *bytes,size_t count)
{
    FILE *file=fopen(path,"wb");
    assert(file && fwrite(bytes,1,count,file)==count && !fclose(file));
}

int main(void)
{
    char temp[]="/tmp/prox-retirement-XXXXXX";
    assert(mkdtemp(temp) && !chdir(temp) && !mkdir("flash0:",0700) && !mkdir("flash0:/kd",0700));
    unsigned char worker[4200]={0x7f,'E','L','F',1,1,1,[16]=0xa0,0xff,8,0};
    const char markers[]="PROX-RESIDENT-FLASH0-V1\0PROX-NATIVE-QUERY-V3\0pro-x-fedcba123456";
    memcpy(worker+4090,markers,sizeof(markers));
    put(current,worker,100);
    put(obsolete,worker,sizeof(worker));
    put(other,worker,sizeof(worker));
    put("flash0:/kd/unrelated.prx",worker,sizeof(worker));
    put("flash0:/kd/_proxq-fedcba123456.prx.prox-new",worker,sizeof(worker));
    assert(prox_resident_retire("not-a-build",100,"fixture")==-1 && !removed);
    assert(prox_resident_retire("pro-x-123456789abc",100,"fixture")==-1 && !removed);
    target_verified=1;
    put("flash0:/kd/_vshctrl.prx.prox-old",worker,100);
    assert(prox_resident_retire("pro-x-123456789abc",100,"fixture")==-1 && !removed);
    assert(!unlink("flash0:/kd/_vshctrl.prx.prox-old"));
    read_fail=1;
    assert(prox_resident_retire("pro-x-123456789abc",100,"fixture")==-1 && !removed && !directory);
    read_fail=0;
    assert(prox_resident_retire("pro-x-123456789abc",100,"fixture")==1 && removed==1);
    assert(access(obsolete,F_OK) && !access(current,F_OK) && !access(other,F_OK));
    assert(!access("flash0:/kd/unrelated.prx",F_OK) && !access("flash0:/kd/_proxq-fedcba123456.prx.prox-new",F_OK));
    removed=0;
    assert(!prox_resident_retire("pro-x-123456789abc",100,"fixture") && !removed);
    puts("PASS: retirement requires the verified target, protects unrecognized and recovery files, handles cross-block markers and is idempotent");
}
