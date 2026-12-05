/* GPL-3.0-or-later */
#ifdef PROX_RESIDENT_RETIREMENT_TEST
#include "resident_loader_shim.h"
#else
#include <pspkernel.h>
#include <pspiofilemgr.h>
#endif
#include <string.h>
#include "config.h"
#include "prox_resident_query.h"
#include "prox_resident_retirement.h"
#include "prox_resident_slot.h"
#include "stage.h"

enum { MAX_RETIRED = 64, READ_SIZE = 4096, MARKER_TAIL = 23 };
static const char slot_prefix[] = "_proxq-";
static const int missing = (int)0x80010002;

static int candidate_build(const SceIoDirent *entry, char build[19])
{
    const char *name = entry->d_name;
    if (!FIO_S_ISREG(entry->d_stat.st_mode) ||
        !memchr(name, 0, sizeof(entry->d_name)) ||
        strlen(name) != sizeof(slot_prefix) - 1 + 12 + sizeof(".prx") - 1 ||
        strncmp(name, slot_prefix, sizeof(slot_prefix) - 1) ||
        strcmp(name + sizeof(slot_prefix) - 1 + 12, ".prx"))
        return 0;
    memcpy(build, "pro-x-", 6);
    memcpy(build + 6, name + sizeof(slot_prefix) - 1, 12);
    build[18] = 0;
    return !prox_resident_build_id(build);
}

static int contains_marker(const unsigned char *bytes, unsigned int length,
                           const char *marker, unsigned int marker_size)
{
    for (unsigned int i = 0; i + marker_size <= length; ++i) {
        if (bytes[i] == (unsigned char)marker[0] && !memcmp(bytes + i, marker, marker_size))
            return 1;
    }
    return 0;
}

static int old_worker(const char *path, const char build[19], const SceIoStat *info)
{
    static const unsigned char elf[] = {0x7f, 'E', 'L', 'F', 1, 1, 1};
    static const unsigned char prx[] = {0xa0, 0xff, 8, 0};
    static const char query[] = "PROX-NATIVE-QUERY-V3";
    unsigned char data[READ_SIZE + MARKER_TAIL];
    unsigned int tail = 0, seen = 0;
    int result = 0;
    if (!FIO_S_ISREG(info->st_mode) || info->st_size < 52 || info->st_size > 1024u * 1024u)
        return 0;
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0)
        return -1;
    for (unsigned int offset = 0; offset < (unsigned int)info->st_size;) {
        unsigned int count = (unsigned int)info->st_size - offset;
        if (count > READ_SIZE)
            count = READ_SIZE;
        if (sceIoRead(fd, data + tail, count) != (int)count) {
            result = -1;
            break;
        }
        if (!offset && (memcmp(data, elf, sizeof(elf)) || memcmp(data + 16, prx, sizeof(prx))))
            break;
        unsigned int length = tail + count;
        if (!(seen & 1) && contains_marker(data, length, PROX_RESIDENT_WORKER_ARG, sizeof(PROX_RESIDENT_WORKER_ARG)))
            seen |= 1;
        if (!(seen & 2) && contains_marker(data, length, query, sizeof(query)))
            seen |= 2;
        if (!(seen & 4) && contains_marker(data, length, build, 19))
            seen |= 4;
        if (seen == 7) {
            result = 1;
            break;
        }
        offset += count;
        if (offset < (unsigned int)info->st_size) {
            /* Only full reads continue, so the source and destination are disjoint. */
            tail = MARKER_TAIL;
            memcpy(data, data + length - tail, tail);
        }
    }
    return sceIoClose(fd) < 0 ? -1 : result;
}

static int recovery_sidecar(const SceIoDirent *entry)
{
    const char *name = entry->d_name;
    if (!memchr(name, 0, sizeof(entry->d_name)))
        return 1;
    size_t length = strlen(name);
    return length >= 9 && (!strcmp(name + length - 9, ".prox-old") ||
                           !strcmp(name + length - 9, ".prox-new"));
}

static int collect_workers(const char *installed_build, const char *target_build,
                           char builds[MAX_RETIRED][19])
{
    SceUID directory = sceIoDopen("flash0:/kd");
    if (directory < 0)
        return -1;
    unsigned int count = 0;
    int read;
    for (;;) {
        SceIoDirent entry = {0};
        read = sceIoDread(directory, &entry);
        if (read <= 0)
            break;
        if (target_build && recovery_sidecar(&entry)) {
            read = -1;
            break;
        }
        char build[19], path[PROX_RESIDENT_SLOT_BYTES];
        if (!candidate_build(&entry, build) || !strcmp(build, installed_build) ||
            (target_build && !strcmp(build, target_build)) || prox_resident_slot(build, path))
            continue;
        int owned = old_worker(path, build, &entry.d_stat);
        if (owned < 0 || (owned && count == MAX_RETIRED)) {
            read = -1;
            break;
        }
        if (owned)
            memcpy(builds[count++], build, sizeof(build));
    }
    return sceIoDclose(directory) < 0 || read < 0 ? -1 : (int)count;
}

static int retire_workers(const char *installed_build, const char *target_build)
{
    char retired[MAX_RETIRED][19];
    int count = collect_workers(installed_build, target_build, retired);
    if (count < 0)
        return -1;
    for (int i = 0; i < count; ++i) {
        SceIoStat info;
        char path[PROX_RESIDENT_SLOT_BYTES];
        if (!strcmp(retired[i], installed_build) || (target_build && !strcmp(retired[i], target_build)) ||
            prox_resident_slot(retired[i], path) || sceIoGetstat(path, &info) < 0 ||
            old_worker(path, retired[i], &info) != 1 ||
            sceIoRemove(path) < 0 || sceIoGetstat(path, &info) != missing)
            return -1;
    }
    return count;
}

int prox_resident_retire(const char *installed_build, unsigned int worker_size, const char *worker_digest)
{
    char current[PROX_RESIDENT_SLOT_BYTES];
    SceIoStat info;
    if (!installed_build || !worker_size || worker_size > 1024u * 1024u || !worker_digest ||
        prox_resident_slot(installed_build, current) || prox_file_check(current, worker_size, worker_digest, 0) ||
        sceIoGetstat(PATH_VSHCTRL ".prox-old", &info) != missing ||
        sceIoGetstat(PATH_VSHCTRL ".prox-new", &info) != missing)
        return -1;
    return retire_workers(installed_build, NULL);
}

int prox_resident_retire_before_install(const char *installed_build, const char *target_build)
{
    SceIoStat info;
    if (!installed_build || (*installed_build && prox_resident_build_id(installed_build)) ||
        !target_build || prox_resident_build_id(target_build) ||
        sceIoGetstat(PATH_SATELITE ".prox-old", &info) != missing ||
        sceIoGetstat(PATH_SATELITE ".prox-new", &info) != missing)
        return -1;
    return retire_workers(installed_build, target_build);
}
