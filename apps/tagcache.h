/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2005 by Miika Pekkarinen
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
#ifdef HAVE_TAGCACHE
#ifndef _TAGCACHE_H
#define _TAGCACHE_H

#include "config.h"
#include "system.h"
#include "metadata.h"
#include "settings.h"

/**
 Note: When adding new tags, make sure to update tags_str in tagcache.c and
 to raise TAGCACHE_FORMAT there; the statistics keep their places.
 */
enum tag_type { tag_artist = 0, tag_album, tag_genre, tag_title,
    tag_filename, tag_composer, tag_comment, tag_albumartist, tag_grouping, tag_year,
    tag_discnumber, tag_tracknumber, tag_virt_canonicalartist, tag_bitrate, tag_length,
    tag_playcount, tag_rating, tag_playtime, tag_lastplayed, tag_commitid, tag_mtime,
    tag_lastelapsed, tag_lastoffset,
    tag_date,      /* of release: yyyymmdd, yyyymm00 for a month alone, 0 for
                      none; its year is tag_year's */
    tag_dateadded, /* local seconds, as tag_lastplayed's times; 0 unknown */
    /* Real tags end here, count them. */
    TAG_COUNT,
    /* Virtual tags */
    tag_virt_basename=TAG_COUNT,
    tag_virt_length_min, tag_virt_length_sec,
    tag_virt_playtime_min, tag_virt_playtime_sec,
    tag_virt_entryage, tag_virt_autoscore,
    tag_virt_kind, /* 1 for a podcast, 2 for an audiobook, from iTunesDB */
    /* The song's album is a compilation: 1 the album of its name and album
       artist, 2 one of a name's compilations without an album artist, which
       are one album. */
    tag_virt_compilation,
    TAG_COUNT_ALL};

/* How many entries to fetch to the seek table at once while searching. */
#define SEEK_LIST_SIZE 32

#define TAGCACHE_MAX_FILTERS 4
#define TAGCACHE_MAX_CLAUSES 32

/* Tag to be used on untagged files. */
#define UNTAGGED "<Untagged>"
/* Maximum length of a single tag. */
#define TAG_MAXLEN (MAX_PATH*2)
/* buffer size for all the (stack allocated & static) buffers handling tc data */
#define TAGCACHE_BUFSZ (TAG_MAXLEN+32)

/* Numeric tags (we can use these tags with conditional clauses). */
#define TAG_BIT(tag) ((uint64_t)1 << (tag))
#define TAGCACHE_NUMERIC_TAGS (TAG_BIT(tag_year) | TAG_BIT(tag_discnumber) | \
    TAG_BIT(tag_tracknumber) | TAG_BIT(tag_length) | TAG_BIT(tag_bitrate) | \
    TAG_BIT(tag_playcount) | TAG_BIT(tag_rating) | TAG_BIT(tag_playtime) | \
    TAG_BIT(tag_lastplayed) | TAG_BIT(tag_commitid) | TAG_BIT(tag_mtime) | \
    TAG_BIT(tag_lastelapsed) | TAG_BIT(tag_lastoffset) | TAG_BIT(tag_date) | \
    TAG_BIT(tag_dateadded) | \
    TAG_BIT(tag_virt_length_min) | TAG_BIT(tag_virt_length_sec) | \
    TAG_BIT(tag_virt_playtime_min) | TAG_BIT(tag_virt_playtime_sec) | \
    TAG_BIT(tag_virt_entryage) | TAG_BIT(tag_virt_autoscore) | \
    TAG_BIT(tag_virt_kind) | TAG_BIT(tag_virt_compilation))

/* False for any number past the masks, as tagtree's menus over 100. */
#define TAGCACHE_TAG_IN(mask, tag) \
    ((unsigned)(tag) < 64 && (((mask) >> (tag)) & 1))
#define TAGCACHE_IS_NUMERIC(tag) TAGCACHE_TAG_IN(TAGCACHE_NUMERIC_TAGS, tag)

/* Tags whose files the commit sorts (sortkey.h): an entry's seek in one is its
   place in that order. */
#define TAGCACHE_SORTED_TAGS (TAG_BIT(tag_artist) | TAG_BIT(tag_album) | \
    TAG_BIT(tag_genre) | TAG_BIT(tag_composer) | TAG_BIT(tag_comment) | \
    TAG_BIT(tag_albumartist) | TAG_BIT(tag_grouping) | TAG_BIT(tag_title) | \
    TAG_BIT(tag_virt_canonicalartist))
#define TAGCACHE_IS_SORTED(tag) TAGCACHE_TAG_IN(TAGCACHE_SORTED_TAGS, tag)

enum clause { clause_none, clause_is, clause_is_not, clause_gt, clause_gteq,
    clause_lt, clause_lteq, clause_contains, clause_not_contains, 
    clause_begins_with, clause_not_begins_with, clause_ends_with, clause_not_ends_with, 
	clause_oneof, clause_begins_oneof, clause_ends_oneof, clause_contains_oneof, 
	clause_not_oneof, clause_not_begins_oneof, clause_not_ends_oneof, clause_not_contains_oneof,
    clause_logical_or };

struct tagcache_stat {
    char db_path[MAX_PATHNAME+1];  /* Path to DB root directory */

