/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by wavey@wavey.org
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

#ifndef __PLAYLIST_H__
#define __PLAYLIST_H__

#include <stdbool.h>
#include "config.h"
#include "file.h"
#include "kernel.h"
#include "metadata.h"
#include "rbpaths.h"
#include "chunk_alloc.h"

#define PLAYLIST_ATTR_QUEUED    0x01
#define PLAYLIST_ATTR_INSERTED  0x02
#define PLAYLIST_ATTR_SKIPPED   0x04
#define PLAYLIST_ATTR_RETRIEVE_ID3_ATTEMPTED   0x08
#define PLAYLIST_ATTR_RETRIEVE_ID3_SUCCEEDED   0x10

#define PLAYLIST_DISPLAY_COUNT  10

#define PLAYLIST_UNTITLED_PREFIX "Playlist "

#define PLAYLIST_FLAG_MODIFIED (1u << 0) /* playlist was manually modified */
#define PLAYLIST_FLAG_DIRPLAY  (1u << 1) /* enable directory skipping */
/* An album played as one, from Music's list of its songs, Cover Flow or a
   bookmark of one (playlist_mark_album()): Shuffle's Except Albums plays it
   in order. In the control file's F: lines with the others, which an older
   firmware keeps and ignores. */
#define PLAYLIST_FLAG_ALBUM    (1u << 2)
/* A Smart Mix (smart_mix.c): always shuffled by songs, each artist's spread,
   whatever Shuffle says; at the end of a round, except with Repeat One,
   shuffled again and played on (playlist_next()), and shuffled again as
   Shuffle changes while it plays (playlist_reorder()). In the F: lines too:
   an older firmware keeps it and plays the list to its end. */
#define PLAYLIST_FLAG_MIX      (1u << 3)
/* A show's episodes or a book's parts, the Podcasts or Audiobooks list
   (tagtree_queue_in_order()) it was started from (tagtree.c): Shuffle from an
   accessory leaves it in order, as the iPod's own Shuffle row does, on a
   thread that cannot ask the lists (playlist_reorder_asked()). In the F:
   lines too: an older firmware keeps it and ignores it. */
#define PLAYLIST_FLAG_IN_ORDER (1u << 4)

enum playlist_command {
    PLAYLIST_COMMAND_PLAYLIST,
    PLAYLIST_COMMAND_ADD,
    PLAYLIST_COMMAND_QUEUE,
    PLAYLIST_COMMAND_DELETE,
    PLAYLIST_COMMAND_SHUFFLE,
    PLAYLIST_COMMAND_UNSHUFFLE,
    PLAYLIST_COMMAND_RESET,
    PLAYLIST_COMMAND_FLAGS,
    PLAYLIST_COMMAND_COMMENT,
    PLAYLIST_COMMAND_ERROR = PLAYLIST_COMMAND_COMMENT + 1 /* Internal */
};

enum {
    PLAYLIST_PREPEND = -1,
    PLAYLIST_INSERT = -2,
    PLAYLIST_INSERT_LAST = -3,
    PLAYLIST_INSERT_FIRST = -4,
    PLAYLIST_INSERT_SHUFFLED = -5,
    PLAYLIST_REPLACE = -6,
    PLAYLIST_INSERT_LAST_SHUFFLED = -7,
    PLAYLIST_INSERT_LAST_ROTATED = -8,
    /* after the queue: right after the songs queued after the playing one,
       or right after it without any (Play Last) */
    PLAYLIST_INSERT_QUEUE_END = -9
};

struct playlist_info
{
    bool utf8;           /* playlist is in .m3u8 format             */
    bool control_created; /* has control file been created?         */
    unsigned int flags;  /* flags for misc. state */
    int  fd;             /* descriptor of the open playlist file    */
    int  control_fd;     /* descriptor of the open control file     */
    int  max_playlist_size; /* Max number of files in playlist. Mirror of
                              global_settings.max_files_in_playlist */
    unsigned long *indices; /* array of indices            */

