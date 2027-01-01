#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include "print.h"
#include "elf.h"

u32 get_symbol_value(Elf32_Shdr* symshdr, Elf32_Sym* syment, char* symstringdata, char* sym_name) {
    uint32_t value = 0;

    // find symbol by name
    for (int i = 0; i < (symshdr->sh_size / sizeof(Elf32_Sym)); ++i) {
        if (syment[i].st_name == SHN_UNDEF) {
            continue;
        }

        char *current_symname = symstringdata + syment[i].st_name;
        if (strcmp(current_symname, sym_name) == 0) {
            value = syment[i].st_value;
        }
    }

    return value;
}

void set_patch_value(Elf32_Shdr* symshdr, Elf32_Sym* syment, char* symstringdata, char* sym_name, u32 value) {
    u32 ptr = 0;
    for (int i = 0; i < (symshdr->sh_size / sizeof(Elf32_Sym)); ++i) {
        if (syment[i].st_name == SHN_UNDEF) {
            continue;
        }

        char *symname = symstringdata + syment[i].st_name;
        if (strcmp(symname, sym_name) == 0) {
            ptr = syment[i].st_value;
        }
    }
    
    if (ptr != 0) {
        iprintf("Found var %s = %08x\n", sym_name, ptr);
        *(u32*)ptr = value; 
    } else {
        iprintf("Could not find symbol %s\n", sym_name);
    }
}

void set_patch_string(Elf32_Shdr* symshdr, Elf32_Sym* syment, char* symstringdata, char* sym_name, u32 offset, const char *value, u32 max_len, bool as_path) {
    u32 ptr = get_symbol_value(symshdr, syment, symstringdata, sym_name);
    if (ptr == 0) {
        iprintf("Could not find symbol %s\n", sym_name);
        return;
    }

    char *dst = (char*)(ptr + offset);
    memset(dst, 0, max_len);
    if (value == NULL || value[0] == '\0') return;

    // settings paths are relative to the card root; make them absolute for the IPL side
    u32 pos = 0;
    if (as_path && value[0] != '/' && strcmp(value, "stop") != 0) dst[pos++] = '/';
    strncpy(dst + pos, value, max_len - 1 - pos);
    dst[max_len - 1] = '\0';
    iprintf("Set string %s[%u] = %s\n", sym_name, offset, dst);
}
