/*
 * Weak defaults for the optional UFS store hooks declared weak_import by
 * NativeRamBlock.cpp. The kernel link cannot leave weak imports undefined, so
 * a board without a UFS store provider defines them to report absence.
 */
#include <stdint.h>

__attribute__((weak, visibility("hidden"))) unsigned native_ufs_store_mode(void) { return 0; }
__attribute__((weak, visibility("hidden"))) int native_ufs_store_open(uint64_t a, uint64_t *b, const char **c) { (void)a; (void)b; (void)c; return -1; }
__attribute__((weak, visibility("hidden"))) int native_ufs_store_read(uint64_t a, uint32_t b, void *c) { (void)a; (void)b; (void)c; return -1; }
__attribute__((weak, visibility("hidden"))) int native_ufs_store_write(uint64_t a, uint32_t b, const void *c) { (void)a; (void)b; (void)c; return -1; }
__attribute__((weak, visibility("hidden"))) int native_ufs_store_sync(void) { return -1; }
__attribute__((weak, visibility("hidden"))) unsigned native_ufs_store_gpt_check(void) { return 0; }
