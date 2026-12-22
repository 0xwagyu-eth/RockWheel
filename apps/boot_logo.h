/* Settings > Appearance > Boot Logo: which logo Rockbox's start shows, and the
 * glint of light that crosses it. See boot_logo.c. */
#ifndef BOOT_LOGO_H
#define BOOT_LOGO_H

#include "config.h"

#ifdef BOOT_LOGO_CHOICE

struct bitmap;

/* The setting's values, in its order, and the byte in rockbox.ipod */
enum boot_logo {
    BOOT_LOGO_WHEEL,        /* RockWheel's ring */
    BOOT_LOGO_SILVER,       /* the pineapple in silver */
    BOOT_LOGO_RED,          /* and in red to orange */
    BOOT_LOGO_COUNT
};
#define BOOT_LOGO_DEFAULT BOOT_LOGO_SILVER

/* The logo this start shows, in the middle of the screen */
const struct bitmap *boot_logo_bitmap(void);

/* The logo was just drawn with its top left corner at (x, y): the glint
   crosses it until something else is drawn there or boot_logo_end() */
void boot_logo_glint(int x, int y);

/* The menu comes next: the glint is over, and rockbox.ipod gets the logo
   chosen if it has another one, as a newly installed one does */
void boot_logo_end(void);

/* The setting's callback: the logo from the next start on */
void boot_logo_changed(int logo);

#endif /* BOOT_LOGO_CHOICE */
#endif /* BOOT_LOGO_H */
