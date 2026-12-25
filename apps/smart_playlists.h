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

#ifndef _SMART_PLAYLISTS_H_
#define _SMART_PLAYLISTS_H_

#include <stdbool.h>
#include <stdint.h>

#include <stddef.h>

/* The rules of a live smart playlist of iTunesDB (mhod 50 and 51) that the
   iPod keeps up to date itself, as the stock firmware does: by ratings,
   plays, when last played, length and kind. */
#define SMART_RULES_MAX 8

struct smart_rule {
    uint32_t field;
    uint32_t action;
    int64_t from, to;           /* values, or dates in Mac time */
    int64_t from_date;          /* "in the last": that many units back, < 0 */
    int64_t from_units;         /* seconds a unit */
};

struct smart_rules {
    uint8_t any;                /* matched by any rule, else by all */
    uint8_t check_rules, check_limits, limit_type;
    uint32_t limit_sort;        /* its top bit: the other way round */
    uint32_t limit_value;
    uint8_t count;
    struct smart_rule rule[SMART_RULES_MAX];
};

/* The import's: begin before its playlists, note for each smart one written,
   end after. Each is worked out again as it next opens. */
void smart_import_begin(void);
void smart_import_note(const char *file, uint32_t time,
                       const struct smart_rules *rules);
/* Or keep, for one the last import wrote, unchanged: its rules as the last
   import's file has them; false if it has none. */
bool smart_import_keep(const char *file);
void smart_import_end(bool complete);
/* True if the iPod can work it out by itself. */
bool smart_rules_supported(const struct smart_rules *rules);

/* Works out file's songs into its index if it is one of them not known to
   be right, only as they're wanted: as it's opened, played, shuffled or
   queued (lp_view(), lp_play_file(), lp_sync()) or made (smart_own_write());
   never at boot or Updating Library, nor for a car, which uses each as last
   worked out or synced. Again only after the database, its ratings, plays,
   the day or its index (smart_index_written()) changed. On the screen's
   thread, through the plugin buffer. With files, its file is written from
   its index too, except the one the music plays from, which goes by places
   in its file. True if Making Playlist was shown: the screen under it is to
   be drawn whole. */
bool smart_prepare(const char *file, bool files);
/* Each is worked out again as it next opens, as once the import's counts
   are in. Any thread. */
void smart_forget(void);
/* An index was written: file's, if one of them, is worked out again as it
   next opens. Any thread. */
void smart_index_written(const char *file);
/* At Updating Library: a lost or damaged file of the iPod's own is made
   again by the playlists' pass after it, which then isn't skipped. */
void smart_own_check(void);

/* The iPod's own smart playlists, beside Finder's, made and edited on the
   iPod (smart_editor.c): a playlist of Playlists, not the import's, whose
   file begins "#EXTM3U", SMART_OWN_HEAD and its conditions, which may go on
   over lines beginning SMART_OWN_MORE (smart_playlists.c has their form).
   Their songs are worked out as Finder's are, at the same times, and their
   files written from their indexes, the conditions kept; a head with a line
   longer than the firmware writes, as one made by hand may have, is
   rewritten in its lines as it next opens. The import takes a file for its
   own by the mark on its second line or if an older version's list of its
   playlists names it (itunesdb.c). */
#define SMART_OWN_MARK "#RWSMART:"
#define SMART_OWN_HEAD SMART_OWN_MARK "1:"
#define SMART_OWN_MORE "#RWSMART+"
/* The joined conditions with their end, and a key's values, at most; the
   editor makes no more. */
#define SMART_OWN_LINE_MAX   4096
#define SMART_OWN_VALUES_MAX 64
struct fw;
/* True if file is one of this version, by its head. With out, "#EXTM3U" and
   its conditions are written there again in the firmware's lines, without a
   BOM or '\r', as lp_write_file() keeps them. Reads through a small block on
   the stack. */
bool smart_own_copy_head(const char *file, struct fw *out);
/* Which files are the iPod's own, kept in a file of them by Updating
   Library's pass over the playlists, a whole one only (lp_index_all()):
   begin; seen for each playlist with its size, time and a block for reading
   its head, true if it's one of this version, whose songs the pass then
   finds by their keys without reading its file (an index without keys, as
   an older firmware wrote, is made from its file); end, whole if the pass
   went through all. A lost file of them is made again at the next pass,
   which then isn't skipped. */