    int  index;          /* index of current playing track          */
    int  first_index;    /* index of first song in playlist         */
    int  amount;         /* number of tracks in the index           */
    int  last_insert_pos; /* last position we inserted a track      */
    bool started;       /* has playlist been started?               */
    int last_shuffled_start; /* number of tracks when insert last
                                    shuffled command start */
    int  seed;           /* shuffle seed                            */
    int  shuffled;       /* the order now, SHUFFLE_*, whatever the setting */
    unsigned long created_tick;
    struct mutex mutex; /* mutex for control file access    */
#ifdef HAVE_DIRCACHE
    int dcfrefs_handle;
#endif
    int  dirlen;         /* Length of the path to the playlist file */
    char filename[MAX_PATH];  /* path name of m3u playlist on disk  */
    /* full path of control file (with extra room for extensions) */
    char control_filename[sizeof(PLAYLIST_CONTROL_FILE) + 8];
};

struct playlist_track_info
{
    char filename[MAX_PATH]; /* path name of mp3 file               */
    int  attr;               /* playlist attributes for track       */
    int  index;              /* index of track in playlist          */
    int  display_index;      /* index of track for display          */
};

struct playlist_insert_context {
    struct playlist_info* playlist;
    int position;
    bool queue;
    bool progress;
    bool initialized;
    int count;
    int32_t count_langid;
};

/* Exported functions only for current playlist. */
void playlist_init(void) INIT_ATTR;
void playlist_shutdown(void);
int playlist_create(const char *dir, const char *file);
/* Resolves a playlist file's line to its song's path, as a playlist loads it:
   relative to dir, the playlist's folder, Windows' separators and drive taken
   in. Returns its length, or < 0. */
ssize_t playlist_resolve_path(char *dest, size_t size, const char *line,
                              const char *dir);
/* True for a playlist line naming a Mac AppleDouble file, its last part
   "._": Finder writes one beside each song it copies, and a playlist made from
   a folder lists them too. Playlists, the copy it plays, On-The-Go, and with
   the database in RAM Play Next and Play Last skip it as a comment and leave
   it in a hand-made file; an import's own playlist leaves it out; Rockbox's
   own loader (file browser, dock, the queue without the database) plays it. */
static inline bool playlist_line_appledouble(const char *line)
{
    const char *name = line;
    for (const char *c = line; *c; c++)
    {
        if (*c == '/' || *c == '\\')
            name = c + 1;
    }
    return name[0] == '.' && name[1] == '_';
}
int playlist_create_indexed(const char *dir, const char *file,
                            const uint32_t *offsets, int count);
int playlist_create_from_index(const char *dir, const char *file, int fd,
                               int count);
#if defined(HAVE_DIRCACHE) && defined(HAVE_TC_RAMCACHE)
/* For the current playlist, made of a file of the database's songs, their
   names from the database in RAM, not the file (lp_play()). Before a
   shuffle: the places of its tracks in its file, in its order, into seeks, at
   most max; their count, or -1 if it has more than max, if one is the control
   file's or if they are not in the file's order. After it: each track named
   by its entry, entries[k] that of the track at seeks[k], -1 for none, of the
   database of commitid (tagcache_get_commitid()); nothing if that has changed
   since. An entry with PLAYLIST_ENTRY_BARE is of a line in the bare form
   (playlist_entry_form()). */
int playlist_track_seeks(uint32_t *seeks, int max);
void playlist_name_entries(const uint32_t *seeks, const int32_t *entries,
                           int count, int commitid);
/* How a playlist's line names the database's path of its song: 0 if it is
   the path, PLAYLIST_ENTRY_BARE if it is the path without its volume, that of
   the root's contents, as Playlists' files have them on the iPod
   ("/iPod_Control/..." for "/<HDD0>/iPod_Control/..."), -1 if neither. An
   entry with it names the line's very bytes. */
#define PLAYLIST_ENTRY_BARE 0x40000000
int32_t playlist_entry_form(const char *line, const char *path);
#endif
int playlist_place_of(const char *dir, const char *file, int count,
                      unsigned long seek);
int playlist_resume(void);
/* playlist_resume() without "Loading..." (LANG_WAIT) as it reads, for the end
   of a USB session: USB's screen, still up, stays as it is meanwhile. Its
   errors are reported. It reads no keys, not even its abort key: those
   pressed meanwhile wait for the next screen. */
