/***************************************************************************
 * A decoded picture to the screen's RGB565, scaled to fit it.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/
#ifndef SW_RGB_H
#define SW_RGB_H

#include <stdint.h>
#ifndef SWH264_HOST
#include "config.h"     /* CPU_ARM: without it the slow C is what's used */
#endif
#if defined(__arm__) && !defined(CPU_ARM)
#error "CPU_ARM is missing: the assembly would go unused"
#endif
#include "sw_h264.h"

#define SW_RGB_WIDTH    320
#define SW_RGB_HEIGHT   240

void sw_rgb_init(void);
/* out: SW_RGB_WIDTH * SW_RGB_HEIGHT pixels, aligned to 4 bytes */
void sw_rgb_frame(uint16_t *out, const struct swh264_frame *f);

#endif /* SW_RGB_H */