void smart_own_begin(void);
bool smart_own_seen(const char *file, long size, long time, char *buf,
                    size_t buf_size);
void smart_own_end(bool whole);
/* One of the iPod's own renamed or moved from from to to, or deleted (NULL),
   the file done: its record follows it and its songs are worked out again as
   it next opens. Nothing changes for a playlist that isn't one of them. */
void smart_own_moved(const char *from, const char *to);
/* True if file is one of them of any version, by the mark on its second
   line: no songs are added to it or removed, as it chooses them itself. */
bool smart_own_is(const char *file);
/* True if the file of them lists it, for the catalogue's mark of a smart
   one; no file but that one is read for it, once. */
bool smart_own_listed(const char *file);
/* Reads its conditions, joined, into buf of SMART_OWN_LINE_MAX bytes and
   512 more to read the file through; false if it isn't one of this version. */
bool smart_own_read(const char *file, char *buf, size_t size);
/* True if the music plays from file straight, by places in it, playing or
   paused: its conditions aren't to be edited then (smart_own_write()). */
bool smart_own_playing(const char *file);
/* The editor's Done: writes file with line's conditions, new or in place,
   chooses its songs again and writes them at once (Making Playlist if that
   takes long), records it in the file of them, and makes its Smart Mixes
   page again under the same screen if it has or is to have one
   (smart_mix_own_due()). False if it couldn't be written or the music plays
   from it by places in it. With its record unwritten, Failed is shown and
   the file kept for the next pass to record. Takes the plugin buffer once
   line is written: line may be in it. */
bool smart_own_write(const char *file, const char *line);

/* Show in Smart Mixes: one of them whose conditions have SMART_OWN_SHOWN has
   a page of its own in Smart Mixes (smart_mix.c), SMART_OWN_SHOWN_MAX at
   most, the first by name, each of SMART_OWN_SHOWN_LEAST songs or more. The
   key chooses no song; "mix=off" is as none. */
#define SMART_OWN_SHOWN       "mix=on"
#define SMART_OWN_SHOWN_MAX   8
#define SMART_OWN_SHOWN_LEAST 10
/* True if a line of conditions has SMART_OWN_SHOWN; and if it has a key by
   the clock, the date added or the last play, which chooses nothing without
   it. */
bool smart_line_shown(const char *line);
bool smart_line_dated(const char *line);
/* Counts those the file of them marks, giving each() each one's path and
   line if not NULL, read through buf of SMART_OWN_LINE_MAX bytes at least. */
int smart_own_shown(char *buf, size_t size,
                    void (*each)(const char *path, const char *line,
                                 void *data),
                    void *data);
/* How many times the file of them changed since the boot, by this
   firmware's writes or as Updating Library's check found it: whether Smart
   Mixes' pages of them may still be of it. */
unsigned smart_own_generation(void);
/* The editor's count: how many songs line's conditions choose now and their
   length in seconds, each song's numbers read from the database in memory
   through buf. The genre table read into buf is kept for the next call while
   the plugin buffer isn't handed out again (plugin_buffer_gen()) and the
   library is as then. False if it can't tell, as without the database in
   memory, or for a date added without the clock set. */
bool smart_count_songs(const char *line, char *buf, size_t size,
                       int *songs, unsigned long *seconds);
/* the bytes smart_count_songs() needs of buf for the library as it is: two
   bits an entry, about 77 KB, and 8 bytes a song of music for a limit's
   order, 512 KB at most; with less, an order takes more passes */
size_t smart_count_room(void);
/* The same choice's songs, by their database entries, into songs, at most
   max, songs not in buf: how many, -1 if it can't tell, and how many it
   chooses in all in *all if given. Of more than max without a limit, those
   written are chosen at random, each as likely, in the entries' order: a
   mix's, shuffled as it plays. LP_MAX at most. */
int smart_choose_songs(const char *line, char *buf, size_t size,
                       uint32_t *songs, int max, int *all);
/* The same choice through another room, for After an Album's Random Mix of
   a playlist's page in Smart Mixes: the room the current playlist lends
   (song_mix.c), as the plugin buffer may be Cover Flow's. Two bits an entry,
   about 77 KB, and 16 KB besides; line not in buf. Sets masks[idx] to 1 for
   each song chosen, the rest 0. How many, -1 if it can't tell, as with more
   songs than LP_MAX. Forgets what smart_count_songs() kept. */
