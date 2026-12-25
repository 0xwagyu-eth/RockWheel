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

#ifndef _ALBUM_YEARS_H_
#define _ALBUM_YEARS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The date of each album of the library. An album is its name and its album
   artist, as Cover Flow has them; its year is the latest among its songs
   that have one, and its date the latest of its songs of that year with a
   day, or else with a month (tag_date). The table is made from the database
   in memory, by the names' seeks its searches give, at boot and after an
   import or a check that changed the library, never while music plays. */

/* Dates as the table has them: yyyymmdd, yyyymm00 for a month alone, or
   below this the year alone. */
#define ALBUM_DATE_MIN 10000
static inline int album_date_year(int32_t date)
{
    return date >= ALBUM_DATE_MIN ? date / 10000 : date;
}

/* Whether a song's album date is later than had, as an album's and a row's
   dates are made of theirs (album_years_row_date()): the later year; within
   one year the one with more of its day and month, then the later. */
bool album_years_date_after(int32_t date, int32_t had);

/* Makes the table for the library as it is, from the database in memory;
   false without it, or without room. */
bool album_years_make(void);
/* Keeps the table on disk (/.rockbox/album_years.dat) between boots: the
   one made at boot's or USB's Updating Library is saved (album_years_save())
   and the next boot reads it instead (album_years_load()) if the file is
   whole, of this firmware and of what make() would read now. False if it
   isn't, nothing loaded: make() then. Called where make() is, at Updating
   Library with no music playing, as it takes the table's memory. */
bool album_years_load(void);
/* Saves the table just made, for the library it was made of; not one made
   outside Updating Library (the main menu's loop). */
bool album_years_save(void);
/* The table is made, and for the library as it is. */
bool album_years_ready(void);
/* An album's date and its year, by its name's and album artist's seeks; 0
   if none. */
int32_t album_date(int32_t album, int32_t albumartist);
int album_year(int32_t album, int32_t albumartist);
/* The order of the albums' dates by year, as Music has releases without a
   day after those with one: within a year, those with a day first, those
   with a month alone after those of that month, then those of the year
   alone. 0 for no date, which the lists put after them all. */
int32_t album_date_order(int32_t date);
/* The latest year among the albums of this name, of any album artist. */
int album_name_year(int32_t album);
/* How many times the table was made; the lists kept of it go by it. */
unsigned album_years_generation(void);

/* The albums by their numbers in the table, sorted by name and then by
   album artist as the tags' files are; an album's number lasts as long as
   the table's generation. Returns the first album of a name, -1 for none,
   and in *n how many of the name there are, each of another album artist,
   one after another. */
int album_years_find(int32_t album, int *n);
/* The number of the album of this name and album artist, -1 for none. */
int album_years_number(int32_t album, int32_t albumartist);
/* An album by its number: its name's and its album artist's seeks (-1 for
   none), its date and its year (0 for none), one of its songs by its number
   in the database (-1 for none). */
int32_t album_years_album(int no);
int32_t album_years_artist(int no);
int32_t album_years_date(int no);
int album_years_year(int no);
/* The date and the year of the albums of its name, as their songs' make an
   album's. */
int32_t album_years_name_date_of(int no);
int album_years_name_year_of(int no);
int32_t album_years_first_track(int no);
/* The album is a compilation: a song of music of it is marked part of one
   (tagcache_song_compilation()), and Music lists all its songs so. */
bool album_years_compilation(int no);
/* Merged: none of those songs has its album artist given
   (tagcache_song_albumartist()); one with it is the album of its name and
   that album artist. A name's merged ones are one album in Music's lists,
   Search and Cover Flow, each with the latest date of them all, numbered as
   the first of them (-1 if no isn't merged). Shared: of several album
   artists, named LANG_VARIOUS_ARTISTS; else of the one they agree on. */
bool album_years_compilation_merged(int no);
int album_years_compilation_first(int no);
bool album_years_compilation_shared(int no);
/* A hash of which albums are compilations and which merged, 0 for none or
   when the table isn't ready; the compilations' kept covers go by it. */
uint32_t album_years_compilations_hash(void);
/* How many albums the table has, and a hash of their seeks in their order,
   by which what is kept by their numbers is known to be of this table; 0
   when it isn't ready. */
int album_years_count(void);
uint32_t album_years_hash(void);
/* The albums of the table last saved, and in *entries those of the database
   it was made of, which may have changed since; read before the table is
   loaded, as the database's memory is planned. -1 without the file. */
int album_years_saved_count(int32_t *entries);
/* The table's memory as it is now, 0 without it. */
size_t album_years_bytes(void);

/* Albums by Artist's order, as Cover Flow's: by album artist, as the tag's
   file is sorted, those without a name last; each one's albums by their
   dates, the oldest first and those without one last; then by name. Made
   with the table. An album's place in it by its number, -1 if none. */
int album_years_artist_place(int no);
/* Whether the table has that order: not past 32,767 albums, as the places
   are 16 bits. */
bool album_years_artist_places(void);

/* The 50 albums added last, by the latest tag_dateadded of their songs that
   aren't a podcast's or a book's, the newest first; those of one second by
   album artist, then date, then name. How many, and the i-th one's number. */
int album_years_recent_count(void);
int album_years_recent(int i);

/* The dates and years of a list's rows of albums among some songs only, as
   an artist's: a row's is the latest, by album_years_date_after(), of the
   albums its songs are on. Begun before the rows' search, which tells
   album_years_match() of each song it finds (tagcache_search_set_match); a
   row it wasn't told of gets its name's date. */
void album_years_rows_begin(void);
void album_years_match(const int32_t *tag_seek, void *data);
int32_t album_years_row_date(int32_t album);
int album_years_row(int32_t album);
/* The number of the row's album: the first of the name found among the
   songs, or the name's first album for a row it wasn't told of; -1 for none. */
int album_years_row_album(int32_t album);

#endif /* _ALBUM_YEARS_H_ */