int playlist_resume_unshown(void);
/* playlist_resume() for Resume Playback, Now Playing and the main menu's look
   for a song to resume gone over USB (root_menu.c's resume_list()). A list in
   a shuffle's order, by its control file's first sector, shows Shuffling
   Songs or Shuffling Albums while it is read and reordered from its seed,
   drawn as Making Mix's once a quarter second has passed and as long again is
   to come, cleared as the load ends. Such a load reads no keys, not even its
   abort key; the first press stays queued (the driver drops presses behind an
   unread event) and acts in the next screen. Any other list, a mix's too,
   has "Loading..." as playlist_resume(). */
int playlist_resume_playback(void);
/* playlist_resume() with nothing shown and no keys read, for the boot and
   Updating Library with nothing playing: the list in RAM before Resume
   Playback is chosen. Given up, leaving no list, on any error or once reading
   the control file and the playlist's file has taken 5 s. The orders the
   control file asks for, a sort, a shuffle or one by albums, are outside that
   limit: each runs to its end, as for Resume Playback. True if loaded. */
bool playlist_preload(void);
/* True while playlist_preload() reads the list, on the UI thread: its songs
   so far are a part of it, and none are left if it is given up. */
bool playlist_preload_running(void);
/* The boot's preload: owed by its Updating Library rather than run under the
   logo, so the first screen comes first. Run by playlist_preload_idle() as the
   main menu itself, not a menu opened from it, waits for its keys
   (get_action()), given up as soon as a key or an event waits, which is then
   answered, and tried again later, 4 tries in all; or at once by
   playlist_preload_now(), as for Now Playing as the boot's first screen. No
   longer owed once the list is in RAM (playlist_resumed()), however it got
   there, or music plays. Resume Playback or Now Playing chosen meanwhile load
   it themselves, as with no preload: "Loading..." (LANG_WAIT) over the menu
   until the song starts, the abort hint (LANG_OFF_ABORT) only once one read
   of the control file takes over half a second; a list in a shuffle's order
   has the Shuffling screen instead (playlist_resume_playback()). */
void playlist_preload_later(void);
void playlist_preload_idle(void);
void playlist_preload_now(void);
/* True if the current playlist is what playlist_resume() would read now: as
   it or playlist_preload() read it, with no change made through the
   playlist's functions since, and none since that load began to what it was
   made of: no file outside ROCKBOX_DIR and no playlist or control file in it
   opened to be written, made, removed or renamed (file_change_note()), no
   setting changed, the database the same. Any of them, or a doubt, and it is
   false from then on; nothing is read from the disk to tell. */
bool playlist_resumed(void);
/* What it was read from may have changed in a way those do not tell: a
   library update, USB, a plugin. */
void playlist_resume_forget(void);
/* Shuffles a new playlist by the setting: by albums with Albums, else by
   songs, each artist's spread out (with Except Albums, only a list
   playlist_shuffles() takes). */
int playlist_shuffle(int random_seed, int start_index);
/* The same, by songs spread out or not: an old bookmark (bookmark.c,
   BM_SPREAD) plays its songs in the order they had. */
int playlist_shuffle_ex(int random_seed, int start_index, bool spread);
/* True if the setting shuffles a list as it starts: Songs and Albums any,
   Except Albums one that is not an album played as one (album). */
bool playlist_shuffles(bool album);
/* Marks the current playlist, just made or kept to play, as an album played
   as one or not (PLAYLIST_FLAG_ALBUM), before it starts: for Shuffle changed
   as it plays, and after a resume. */
void playlist_mark_album(bool album);
/* Marks the current playlist, just made, as a Smart Mix or not
   (PLAYLIST_FLAG_MIX), before it starts; and tells whether it is one. */
void playlist_mark_mix(bool mix);
bool playlist_is_mix(void);
/* Marks the current playlist, just made, as a show's or a book's own list or
   not (PLAYLIST_FLAG_IN_ORDER), before it starts. */