int smart_choose_masks(const char *line, char *buf, size_t size,
                       uint8_t *masks, int entries);
/* Smart Mixes' automatic ones (smart_mix.c), through buf as above: the
   library's music by each family of the genre table but Other, each shown
   genre but a family's own row and those of Other or of no family of music,
   and each decade, by its first year. each() is called for each of least
   songs or more, in that order, with its name (none for a decade), as
   family=, genre= and years= choose them. False without the database in
   memory. */
enum { SMART_BY_FAMILY, SMART_BY_GENRE, SMART_BY_DECADE };
bool smart_library_counts(char *buf, size_t size, int least,
                          void (*each)(int by, unsigned value,
                                       const char *name, int songs,
                                       void *data),
                          void *data);
/* Smart Mixes' table (smart_mix.c), right after smart_library_counts()
   through the same buf: bit r of masks[idx] for each song of music lines[r]
   chooses, as smart_choose_songs() would, all of its songs, every entry's
   byte written; the rows have genre=, family= and years= alone. counts[r] is
   their count, -1 for one it can't choose by. Its scratch is in room, of
   smart_rows_room() bytes. False if it can't tell. */
#define SMART_ROWS_MAX 8
#define SMART_ROW_LINE 160
size_t smart_rows_room(void);
bool smart_rows_masks(char *buf, size_t size, const char *const *lines,
                      int rows, void *room, size_t room_size, uint8_t *masks,
                      int entries, int *counts);

/* Making Mix, for a mix's making (smart_mix.c): Making Playlist's screen with
   its words. begin; span, each part's share of its bar; at, how far that
   part is; end, true if it was shown, its time in health.log as what (no
   line for NULL) with the longest gap between two steps. Each span or at is
   a step: a chance to turn the Classic look's arrows and, on the UI's
   thread, a sign to the hang catcher (hang.h), which a making gives in
   bounded stretches. The CPU is boosted from each begin to its end, which
   every begin must have. A playlist worked out within it (smart_prepare())
   goes over its part. */
void smart_making_begin(void);
/* The same with no screen at all, for After an Album (after_album.c). */
void smart_making_begin_unseen(void);
void smart_making_span(int lo, int hi);
void smart_making_at(int percent);
bool smart_making_end(const char *what);
/* Shuffle Songs' and Shuffle Albums' screen (tagtree.c): smart_making_begin()
   with their own words in place of Making Mix's, a str() kept until the end,
   and a line under the bar, copied ("" or NULL for none) */
void smart_making_begin_as(const char *words, const char *line);
/* True once the making's screen shows: from then on its caller may read
   Menu. Before, the main menu is still there, and an action read over it
   would draw the theme's skin over the menu's pane. */
bool smart_making_shown(void);
/* After smart_count_songs(), from what it read, while that is kept: the
   years the library's music has, of the SMART_YEARS from
   SMART_DECADE_FIRST: bit n % 32 of years[n / 32] for the year
   SMART_DECADE_FIRST + n; all 0 once it's gone */
#define SMART_DECADE_FIRST 1800
#define SMART_YEARS        320
void smart_years(uint32_t years[SMART_YEARS / 32]);
/* After smart_count_songs(), while what it read is kept: the genre table, if
   there is one, and the scratch its calls take (genres.h), the values of a
   split too; false without it, or once that's gone. Valid until the next
   smart_count_songs() or the plugin buffer's next user. */
struct genre_table;
struct genre_work;
bool smart_genre_table(const struct genre_table **table,
                       struct genre_work **work, char **values,
                       size_t *values_size);
/* A family by the name of its own genre, the case of Latin letters aside, or
   -1; and the shown genre a name of the table is (not by its ending nor a
   word in it), or GENRE_NO_SHOWN. */
int smart_family_of(const struct genre_table *t, const char *name);
unsigned smart_shown_of(const struct genre_table *t, struct genre_work *w,
                        const char *name);
/* the room that holds genre-table.dat, as large as it may grow (28 KB in
   2.3), for smart_table_read() */
#define GENRE_TABLE_ROOM (48 * 1024)
/* Reads the genre table into data, of size, which keeps it, as genres.dat's
   maker reads it (history_build.c): false without it, too large or damaged. */
bool smart_table_read(struct genre_table *t, uint8_t *data, size_t size);

#endif /* _SMART_PLAYLISTS_H_ */
