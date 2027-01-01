#ifndef IPL_H
#define IPL_H

#include <gctypes.h>
#include "emu/ipl_rev.h"
#include "elf.h"

typedef struct {
    u16 magic;
    u8 revision;
    u8 padding;
    u32 blob_checksum;
    u32 code_size;
    u32 code_checksum;
} ipl_metadata_t;

// The revision in memory at 0x81300000 once load_ipl() has run.
extern const ipl_revision_info_t *current_bios;

void load_ipl(bool is_running_dolphin);
u32 get_sda_address();

// Instruction patches for the mounted SD slot (emu/tweaks.c), at the addresses the revision's
// linker script names (patches/linker/link_<prefix>.ld); needs the parsed patches.elf.
void apply_additional_patches(Elf32_Shdr *symshdr, Elf32_Sym *syment, char *symstringdata);

#endif // IPL_H