void playlist_mark_in_order(bool in_order);
/* Shuffles a mix's songs, each artist's spread out, whatever Shuffle says:
   with start_index >= 0 that song first, whatever Play Selected says, as a mix
   remade at a resume keeps its song. Returns its place now. */
int playlist_shuffle_mix(int random_seed, int start_index);

/* A mix made from a song while music may play (song_mix.c), outside the
   playlist's lock except for the moments below. Lends the room the current
   playlist keeps for its shuffles, 12 bytes per song it can hold, its size
   in *size: meanwhile no shuffle spreads its artists and no file reference is
   kept, the audio thread's too. NULL if there is none or it is lent. Given
   back on the screen's thread, whatever it holds: the references are found
   again. */
void *playlist_room_lend(size_t *size);
void playlist_room_return(void *room);
/* The current playlist's room: its bytes; and remade for slots tracks, as
   the library's rooms are replanned with no music (tagcache_rooms_plan()),
   keeping its tracks. False if it is lent or holds more, or for want of
   memory, the room then unchanged. */
size_t playlist_room_bytes(void);
bool playlist_room_resize(int slots);
/* The order a mix of a file's count songs gets, as a shuffle by songs of a
   playlist of them gives it from seed, its artists spread, which the order's
   line then replays. order: the songs' places in the file, in its order, put
   in the mix's; keys_room: 8 bytes a song, their entries at its start, -1 for
   one not known. Its round begins at the song at *song in the file, or with
   after right after it; without song, where the order begins. Returns the
   round's first place, -1 if that song is not one of them; *spread whether it
   was spread ("R"). In the lent room. */
int playlist_mix_order(unsigned long *order, void *keys_room, int count,
                       unsigned int seed, const unsigned long *song,
                       bool after, bool *spread);
/* The playing song as it is now: to tell one still playing as it was. */
struct playlist_stamp {
    unsigned long created;
    unsigned int starts;
    int seed, index, amount;
};
void playlist_stamp_take(struct playlist_stamp *stamp);
/* Makes the current playlist the mix of the file at path, its songs in order
   (playlist_mix_order()), of the seed it was ordered by, the round's first
   place there and playing from it, marked a mix: as a new list, not started;
   or, with playing, only while the playing song is as it was then, which
   plays on from its place in the mix, the songs after it reloaded. Returns
   the first place; PLAYLIST_SWAP_MOVED if it is not as it was, or
   PLAYLIST_SWAP_FAILED if the file cannot be read, nothing changed then. The
   lock is held for the change itself, not for the file's read. */
#define PLAYLIST_SWAP_FAILED (-1)
#define PLAYLIST_SWAP_MOVED  (-2)
int playlist_swap_mix(const char *path, const unsigned long *order, int count,
                      unsigned int seed, int first, bool spread,
                      const struct playlist_stamp *playing);
/* Returns the order a Shuffle mode gives the current playlist: SHUFFLE_OFF,
   _SONGS or _ALBUMS, Except Albums as Off for an album played as one, else as
   Songs; a Smart Mix's Songs, whatever the mode. */
int playlist_shuffle_order(int mode);
/* Returns Shuffle as shown beside the music: the setting, for a show's or a
   book's own list too, and for a mix (PLAYLIST_FLAG_MIX: Smart Mixes', Start
   Mix's, After an Album's), though it plays shuffled whatever the setting.
   Except Albums is Off while an album played as one plays or is paused, else
   Songs. */
int playlist_shuffle_shown(void);
/* Puts the playing list in the order a Shuffle mode gives it
   (playlist_shuffle_order()), keeping the playing track: sorted, its songs
   shuffled or its albums; a Smart Mix's songs shuffled again, whatever the
   mode. */
void playlist_reorder(int mode);
/* Shuffle set to mode by an accessory, on its own thread: puts the list in
   the order mode gives it, as the iPod's own Shuffle row does
   (shuffle_playlist_callback()), only while it plays or is paused, once
   started, and a show's or a book's own (PLAYLIST_FLAG_IN_ORDER) only to sort
   it; one already in that order stays, a Smart Mix too unless mix_again
   (iAP2's Random Play reshuffles a mix, as that row does). Checked under the
   playlist's lock: a reorder half done on another thread, its order passing
   through Off, is waited for. */
