#ifndef PROX_RESIDENT_RETIREMENT_H
#define PROX_RESIDENT_RETIREMENT_H

/* Caller owns the writable flash mount and has verified the installed target.
 * The current worker is verified again before any retired slot is removed. */
int prox_resident_retire(const char *installed_build, unsigned int worker_size,
                         const char *worker_digest);

/* Caller has validated the active resident image and owns the writable mount.
 * An empty installed build is reserved for a verified absence of VshCtrl. */
int prox_resident_retire_before_install(const char *installed_build, const char *target_build);

#endif