    bool initialized;        /* Is tagcache currently busy? */
    bool readyvalid;         /* Has tagcache ready status been ascertained */
    bool ready;              /* Is tagcache ready to be used? */
    bool ramcache;           /* Is tagcache loaded in ram? */
    bool commit_delayed;     /* Has commit been delayed until next reboot? */
    bool econ;               /* Is endianess correction enabled? */
    volatile bool syncscreen;/* Synchronous operation with debug screen? */
    volatile const char 
        *curentry;           /* Path of the current entry being scanned. */

    int  commit_step;        /* Commit progress */
    int  ramcache_allocated; /* Has ram been allocated for ramcache? */
    int  ramcache_used;      /* How much ram has been really used */
    int  progress;           /* Current progress of disk scan */
    int  processed_entries;  /* Scanned disk entries so far */
    int  total_entries;      /* Total entries in tagcache */
    int  queue_length;       /* Command queue length */

    //const char *uimessage;   /* Pending error message. Implement soon. */
};

enum source_type {source_constant, 
                  source_runtime, 
                  source_current_path /* dont add items after this.
                                       it is used as an index 
                                       into id3_to_search_mapping */
                 };

struct tagcache_search_clause
{
    int tag;
    int type;
    bool numeric;
    int source;
    long numeric_data;
    char *str;
};

struct tagcache_seeklist_entry {
    int32_t seek;
    int32_t flag;
    int32_t idx_id;
};

struct tagcache_search {
    /* For internal use only. */
    int fd, masterfd;
    int idxfd[TAG_COUNT];
    struct tagcache_seeklist_entry seeklist[SEEK_LIST_SIZE];
    int seek_list_count;
    int32_t filter_tag[TAGCACHE_MAX_FILTERS];
    int32_t filter_seek[TAGCACHE_MAX_FILTERS];
    int filter_count;
    struct tagcache_search_clause *clause[TAGCACHE_MAX_CLAUSES];
    int clause_count;
    int list_position;
    int seek_pos;
    long position;
    int entry_count;
    bool valid;
    bool initialized;
    uint32_t *unique_list;
    int unique_list_capacity; /* < 0: the bits' bytes (set_uniqbits()) */
    int unique_list_count;    /* with bits, the window's first seek */
    /* Told of each song that matches, before its name is passed over as found
       already, with the database's memory held still, so it doesn't wait for
       anything. */
    void (*match)(const int32_t *tag_seek, void *data);
    void *match_data;

    /* Exported variables. */
    bool ramsearch;      /* Is ram copy of the tagcache being used. */
    bool ramresult;      /* False if result is not static, and must be copied.
                            Currently always false since ramresult buffer is
                            movable */
    int type;            /* The tag type to be searched. Only nonvirtual tags */
    char *result;        /* The result data for all tags. */
    int result_len;      /* Length of the result including \0 */
    int32_t result_seek; /* Current position in the tag data. */
    int32_t idx_id;      /* Entry number in the master index. */
};

#ifdef __PCTOOL__
void tagcache_reverse_scan(void);
/* call this directly instead of tagcache_build in order to not pull
 * on global_settings */
void do_tagcache_build(const char *path[]);
#endif

const char* tagcache_tag_to_str(int tag);

bool tagcache_find_index(struct tagcache_search *tcs, const char *filename);
bool tagcache_check_clauses(struct tagcache_search *tcs,
                            struct tagcache_search_clause **clause, int count);
bool tagcache_search(struct tagcache_search *tcs, int tag);
/* For this search only, as tagcache_search() clears it. */
void tagcache_search_set_match(struct tagcache_search *tcs,
                               void (*match)(const int32_t *tag_seek, void *data),
                               void *data);
void tagcache_search_set_uniqbuf(struct tagcache_search *tcs,
                                 void *buffer, long length);
/* As set_uniqbuf(), for a unique tag: the names given are kept in buffer as a
   bit for each 8 bytes of the tag's file, length bytes of them for the
   64 * length bytes from the seek from; for a numeric tag, a bit for each
   value from from. A name outside those is given each time, as its
   result_seek tells. */
void tagcache_search_set_uniqbits(struct tagcache_search *tcs,
                                  void *buffer, long length, int32_t from);
/* The database entry of the song the last name was given for, in a search
   with a filter or a clause, or of a numeric tag; -1 in another. */
int32_t tagcache_search_song(const struct tagcache_search *tcs);
/* tagcache_search_pass()'s count of the songs that give a name first, in the
   database's order. */
struct tagcache_pass {
    int32_t first;   /* the entry the marks begin at */
    uint32_t before; /* those before it */
    uint32_t marked; /* those marked */
    uint32_t after;  /* those past the marks */
    int32_t then;    /* the first of those past them; INT32_MAX before any */
    bool more;       /* a name past the window met */
    int32_t next;    /* the first of those, the next window's start */
};
/* Walks a new search with a filter or a clause, or of a numeric tag, over one
   window of its names: those from the seek (a numeric tag's value) from on,
   for 64 * length bytes of the tag's file (8 * length values), each given
   once by bits. Each song that gives one of them first, except a name equal
   to skip, is counted in p and marked in marks, a bit each from the entry
   p->first for 8 * marks_length entries. The windows' walks one after
   another, each from the last's p->next while p->more, give each name's
   first song once, as one walk with tagcache_search_set_uniqbits() gives the
   names, without a limit on how far apart they are. buf and size are as
   tagcache_get_next()'s. */
void tagcache_search_pass(struct tagcache_search *tcs, void *bits,
                          long length, int32_t from, uint8_t *marks,
                          long marks_length, const char *skip,
                          char *buf, long size, struct tagcache_pass *p);