void playlist_reorder_asked(int mode, bool mix_again);
/* With the music stopped and the playlist just resumed, all its names to be
   read: if the track to resume is gone, as over USB, the next one still there
   instead, from its start; with none of its files left, the playlist is let
   go, nothing to resume. If a name is not read, nothing changes. */
void playlist_check_resume(void);
/* True once, after it, if the track to resume when USB came is gone since. */
bool playlist_resume_gone(void);
unsigned int playlist_get_filename_crc32(struct playlist_info *playlist,
                                         int index);
void playlist_resume_track(int start_index, unsigned int crc,
                           unsigned long elapsed, unsigned long offset);
unsigned int playlist_start_count(void);
void playlist_start(int start_index, unsigned long elapsed,
                    unsigned long offset);
/* The two above with the music paused at the place from the start
   (audio_play_paused()), for it stopped: nothing sounds until it resumes. */
void playlist_resume_track_paused(int start_index, unsigned int crc,
                                  unsigned long elapsed, unsigned long offset);
void playlist_start_paused(int start_index, unsigned long elapsed,
                           unsigned long offset);
bool playlist_check(int steps);
const char *playlist_peek(int steps, char* buf, size_t buf_size);
const char *playlist_peek_skip(int steps, char *buf, size_t buf_size);
int playlist_next(int steps);
bool playlist_next_dir(int direction);
int playlist_get_resume_info(int *resume_index);
int playlist_update_resume_info(const struct mp3entry* id3);
/* Returns the file of the track to resume, as the status keeps it, or NULL:
   none to resume, none kept, or one that is not the resume point's by its
   crc32. */
const char *playlist_resume_file(void);
int playlist_get_display_index(void);
int playlist_amount(void);
void playlist_set_last_shuffled_start(void);
struct playlist_info *playlist_get_current(void);
bool playlist_dynamic_only(void);
/* Up Next's: the songs queued right after the playing one; its Clear Queue
   removes them all, returning the number gone or -1. */
int playlist_queue_count(void);
int playlist_queue_clear(void);
/* Play Next and Play Last (onplay.c, Cover Flow): whether songs can be queued
   now; before queueing, the list to queue into in RAM, false for none; after,
   the resume point kept with the music stopped. */
bool playlist_queue_possible(void);
bool playlist_queue_prepare(void);
void playlist_queue_done(void);
/* playback.c's, after playlist_next(): what the queue did that the buffered
   tracks do not know of. PLAYLIST_QUEUE_LEFT: queued songs left the list,
   played past or moved, so any track buffered before the playing one may not
   be the list's song, however far back: it stays until playback drops the
   tracks before the playing one (playlist_queue_buffer_cleared(), at each
   track_list_clear()) or music starts. PLAYLIST_QUEUE_MOVED: the queue moved
   as the index went back, the tracks buffered after the playing one out of
   the list's order; cleared as it is asked. */
#define PLAYLIST_QUEUE_LEFT  0x1
#define PLAYLIST_QUEUE_MOVED 0x2
int playlist_queue_changes(void);
void playlist_queue_buffer_cleared(void);
/* playback.c's: the path of the song the list goes on from to the one steps
   away, past the songs queued before it and those passed over or skipped;
   NULL if no queued song is crossed on the way. */
const char *playlist_peek_past_queue(int steps, char *buf, size_t buf_size);

/* Exported functions for all playlists.  Pass NULL for playlist_info
   structure to work with current playlist. */
size_t playlist_get_index_bufsz(size_t max_sz);
struct playlist_info* playlist_load(const char* dir, const char* file,
                                    void* index_buffer, int index_buffer_size,
                                    void* temp_buffer, int temp_buffer_size);
int playlist_set_current(struct playlist_info* playlist);
void playlist_close(struct playlist_info* playlist);
void playlist_sync(struct playlist_info* playlist);
int playlist_insert_track(struct playlist_info* playlist, const char *filename,
                          int position, bool queue, bool sync);
int playlist_insert_context_create(struct playlist_info* playlist,
                                   struct playlist_insert_context *context,
                                   int position, bool queue, bool progress);
