#ifndef PROX_RESIDENT_LOADER_SHIM_H
#define PROX_RESIDENT_LOADER_SHIM_H

typedef unsigned int SceSize;
typedef int SceUID;
typedef long long SceOff;
typedef struct { long long st_size; int st_mode; } SceIoStat;
typedef struct { SceIoStat d_stat; char d_name[256]; } SceIoDirent;
typedef struct { unsigned int size; int access, position; } SceKernelLMOption;
typedef struct { unsigned int size, stacksize; } SceKernelSMOption;
#define FIO_S_ISREG(mode) ((mode) == 1)
#define FIO_S_ISDIR(mode) ((mode) == 2)
#define PSP_SMEM_High 1
#define PSP_O_RDONLY 0x0001
#define PSP_O_WRONLY 0x0002
#define PSP_O_CREAT 0x0200
#define PSP_O_TRUNC 0x0400
#define PSP_O_EXCL 0x0800
#define PSP_SEEK_SET 0
#define PSP_SEEK_CUR 1
#define PSP_SEEK_END 2
unsigned int sceKernelDevkitVersion(void);
int sceKernelGetModel(void);
void sceKernelDcacheWritebackInvalidateAll(void);
void *sctrlHENFindFunction(const char *, const char *, unsigned int);
int sceIoGetstat(const char *, SceIoStat *);
int sceIoOpen(const char *, int, int);
int sceIoRead(int, void *, unsigned int);
SceOff sceIoLseek(int, SceOff, int);
int sceIoWrite(int, const void *, unsigned int);
int sceIoClose(int);
int sceIoRemove(const char *);
int sceIoMkdir(const char *, unsigned int);
int sceIoDopen(const char *);
int sceIoDread(int, SceIoDirent *);
int sceIoDclose(int);
int sceIoDevctl(const char *, unsigned int, void *, int, void *, int);
int kuKernelLoadModule(const char *, int, SceKernelLMOption *);
int sceKernelStartModule(int, SceSize, void *, int *, SceKernelSMOption *);
int sceKernelStopModule(int, SceSize, void *, int *, SceKernelSMOption *);
int sceKernelUnloadModule(int);
void pspDebugScreenPrintf(const char *, ...);

#define IOASSIGN_RDWR 0
#define IOASSIGN_RDONLY 1
int sceIoAssign(const char *, const char *, const char *, int, void *, long);
int sceIoUnassign(const char *);
int sceIoSync(const char *, unsigned int);

#endif