/* The span of the bits that give each name once, for a search with its
   filters and clauses added: 0 if it gives each once itself (a unique tag
   without a filter or clause, or a tag of songs); the file's size, which its
   seeks are below, for a unique tag that walks the songs; -1 for a numeric
   tag's values, or where the size can't be told. */
int32_t tagcache_search_span(const struct tagcache_search *tcs);
bool tagcache_search_add_filter(struct tagcache_search *tcs,
                                int tag, int seek);
bool tagcache_search_add_clause(struct tagcache_search *tcs,
                                struct tagcache_search_clause *clause);
bool tagcache_get_next(struct tagcache_search *tcs, char *buf, long size);
bool tagcache_retrieve(struct tagcache_search *tcs, int idxid, 
                       int tag, char *buf, long size);
void tagcache_search_finish(struct tagcache_search *tcs);
/* Holds commits off, as an open search does, for a pass that yields: a commit
   waits for the holds before it begins and before it takes the database's
   memory. Waits out a commit's main part; false, nothing held, without a
   database. For one thread's pass of a second or two at most, let go on every
   way out of it; nests as searches do. Not across a wait for the database's
   thread, nor around a power-off, which waits for the holds
   (tagcache_prepare_shutdown()). */
bool tagcache_hold(void);
void tagcache_release(void);
/* Whether a search or a hold would wait now, a commit reading or writing the
   database: for a thread that must answer at once, as an accessory's requests
   over USB are, to answer that it is busy instead. Nothing is waited for; a
   commit may still begin right after. */
bool tagcache_search_would_wait(void);
/* Whether a commit holds nearly all free memory: from just before it takes it
   until it lets it go. Music can't start from stopped then, for want of its
   buffer; a start is turned away meanwhile, with its own answer where it has
   one. */
bool tagcache_commit_holds_memory(void);
long tagcache_get_numeric(const struct tagcache_search *tcs, int tag);
/* For a file of iTunesDB's whose own tags are empty. */
bool tagcache_fill_text(struct mp3entry *id3, const char *filename);
/* The cover of a file's album, by the database's tags of it. */
struct itunesdb_art;
bool tagcache_find_album_art(const char *filename, struct itunesdb_art *art);
/* Sets a song's tag_date and year from a tag's text, or NULL: year in as its
   parser took it, and out. */
void tagcache_song_date(long *year, long *date, const char *text);
/* Writes a tag_date as "yyyy-mm-dd", or "yyyy-mm" for a month alone. */
void tagcache_date_text(char *buf, size_t size, long date);
long tagcache_increase_serial(void);
bool tagcache_import_changelog(void);
/* Entries in the database, -1 until known. */
int tagcache_get_song_count(void);
int tagcache_get_tag_count(int tag);
/* Where the import after a sync is, for showing its progress: done of total
   of each phase's bar. */
enum {
    TAGCACHE_IMPORT_NONE = 0, /* none, or done */
    TAGCACHE_IMPORT_READING,  /* iTunesDB */
    TAGCACHE_IMPORT_SCANNING, /* the files, about total of them, each
                                 counted once read */
    TAGCACHE_IMPORT_SAVING,   /* the commit: done of total of its steps */
    TAGCACHE_IMPORT_LOADING,  /* into memory, and the file references: in
                                 per mille */
    TAGCACHE_IMPORT_COUNTS,   /* ratings and play counts, then Finder's
                                 songs looked for and the history's
                                 snapshot */
    TAGCACHE_IMPORT_COVERS,   /* Cover Flow's slides, done of total */
    TAGCACHE_IMPORT_SLIDES,   /* only those, without a sync */
    TAGCACHE_IMPORT_CHECKING, /* the songs outside Finder's folder, without
                                 a sync: in the units of its work */
    TAGCACHE_IMPORT_PLAYLISTS, /* Finder's playlists alone, after an update
                                  (itunesdb_playlists_due()) */
    TAGCACHE_IMPORT_PLAYS,    /* Listening History's plays put to their songs
                                 before a sync's import (history_build.h) */
    TAGCACHE_IMPORT_HISTORY,  /* its report made, when its screen asks:
                                 done of total steps */
};
int tagcache_get_import(int *done, int *total);
/* The step of the import under way, for Updating Library's screen, each step
   with a bar of its own from none: done of total of that bar. A phase above
   may be several steps, as the counts' are (TAGCACHE_STEP_COUNTS, _SYNCED,
   _HISTORY), and a step may come in several phases, as _SYNCED after the
   counts or in the check. With whole_check, the check of the songs outside
   Finder's folder after an import or the boot's own work is one step and one
   bar, its commit, load and look at Finder's songs in it. */
enum {
    TAGCACHE_STEP_NONE = 0,
    TAGCACHE_STEP_PLAYS,      /* Listening History's plays: no count */
    TAGCACHE_STEP_READING,    /* iTunesDB */
    TAGCACHE_STEP_PLAYLISTS,  /* Finder's playlists made again at a boot */
    TAGCACHE_STEP_SCANNING,   /* the sync's scan, and its look at the files
                                 before (no count) */
    TAGCACHE_STEP_SIDELOADED, /* the check of the songs outside Finder's
                                 folder */
    TAGCACHE_STEP_SAVING,     /* the commit */
    TAGCACHE_STEP_LOADING,    /* the load into memory, and a sync's pass
                                 over the files gone after it */
    TAGCACHE_STEP_COUNTS,     /* Finder's counts and ratings */
    TAGCACHE_STEP_SYNCED,     /* Finder's songs given their files, those gone
                                 removed */
    TAGCACHE_STEP_HISTORY,    /* Listening History's snapshot: no count */
    TAGCACHE_STEP_SLIDES,     /* Cover Flow's slides */
    TAGCACHE_STEP_OTHER,      /* Listening History's report, its own screen */
};
int tagcache_get_step(int *done, int *total, bool whole_check);
/* What the import under way began as, for Updating Library's count of its
   steps: a sync's (also the rebuild of a database that couldn't be read),
   Rebuild Synced Covers' pass, the check of the songs outside Finder's folder
   after a boot or USB, or another (a sort, an older firmware's notes). Kept
   until the phase goes back to none. */