int playlist_insert_context_add(struct playlist_insert_context *context,
                                const char *filename);
void playlist_insert_context_release(struct playlist_insert_context *context);
int playlist_insert_directory(struct playlist_info* playlist,
                              const char *dirname, int position, bool queue,
                              bool recurse, struct playlist_insert_context *context);
int playlist_insert_playlist(struct playlist_info* playlist, const char *filename,
                             int position, bool queue);
bool playlist_entries_iterate(const char *filename,
                              struct playlist_insert_context *pl_context,
                              bool (*action_cb)(const char *file_name));
void playlist_skip_entry(struct playlist_info *playlist, int steps);
/* Whether the current playlist's entry steps from the playing one may be
   passed over, as an episode already played: false for one inserted or
   queued by hand, which plays as asked. With mark, it is: skipped from then
   on as a skipped one, shown as any row, and played when chosen. */
bool playlist_pass_entry(int steps, bool mark);
int playlist_delete(struct playlist_info* playlist, int index);
int playlist_move(struct playlist_info* playlist, int index, int new_index);
int playlist_randomise(struct playlist_info* playlist, unsigned int seed,
                       bool start_current);
int playlist_randomise_albums(struct playlist_info* playlist, unsigned int seed,
                              bool start_current);
int playlist_sort(struct playlist_info* playlist, bool start_current);
bool playlist_modified(const struct playlist_info* playlist);
void playlist_set_modified(struct playlist_info* playlist, bool modified);
bool playlist_allow_dirplay(const struct playlist_info* playlist);
int playlist_get_first_index(const struct playlist_info* playlist);
int playlist_get_seed(const struct playlist_info* playlist);
/* True if the current playlist is shuffled by songs, each artist's spread
   out. */
bool playlist_spread(void);
int playlist_amount_ex(const struct playlist_info* playlist);
char *playlist_name(const struct playlist_info* playlist, char *buf,
                    int buf_size);
char *playlist_get_name(const struct playlist_info* playlist, char *buf,
                        int buf_size);
int playlist_get_track_info(struct playlist_info* playlist, int index,
                            struct playlist_track_info* info);
/* The tracks' names found since boot, of any playlist, for any thread and
   caller, as playlist.c's get_track_filename() finds them: by the database in
   RAM (an entry's mark: lp_play()'s, or a Music list's from its index), by the
   dircache, and read from the playlist's or the control file. The difference
   of two readings is a caller's own plus what other threads looked up while
   it waited on file reads: the audio thread's songs ahead, iAP's, and the
   dircache scan (playlist.c), which for a list of up to DC_SCAN_MAX (500)
   songs can read hundreds of names from the file; it leaves a longer list
   alone. file_reads counts the reads of the files for those: one per name,
   or one for several read ahead (playlist_read_ahead()). */
struct playlist_names_found {
    unsigned long by_entry;
    unsigned long by_dircache;
    unsigned long from_file;
    unsigned long file_reads;
};
void playlist_get_names_found(struct playlist_names_found *found);
/* For Up Next's window: reads ahead, in few reads, into buf of size bytes
   (267 per song, then 4 to 32 KB for the reads), the lines of the current
   playlist's file for count songs from first (as playlist_get_display_index()
   counts, from 0) whose names neither the database in RAM nor the dircache
   has, so their names come from there rather than a line at a time. Returns
   the bytes read; 0 without the room or the file, the names then read a line
   at a time. Until playlist_read_ahead_end(), which must come before buf is
   anyone else's. */
size_t playlist_read_ahead(int first, int count, char *buf, size_t size);
/* Returns the most songs whose lines size bytes hold so, with room for the
   largest reads. */
int playlist_read_ahead_fit(size_t size);
void playlist_read_ahead_end(void);
int playlist_save(struct playlist_info* playlist, char *filename);
int playlist_directory_tracksearch(const char* dirname, bool recurse,
                                   int (*callback)(char*, void*),
                                   void* context);
int playlist_remove_all_tracks(struct playlist_info *playlist);

#endif /* __PLAYLIST_H__ */
