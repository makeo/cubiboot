#ifndef MMCE_H
#define MMCE_H

#include <stdint.h>
#include <stdbool.h>
#include "tsd.h"

#ifdef __cplusplus
extern "C" {
#endif

bool mmce_sd_init(exi_port port);
bool mmce_sd_read(exi_port port, uint32_t addr, uint8_t* data, uint32_t len);
bool mmce_sd_write(exi_port port, uint32_t addr, const uint8_t* data, uint32_t len);

#ifdef IPL_CODE
void mmce_set_native(bool native);
#endif

#ifdef __cplusplus
}
#endif

#endif // mmce_H