enum {
    TAGCACHE_IMPORT_OTHER = 0,
    TAGCACHE_IMPORT_SYNC,
    TAGCACHE_IMPORT_COVERS_PASS,
    TAGCACHE_IMPORT_CHECK,
};
int tagcache_import_kind(void);
/* Whether an import or a check after USB, or a commit, was left for want of
   room on the disk since the last call. */
bool tagcache_take_no_space(void);
/* KB the library's caches, as the covers, leave free: what the next import of
   the library needs, so that they don't take its room. */
unsigned long tagcache_caches_floor_kb(void);
/* During a restore, the old counts of Finder's songs are this iTunesDB's. */
bool tagcache_restore_finder(void);
/* A database of another format built again, until its import is done. */
bool tagcache_restoring(void);
/* main() has taken the boot's memory: a commit may have the rest. */
void tagcache_boot_done(void);
/* What a boot does after a sync, and USB after its session, as Rockbox's own
   USB mode doesn't reboot: an import if iTunesDB changed, or if there is no
   database, no scan's file waits and no music plays, else the check of the
   songs outside Finder's folder, as copied there by hand. True when either
   begins, which tagcache_get_import() then follows, or when the check is
   skipped as nothing it reads changed, the caller then going on as after one
   (show_library_update()). Called once the computer has let go of the disk. */
bool tagcache_check_sync(void);
/* Music's Yes to building a database it found none of, or none it could
   read: the import as after a sync, the old files removed first, which
   tagcache_get_import() follows. False with another import under way or
   music playing, which the caller stops first. */
bool tagcache_import_anew(void);
/* After a USB session, before that check: Cover Flow's slides a making left
   to finish, as USB stopping one leaves, begun under their own phase. True if
   so, and the check then follows on the same screen. */
bool tagcache_slides_after_usb(void);
/* Whether USB stopped the database's work, as an import, since
   tagcache_check_sync() last began: what a connection over before the UI read
   it owes the library (misc.c), as a session's check takes it in again. */
bool tagcache_usb_stopped_work(void);
/* Whether the menu language's alphabets come first otherwise than the
   database's, and it can be sorted again now; else the next boot or Updating
   Library sorts it. tagcache_resort_for_language() begins that sort, as
   tagcache_check_sync() begins an import. */
bool tagcache_language_resort_due(void);
bool tagcache_resort_for_language(void);
/* The same for Settings > Use Sort Fields, set otherwise than the database was
   sorted with: the sort for either goes by both. */
bool tagcache_sort_fields_resort_due(void);
bool tagcache_resort_for_sort_fields(void);
bool tagcache_covers_can_change(void);
bool tagcache_covers_changing(void);
void tagcache_covers_changed(bool changed);
/* The sum of the images outside Finder's folder by the last check after USB
   that went through: false without one. */
bool tagcache_outside_images(uint32_t *sum);
bool tagcache_create_changelog(struct tagcache_search *tcs);
struct tagcache_runtime {
    long playcount;
    long rating;      /* 0..10 */
    long lastplayed;  /* a serial number, or the time of the play */
    long playtime;    /* ms, of all its plays */
    long commitid;    /* of the commit that added it */
    long lastelapsed; /* where it was left: ms */
    long lastoffset;  /* and the file's byte */
    long dateadded;   /* tag_dateadded */
    long date;        /* tag_date, of release */
    long year;        /* and its year, tag_year */
};
/* Calls update() with the filename and runtime values of every entry in one
   pass, for imports too big to look each file up: written back if it returns
   more than 0 and they changed, the entry removed if less than 0. False if an
   entry's counts couldn't be written or it couldn't be removed: the import is
   then done again, rather than noted as done with the disk's old counts and
   ratings, or with a song whose file is gone back after a reboot. */
bool tagcache_update_runtime(int (*update)(const char *filename,
                                           struct tagcache_runtime *rt,
                                           void *data),
                             void *data);
/* The last pass's entries above: given to update(), written back changed, and
   removed; for health.log. */
void tagcache_update_runtime_counts(long *looked, long *set, long *removed);
/* Reading only, as tagcache_update_runtime() whose update() returns 0: calls
   seen() with the path hash (itunesdb_path_hash()) and runtime values of
   every entry, in the order of the hashes, from the table of names in memory,
   with no path read or hashed. False, nothing seen, unless the database and
   all its paths are in memory and no two names share a hash: the caller then
   makes the pass above. */
bool tagcache_runtime_by_hash(void (*seen)(uint64_t hash,
                                           const struct tagcache_runtime *rt,
                                           void *data),
                              void *data);
/* The import's pass for the plays and ratings offered to Finder and not yet
   taken begins (going) or ends, before the counts' own pass: Updating Play
   Counts' bar gives it a part of its own (itunesdb.c's unsent_make()). */
