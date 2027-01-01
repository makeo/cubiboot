#include "ipl_rev.h"
#include <stddef.h>

// One row per IPL build. The CRCs are of the decoded image from 0x100 on (not of ipl.bin) and
// so far cover the whole remainder of the ROM rather than the code size.
const ipl_revision_info_t ipl_revisions[IPL_REVISION_COUNT] = {
    [IPL_NTSC_10_001] = { IPL_NTSC_10_001, IPL_NTSC, "gc-ntsc-10",     "ntsc10",     "VER_NTSC_10",     0xbb05745c, 0x2487919c, 0x81465320, 0x81465cc0 },
    [IPL_NTSC_10_002] = { IPL_NTSC_10_002, IPL_NTSC, "gc-ntsc-10_002", NULL,         NULL,              0,          0,          0x814685c0, 0x81468fc0 },
    [IPL_DEV_10]      = { IPL_DEV_10,      IPL_NTSC, "gc-dev-10",      NULL,         NULL,              0,          0,          0x81468bc0, 0x814695e0 },
    [IPL_NTSC_11_001] = { IPL_NTSC_11_001, IPL_NTSC, "gc-ntsc-11",     "ntsc11",     "VER_NTSC_11",     0x6cd1acb5, 0x53faeffc, 0x81489120, 0x81489c80 },
    [IPL_PAL_10_001]  = { IPL_PAL_10_001,  IPL_PAL,  "gc-pal-10",      "pal10",      "VER_PAL_10",      0x9391a4d2, 0xeadf6ce5, 0x814b4fc0, 0x814b5b20 },
    [IPL_PAL_10_002]  = { IPL_PAL_10_002,  IPL_PAL,  "gc-pal-10_002",  NULL,         NULL,              0,          0,          0x814b4400, 0x814b4fc0 },
    [IPL_MPAL_11]     = { IPL_MPAL_11,     IPL_PAL,  "gc-pal-11",      "pal11",      "VER_PAL_11",      0x3e9af028, 0x76b301de, 0x81483de0, 0x81484940 },
    [IPL_TDEV_11]     = { IPL_TDEV_11,     IPL_NTSC, "gc-tdev-11",     NULL,         NULL,              0,          0,          0x8148ef80, 0x8148fbe0 },
    [IPL_NTSC_12_001] = { IPL_NTSC_12_001, IPL_NTSC, "gc-ntsc-12_001", "ntsc12_001", "VER_NTSC_12_001", 0xedf79188, 0xdc527533, 0x8148b1c0, 0x8148a660 },
    [IPL_NTSC_12_101] = { IPL_NTSC_12_101, IPL_NTSC, "gc-ntsc-12_101", "ntsc12_101", "VER_NTSC_12_101", 0x65434097, 0x84075b6d, 0x8148b640, 0x8148aae0 },
    [IPL_PAL_12_101]  = { IPL_PAL_12_101,  IPL_PAL,  "gc-pal-12",      "pal12",      "VER_PAL_12",      0xa53af44f, 0x89f5a81a, 0x814b7280, 0x814b66e0 },
};

const ipl_revision_info_t *ipl_revision_by_crc(uint32_t dirty_crc, uint32_t sda) {
    for (int i = 0; i < IPL_REVISION_COUNT; i++) {
        const ipl_revision_info_t *r = &ipl_revisions[i];
        if (r->reloc_prefix != NULL && r->dirty_crc == dirty_crc && r->sda == sda)
            return r;
    }
    return NULL;
}

#ifdef IPL_CODE
ipl_revision_t get_ipl_revision(void) {
    register uint32_t sdata2 asm("r2");
    register uint32_t sdata asm("r13");
    for (int i = 0; i < IPL_REVISION_COUNT; i++) {
        if (ipl_revisions[i].sda == sdata && ipl_revisions[i].sda2 == sdata2)
            return ipl_revisions[i].rev;
    }
    return IPL_UNKNOWN;
}
#endif
