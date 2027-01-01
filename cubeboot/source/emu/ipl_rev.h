#ifndef IPL_REV_H
#define IPL_REV_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Every known GameCube IPL build, listed once in ipl_rev.c. The loader keys the dump table,
// the linker-script prefix and the .patch suffix on it; the menu tells revisions apart by it.
typedef enum {
    IPL_UNKNOWN = -1,
    IPL_NTSC_10_001,   // NTSC 1.0, DOL-001
    IPL_NTSC_10_002,   // NTSC 1.0, later board (no dump here)
    IPL_DEV_10,        // development kit 1.0 (no dump here)
    IPL_NTSC_11_001,   // NTSC 1.1, DOL-001
    IPL_PAL_10_001,    // PAL 1.0, DOL-001
    IPL_PAL_10_002,    // PAL 1.0, later board (no dump here)
    IPL_MPAL_11,       // MPAL 1.1, Brazil
    IPL_TDEV_11,       // development kit 1.1 (no dump here)
    IPL_NTSC_12_001,   // NTSC 1.2, DOL-001
    IPL_NTSC_12_101,   // NTSC 1.2, DOL-101
    IPL_PAL_12_101,    // PAL 1.2, DOL-101
    IPL_REVISION_COUNT
} ipl_revision_t;

typedef enum {
    IPL_NTSC,
    IPL_PAL,
} ipl_region_t;

typedef struct {
    ipl_revision_t rev;
    ipl_region_t region;
    const char *name;          // dump name, as in the release assets
    const char *reloc_prefix;  // symbol prefix in patches/linker/link_<prefix>.ld; NULL = no patches for it
    const char *patch_suffix;  // .patch.<name>_<suffix>_func section suffix
    uint32_t clean_crc;        // CRC32 of the decoded image (not of ipl.bin)
    uint32_t dirty_crc;        // the same after cubiboot's own patches
    uint32_t sda;              // r13 (small data) the IPL sets up
    uint32_t sda2;             // r2 (small data 2)
} ipl_revision_info_t;

extern const ipl_revision_info_t ipl_revisions[IPL_REVISION_COUNT];

// The entry whose decoded-image CRC and r13 match, or NULL.
const ipl_revision_info_t *ipl_revision_by_crc(uint32_t dirty_crc, uint32_t sda);

#ifdef IPL_CODE
// The revision this code was injected into, from the IPL's own r2 and r13.
ipl_revision_t get_ipl_revision(void);
#endif

#ifdef __cplusplus
}
#endif

#endif // IPL_REV_H