void tagcache_counts_unsent(bool going);
/* An entry of the database as Listening History's builder reads it, on the
   database's thread (history_build.c): the path, its hash and numbers for
   every entry; its tags, "" for none, for those want() asks for. */
struct tagcache_history_entry {
    uint64_t hash;              /* itunesdb_path_hash() of path */
    long length;                /* ms */
    long year, playcount;
    long dateadded, lastplayed; /* as tag_dateadded and tag_lastplayed */
    int kind;                   /* tag_virt_kind's, from memory; else 0 */
    const char *path;
    const char *title, *artist, *album, *albumartist, *genre;
};
/* The buffer the strings are read into, the caller's. */
#define TAGCACHE_HISTORY_BUFS (6 * TAGCACHE_BUFSZ)
/* Gives every entry not deleted to want(), and to take() with its tags if
   want() says so; on the database's thread only. False if the database
   couldn't be read, or stop() said to stop: then not every entry was seen. */
bool tagcache_history_pass(bool (*want)(struct tagcache_history_entry *e,
                                        void *data),
                           void (*take)(struct tagcache_history_entry *e,
                                        void *data),
                           void *data, char *bufs, bool (*stop)(void));
/* The database's entries and commit id, from its file, on any thread, as it
   touches no state; and if strings isn't NULL, the bytes of the files of the
   strings a pass gives, the most that the pass may bring that is new. */
long tagcache_history_entries(int32_t *commitid, size_t *strings);
/* Of those entries, the ones not deleted, which a pass gives: from memory, or
   entries itself without the database there or of another count. */
long tagcache_history_live(long entries);
/* Makes Listening History's report on the database's thread. */
bool tagcache_history_request(void);
/* Counts as a commit for what's made from the database: for a pass above that
   was cut short before it could say what it had changed. */
void tagcache_raise_commitid(void);
void tagcache_update_numeric(int idx_id, int tag, long data);
/* The same for the track of an id3, by its tagcache_idx as it is when the
   change is queued: a commit during the wait for the queue may number the
   entries anew. False if it has no entry. */
bool tagcache_update_track(struct mp3entry *id3, int tag, long data);
/* Raised as a commit numbers the entries anew, leaving the deleted ones
   out: an entry's index taken before names another song. The playback's
   id3s take their new numbers at the same moment, so a tagcache_idx read
   from one with no yield since is of the numbering now. */
long tagcache_numbering(void);
/* The changes to ratings, or to play counts and last plays, since boot: as
   many as there were, for what goes by them to know it's out of date. */
long tagcache_runtime_generation(bool ratings);
int tagcache_entry_count(void);
/* At boot, after tagcache_init(): the playlist's slots, and the lists' rows
   and names' room, their settings', of entry_bytes a slot or a row (the
   library's memory plan at tagcache_rooms_plan()). */
int tagcache_playlist_room(int setting, size_t entry_bytes);
void tagcache_lists_room(int setting, size_t entry_bytes, int *rows,
                         int *names_size);
struct library_rooms {
    int playlist;   /* slots */
    int list_rows;
    int list_names; /* bytes */
};
/* Plans the rooms for the library as it is, with no music playing nor its
   buffer held: held is the bytes the rooms take now, which they give back. */
void tagcache_rooms_plan(size_t held, struct library_rooms *plan);
/* The bytes the rooms hold, as made after a plan, which is then done. */
void tagcache_rooms_made(size_t playlist, size_t lists);
/* Whether the database, its place in memory or the rooms' settings changed
   since the rooms were planned, and no import runs. */
bool tagcache_rooms_due(void);
/* Whether files are found in memory by their paths, all of them. */
bool tagcache_finds_entries(void);
/* Returns the entry of a file from memory by its path's hash, or -1, also
   without the names in memory. */
long tagcache_find_entry(const char *filename);
/* tagcache_find_entry() of a path by its itunesdb_path_hash() alone, the path
   not needed: a deleted entry is none, as there. */
long tagcache_entry_of_hash(uint64_t hash);
/* A file's album, for an order of albums that an update of the database
   leaves as it was: a hash of the album's name and its album artist's, not
   their places in the database. And the song's place in the album, by disc
   and then track, 16 bits. False for a file that isn't in the database in
   memory or has no album. */
bool tagcache_album_key(const char *path, uint32_t *album, unsigned int *order);
/* The same of an entry, for a file of them all made at Updating Library. */
struct album_key {
    uint32_t album;
    uint16_t order;
    uint16_t known;     /* 0: none, as false above */
};
/* Those of n entries from first, as tagcache_album_key() answers for each
   one's file: returns how many, fewer at the database's end, or -1 without
   the files found in memory. */
int tagcache_album_keys(int first, struct album_key *keys, int n);
/* All that those keys are made of, hashed: which entries are there, their
   albums' and album artists' places in the tags' files, discs and tracks.
   False without the files found in memory, or with two entries of one path,
   where an entry's key needn't be its file's. */
bool tagcache_album_keys_inputs(uint32_t *inputs);
/* A song's artist, for a shuffle that keeps an artist's songs apart: a hash
   of the name, which a database made again gives again. Of the file at path,
   or with path NULL of the entry idx_id (a list's index has the entries).
   From memory only. False for a file outside the database in memory, or a
   song without an artist. */
