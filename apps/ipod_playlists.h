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

#ifndef _IPOD_PLAYLISTS_H_
#define _IPOD_PLAYLISTS_H_

#include <stdbool.h>

/* Playlists made on the iPod or put in Playlists by hand, beside those synced
   from Finder. The import writes the synced ones again after each sync; the
   others are the iPod's own, to change on it. */

/* Loads which files and folders in Playlists are the import's, by its list
   and, where the list may lack some, by their marks. Called at the end of
   Updating Library, after the import that alone changes them, and at boot if
   USB or a power-off cut that screen short, maybe before the import
   (root_menu()). Its room is taken then, none while music plays. */
void ip_synced_load(void);
/* True once ip_synced_load() has run since boot, whether it read or not. */
bool ip_synced_loaded(void);
/* True for a playlist or folder of the import's, by path; false if unknown. */
bool ip_is_synced(const char *path);
/* True for one of Finder's smart playlists, as the import's list marks them.
   A list written before 1.4.1 marks none until the next sync's import. */
bool ip_is_smart(const char *path);
/* At Updating Library, after ip_synced_load(): moves the iPod's own playlists
   and folders found in synced folders, as 1.4.0 made them or USB put them
   there, to the catalogue's top (Unsynced), as "Name 2" for a name taken
   there. What the import wrote stays. Their indexes, the playlist playing
   from and the catalogue's last go with them. */
void ip_gather_own(void);

/* True for a playlist the iPod may change: not the import's nor On-The-Go. */
bool ip_editable(const char *path);
/* True for a folder the iPod may rename or delete: not the import's, and
   with none of its playlists in it. */
bool ip_folder_editable(const char *path);

/* Places a playlist the firmware writes, by its path with its extension: it
   stays in Unsynced, the catalogue's top, or one of its own folders, and
   otherwise goes to the top by its name. Over a playlist the computer synced
   it gets "Name 2". */
void ip_own_place(char *path, size_t size);

/* These ask a name with the letter ring, or what to do, and do it: 1 if done,
   0 if not, -1 for USB. The path made, renamed or moved goes to the buffer
   (made, renamed, moved_to). */
int ip_new_playlist(const char *dir, char *made, size_t size);
int ip_new_folder(const char *dir, char *made, size_t size);
/* Asks the name of a new smart playlist in dir, offering start, and puts its
   path into made; smart_own_write() makes the file later. */
int ip_new_smart_name(const char *dir, const char *start, char *made,
                      size_t size);
int ip_rename(const char *path, char *renamed, size_t size);
int ip_move(const char *path, const char *to_dir, char *moved_to, size_t size);
/* Deletes a playlist, or a folder with its playlists; title is its name. */
int ip_delete(const char *path, const char *title);

/* Append a song, a playlist's songs, or those of the selection in a Music
   list to a playlist made on the iPod; its index, and the queue if it plays,
   follow. */
bool ip_add_file(const char *target, const char *path);
bool ip_add_playlist(const char *target, const char *playlist);
bool ip_add_selection(const char *target);
/* Picks one of the catalogue's playlists made on the iPod, or a new one: 1, 0
   if none was or USB left the picker, -1 for Menu held or USB while a new
   one's name is typed. */
int ip_pick_playlist(char *picked, size_t size);
/* Picks the folder of Unsynced that something new goes in, by Create Here in
   a browser of its folders (BROWSE_PICK_PLACE), opened at at, or at the top
   if at isn't below it. Returns 1 with the folder in dir as the browser gives
   it, without a separator at its end (at and dir may be the same), 0 if none
   was picked or USB left the browser, -1 for Menu held. */
int ip_pick_place(const char *at, char *dir, size_t size);
/* Returns path past its volume, which the browser's paths have on an iPod
   below a folder entered ("/<HDD0>/Playlists//Sub", ft_assemble_path()) and
   the catalogue's top lacks; a path without one stays as it is. For comparing
   the two, and for a new name's room with the root's real path counted in
   front; what is made keeps the browser's own path. */
const char *ip_past_volume(const char *path);

#endif /* _IPOD_PLAYLISTS_H_ */
