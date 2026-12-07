/* GPL-3.0-or-later */
#include "partition_view.h"
typedef int SceUID;
enum { PSP_USB_ACTIVATED = 0x200, PSP_O_RDONLY = 1 };

SceUID sceIoOpen(const char *path, int flags, unsigned mode);
int sceIoClose(SceUID fd);
int sceIoSync(const char *path, unsigned flag);
int sceKernelSetEventFlag(SceUID event, unsigned bits);
int sceKernelDelayThread(unsigned delay);
void *sceKernelFindModuleByName(const char *name);
void *sctrlHENFindFunction(const char *module, const char *library, unsigned nid);
int partition_slot_current(void);
int partition_backing_install(const struct PartitionView *extent);
int partition_backing_retarget(const struct PartitionView *extent);
int partition_backing_remove(void);
int partition_backing_is_open(void);
int partition_backing_matches(const struct PartitionView *extent);
void partition_backing_interrupt_reads(int interrupt);