bool tagcache_artist_key(const char *path, long idx_id, uint32_t *key);
/* What smart playlists go by, of an entry. */
struct tagcache_numbers {
    long length;      /* ms */
    long playcount;
    long playtime;    /* ms, of all its plays */
    long rating;      /* 0..10 */
    long lastplayed;  /* a serial number, or the time of the play */
    int kind;         /* 0 music, 1 podcast, 2 audiobook */
};
/* Each entry's file (NULL with !names, which is quicker) and what smart
   playlists go by, read only: from memory when the database is there, with
   the changes the queue holds. */
bool tagcache_read_entries(void (*fn)(int idx_id, const char *filename,
                                      const struct tagcache_numbers *n,
                                      void *data),
                           void *data, bool names);
/* An entry's numbers as they are now, the changes queued for it too: from
   memory only, without waiting for any lock, as a skin asks each frame. */
bool tagcache_get_numbers(int idx_id, struct tagcache_numbers *n);
/* An entry's name of a string tag into buf, cut to size, as the lists show
   it: false for none, as for <Untagged>. And a numeric tag that isn't a
   virtual one, as tag_tracknumber: -1 for none. From memory only (nothing
   yields, no file is read), as tagcache_get_numbers(). */
bool tagcache_get_string(int idx_id, int tag, char *buf, size_t size);
long tagcache_get_numeric_ram(int idx_id, int tag);
/* A podcast episode as its lists mark it: started, with a place; new, not
   played and without one, by the Mac's mark until one made on the iPod, or
   for a file without that mark by its plays; else played. As it is now, with
   the changes queued, from memory only: played without the database there */
enum { EPISODE_PLAYED, EPISODE_NEW, EPISODE_STARTED };
int tagcache_episode_state(int idx_id);
/* The entry a search's match is of (tagcache_search_set_match()), -1 when the
   search isn't through the database's memory. */
int tagcache_match_entry(const int32_t *tag_seek);
/* The mark of a podcast or audiobook Finder synced, not played or played, in
   memory and in the flags (itunesdb_set_unplayed()): false for an entry
   without one. path is the entry's file. */
bool tagcache_set_unplayed(int idx_id, const char *path, bool unplayed);
/* The changes to places, plays and marks since boot, and the songs deleted
   (tagcache_delete_track()), which the lists with the episodes' states go
   by. */
long tagcache_states_generation(void);
/* An entry's kind, 0 music, 1 podcast, 2 audiobook: iTunesDB's, or for a track
   it doesn't call one, a book by .m4b or the genre Audiobook(s), a podcast by
   the genre Podcast, and outside Finder's folder by a folder Audiobooks or
   Podcasts on its path. From memory: 0 without the database there, for no
   entry, and for a path it hasn't. */
int tagcache_track_kind(int idx_id);
/* Whether the tracks' kinds are in memory: without them every kind reads 0.
   They are in the database's own memory: not while it loads, nor with Load
   to RAM off. */
bool tagcache_kinds_known(void);
/* Whether a name of a tag's file, by its place there, is of a song of music:
   an artist, an album, a genre or a composer that Music lists. Every name is
   marked as the database loads and as the kinds are made again, so a list of
   names needs no pass over the tracks. tagcache_names_marked() says whether a
   tag's names are; an unmarked one's all read true. With solo, of a song of
   music outside a compilation, as Artists lists them while Music has
   Compilations: the album artists' and the songs' artists' only, and only if
   the database's memory has room for those marks too. */
bool tagcache_names_marked(int tag, bool solo);
bool tagcache_name_has_music(int tag, int32_t seek, bool solo);
/* The songs of music marked part of a compilation, each its own mark, as
   the kinds in memory have them: 0 without them; and a hash of which they
   are and which have their album artist given, which the table of albums is
   made again by, 0 for none */
long tagcache_compilation_songs(void);
uint32_t tagcache_compilation_songs_hash(void);
/* A song's mark, and an album, its name and album artist, a compilation if
   a song of music of it has one, and merged, one of its name's, if none of
   those has its album artist given: so Music lists them, once the table of
   albums has marked the albums' songs (begin, a song each, done; gone as
   the kinds are made again), and until then by the songs' own marks */
void tagcache_compilation_albums_begin(void);
void tagcache_compilation_album_song(int idx_id, bool merged);
void tagcache_compilation_albums_done(void);
/* Whether the albums' marks are set for the kinds as they are, or there's none
   to set: else the table of albums is to be made again, which sets them. */
bool tagcache_compilation_albums_ready(void);
/* The hash of the marks Music goes by, which the lists of them are kept by, 0
   for none. */
uint32_t tagcache_compilations_hash(void);
/* Whether an entry is part of a compilation, as tag_virt_compilation has it,
   as Music lists it: its album's mark; false without the kinds in memory. */
bool tagcache_track_compilation(int idx_id);
/* And of a merged one, one album with the others of its name without an album
   artist (tag_virt_compilation 2). */
bool tagcache_track_merged(int idx_id);
/* And its own mark, as iTunesDB or its tags have it. */
bool tagcache_song_compilation(int idx_id);
/* And of a song of music so marked, its album artist given there, as iTunesDB
   or its tags have it, rather than its artist's taken. */
bool tagcache_song_albumartist(int idx_id);
/* An entry is explicit, as iTunes marks a song (FLAG_EXPLICIT): iTunesDB's
   mark for one of Finder's songs, its tags' for another. From memory only;
   false without the database there. And the track playing or buffered: by
   its entry while it has one in memory, else by its file's tags */
bool tagcache_track_explicit(int idx_id);
bool tagcache_id3_explicit(const struct mp3entry *id3);
/* A track's kind, or -1 when the kinds aren't in memory: for a plugin. */
int tagcache_kind_if_known(int idx_id);
int tagcache_path_kind(const char *path);
/* Of the track playing: by its entry, or by its file while it has none, as
   after a track change until it is buffered */
