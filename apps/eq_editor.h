/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#ifndef _EQ_EDITOR_H_
#define _EQ_EDITOR_H_

#include <stdbool.h>

/* Edits Custom's bands, which the caller has made the EQ (eq_set_custom());
   each change is heard at once and saved. sought: the caller has just had the
   music decoded again (eq_take()), so the editor doesn't. Returns GO_TO_ROOT
   for Menu held, MENU_ATTACHED_USB after USB, else 0 with the slide back
   begun. */
int eq_editor(bool sought);

/* Sets the EQ's makeup on the volume now, for a caller that sets the precut
   with it, and drops the makeups the editor left waiting. */
void eq_makeup_now(int tenth_db);
/* The DSP effects' makeup was set directly (dsp_makeup_apply()): the makeups
   the editor left waiting keep their EQ part and drop their older DSP part. */
void eq_makeups_dsp_drop(void);

#endif /* _EQ_EDITOR_H_ */