int tagcache_id3_kind(const struct mp3entry *id3);
/* Whether the kind is iTunesDB's: Finder's podcast or book, which has a mark
   there and the Mac's bookmark; another is new until it has a play. */
bool tagcache_track_marked(int idx_id);
/* Where an entry was left, in ms, as it is now, a change queued for it too
   (tag_lastelapsed): 0 for none, and without the database in memory. As
   tagcache_get_numbers(), from memory only, for a list's rows as they draw */
long tagcache_track_place(int idx_id);
/* A book has one place: the other parts of the book the entry is a part of
   (its album's tracks of kind 2) lose theirs, those that have one, but not the
   entry playing (-1 for none): its stored place is the book's until it stops
   or plays out. Queued as a place is; from memory, nothing without the
   database there. */
void tagcache_book_one_place(int idx_id, int playing);
/* A podcast's episode the listener may delete on the iPod (an episode's and a
   show's menu): one iTunesDB hasn't, outside Finder's folder, as copied there
   by hand, and not the track playing or paused. iTunesDB's are left as the
   stock firmware leaves them, for the Mac to remove. From memory: false
   without the database there. */
bool tagcache_track_deletable(int idx_id);
/* Such an episode deleted: its own file, and the Mac's "._" file beside it,
   then its entry, which goes from the database's memory at once; or the
   entry alone of one whose file is gone already. Its file's path into path.
   False, with nothing changed, if it isn't one, or its file couldn't be
   deleted, as one the FAT marks read-only. Not for a folder, nor anything in
   iPod_Control. Nothing allocated: also while music plays. UI thread. */
bool tagcache_delete_track(int idx_id, char *path, size_t size);
/* Whether its file is one the FAT marks read-only, as a Mac's Locked does;
   read from its folder. UI thread. */
bool tagcache_track_read_only(int idx_id);
/* Whether the entry is marked deleted in the database's memory, as by a Delete
   or a check of the files: false without the database there. */
bool tagcache_entry_deleted(int idx_id);
/* A track's rating and plays as the database has them now: one played again
   from the buffer, as by Previous, has those of when it was buffered, which
   playback copies to it again after any change made to it. Its own without
   the database in memory. */
long tagcache_track_rating(const struct mp3entry *id3);
long tagcache_track_playcount(const struct mp3entry *id3);
/* The tags of an entry in memory, as tagcache_sort_key() gives a number or a
   sorted string's place (TAGCACHE_IS_NUMERIC(), TAGCACHE_IS_SORTED()), for a
   comparison of many of them: NULL where it would give them otherwise, as
   for a deleted entry or without the database in memory. */
const int32_t *tagcache_sort_keys(int idx_id);
/* What an entry sorts by for a tag, from memory: a number's value, or for a
   string of a sorted file its place there, which follows the alphabet. 0
   without the memory; -1 for a string of an entry deleted since, which names
   nothing (tagcache_tag_string() refuses it) and sorts before every name. */
long tagcache_sort_key(int idx_id, int tag);
/* The letter Quick Scroll shows for a name of a tag, by its place in the tag's
   file as tagcache_sort_key() has it, from what the commit sorted it by
   (sortkey_initial()): 0 if it isn't known. */
ucschar_t tagcache_initial(int tag, long seek);

/* Sort fields, the names that names sort by as Music has them: Sort Artist
   for an artist, Sort Name for a song's title, and so on. The commit sorts
   by them from files of pairs, each a tag, a name and its Sort field: one of
   Finder's songs, which each import writes from iTunesDB, and one of the
   other songs', from the tags of their files. A pair is kept only where the
   Sort field sorts otherwise than the name itself. */
#define TAGCACHE_SORT_FINDER  ROCKBOX_DIR "/itunesdb_sort.dat"
#define TAGCACHE_SORT_MAGIC   0x46534252 /* "RBSF" */
#define TAGCACHE_SORT_VERSION 1
struct tagcache_sort_header {
    uint32_t magic;
    uint32_t version;
    uint32_t count;     /* of pairs */
    uint32_t crc;       /* crc_32() of the pairs after it, from 0xffffffff */
    uint32_t db_size;   /* of the iTunesDB they're from, 0 for the files' */
    uint32_t db_mtime;
};
/* Then each pair: the tag, the sizes of the name and of its Sort field with
   their ends, two bytes each, little-endian, then the two strings. */
#define TAGCACHE_SORT_PAIR_HEAD 5
/* Puts the pair's head into head: false for a pair too long to keep. */
static inline bool tagcache_sort_pair_head(unsigned char *head, int tag,
                                           size_t name_size, size_t value_size)
{
    if (name_size > TAG_MAXLEN + 1 || value_size > TAG_MAXLEN + 1)
        return false;
    head[0] = tag;
    head[1] = name_size & 0xff;
    head[2] = name_size >> 8;
    head[3] = value_size & 0xff;
    head[4] = value_size >> 8;
    return true;
}

bool tagcache_modify_numeric_entry(struct tagcache_search *tcs, 
                                   int tag, long data);

struct tagcache_stat* tagcache_get_stat(void);
int tagcache_get_commit_step(void);
bool tagcache_prepare_shutdown(void);
void tagcache_shutdown(void);
void tagcache_remove_statefile(void);

void tagcache_screensync_event(void);
void tagcache_screensync_enable(bool state);

#ifdef HAVE_TC_RAMCACHE
bool tagcache_is_in_ram(void);
/* The database is to be in memory shortly: its room was made at the start,
   and the load waits only for its thread to be idle a second. False during an
   import, which holds it back throughout; before the thread's start, true
   whenever Load to RAM is on. */
bool tagcache_ram_pending(void);
/* Loads it now rather than once its thread has been idle a second, as the
   boot logo waits for it; nothing once loaded or after its first look. */
void tagcache_ram_load_now(void);
/* The path of an entry's file into buf, from the database's memory alone,
   if the database is still of commitid (tagcache_get_commitid()) and the
   entry isn't deleted: its length, or -1. No disk read, nothing allocated:
   for any thread, while music plays too. */
int tagcache_entry_path(int idx_id, int commitid, char *buf, size_t size);
/* For a copy of something made of the database, as the car's table
   (firmware/usbstack/iap2/library.c), to be known as made of the database
   as it is now. 64-bit FNV-1a sums, from memory and the dircache alone, no
   disk read (the simulator, without a dircache, reads its host's folders):
   - tagcache_table_identity(): the library check's identity of the database
     (its commit id, entries, data size, the size and FAT time of its files
     but the statistics', Finder's Sort fields and iTunesDB) and of each
     entry in memory: deleted, its kind, whether its path is there. False,
     with doubt, when the database isn't wholly in memory with its paths,
     is being changed or has a commit put off, or the dircache isn't ready
     whole;
   - tagcache_folder_sum(): the folder top's path, then its entries in the
     order a readdir() gives them, each that take() sums (not SKIP) by its
     depth, name and directory bit and a file by its size and FAT time,
     going into the folders it says ENTER; added to sum. False, with doubt,
     for a folder not cached whole, or the cache changing under the walk. A
     top that isn't there is summed as an empty one. */
enum { TAGCACHE_SUM_SKIP, TAGCACHE_SUM_TAKE, TAGCACHE_SUM_ENTER };
bool tagcache_table_identity(uint64_t *sum, const char **doubt);
bool tagcache_folder_sum(uint64_t *sum, const char *top,
                         int (*take)(const char *name, bool folder, int depth),
                         const char **doubt);
#ifdef HAVE_DIRCACHE
bool tagcache_fill_tags(struct mp3entry *id3, const char *filename);
int tagcache_get_rating(const char *filename);
#endif
void tagcache_unload_ramcache(void);
#endif
void tagcache_commit_finalize(void);
void tagcache_init(void) INIT_ATTR;
bool tagcache_is_initialized(void);
bool tagcache_is_fully_initialized(void);
bool tagcache_is_usable(void);
/* The last commit was put off for want of memory, which a reboot doesn't
   give. */
bool tagcache_commit_no_memory(void);
/* Once, after an update whose new songs were left out of the library for want
   of memory, the rest of it was imported. */
bool tagcache_take_no_memory_note(void);
void tagcache_start_scan(void);
void tagcache_stop_scan(void);
bool tagcache_update(void);
bool tagcache_rebuild(void);
int tagcache_get_max_commit_step(void);
/* The number of commits so far, which a change of the files makes one more. */
int tagcache_get_commitid(void);
/* The commit id of the database as the boot found it, before any commit of the
   boot: 0 for none. */
int tagcache_boot_commitid(void);
#ifdef HAVE_TC_RAMCACHE
/* The entries in memory as a pass over them reads them: which there are,
   whether each is deleted, its kind, its tags' seeks, its disc and track,
   and the strings of the tags' files. Raised as any of those changes, and
   not by a play's counts or other numbers, so that what a pass made of
   them is kept for the number it began and ended with. 0, for nothing kept,
   while the database isn't ready in memory or is being committed. */
unsigned long tagcache_entries_generation(void);
/* Calls f with the index and the tags of every track of the database in
   memory, in its order: seeks as searches give them, the values of numeric
   tags; false when the database isn't in memory. f mustn't yield. */
bool tagcache_for_each_track(void (*f)(int idx_id, const int32_t *tag_seek,
                                       void *data),
                             void *data);
/* The same, letting other threads run every 2048 entries, with commits held
   off (tagcache_hold()) and the memory held still. f mustn't yield either,
   and no other thread may read what it writes until the pass is over. */
bool tagcache_for_each_track_yielding(void (*f)(int idx_id,
                                                const int32_t *tag_seek,
                                                void *data),
                                      void *data);
/* Calls f the same way from the index on the disk, whether the database is in
   memory or not, with commits held off: the same seeks as the walks above
   give, the database in memory keeping the index's (load_tagcache() checks
   them). f may yield and read the database. False when it isn't ready or a
   read fails. */
bool tagcache_for_each_track_on_disk(void (*f)(int idx_id,
                                               const int32_t *tag_seek,
                                               void *data),
                                     void *data);
/* The text of a tag's name by its seek, as a search or the seeks above give
   it, of the database in memory as it is now: false without it, for UNTAGGED,
   which is no name, or for a seek outside the tag's strings, as a damaged
   file's could be. */
bool tagcache_tag_string(int tag, int32_t seek, char *buf, size_t size);
/* A 64-bit hash of a tag's file as the database has it in memory, its header
   and every entry: what's kept on disk by the seeks of its names
   (album_years.c) knows by it that they still name the same. 0 without the
   database in memory, or for a tag of numbers or of the files' names. Without
   a yield. */
uint64_t tagcache_tag_file_hash(int tag);
#endif
#endif
#endif
