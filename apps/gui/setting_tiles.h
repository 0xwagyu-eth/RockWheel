/***************************************************************************
 * The tile in the pane beside Settings' lists, of the themes that have it
 * (UI_METRIC_SETTINGS_PANE): the sign of a row's phrase in the font
 * 113-GlossySlate-Tiles, whose signs are at U+E001 on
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
#ifndef _SETTING_TILES_H_
#define _SETTING_TILES_H_

/* the font's signs, in its order from U+E001 */
enum setting_tile {
    TILE_NONE,
    TILE_FOLDER, TILE_DATABASE, TILE_GEAR, TILE_MIC, TILE_RADIO, TILE_PLAYLIST,
    TILE_PLUGINS, TILE_INFO, TILE_PODCAST, TILE_BOOK, TILE_STAR, TILE_BOOKMARK,
    TILE_PLAY, TILE_SPEAKER, TILE_SUN, TILE_TIMER, TILE_EQ, TILE_SHUFFLE,
    TILE_SHUFFLE_OFF, TILE_REPEAT_OFF, TILE_REPEAT, TILE_REPEAT_ONE,
    TILE_RESET, TILE_CALENDAR, TILE_PICTURE, TILE_SCROLL_OFF, TILE_SCROLL_LEFT,
    TILE_SCROLL_RIGHT, TILE_SECOND_LINE, TILE_BRUSH, TILE_VOICE, TILE_SLIDERS,
    TILE_WHEEL, TILE_VOLUME_LIMIT, TILE_SOUND_CHECK, TILE_BEEP, TILE_BASS,
    TILE_TREBLE, TILE_BALANCE, TILE_STEREO, TILE_STEREO_WIDE, TILE_HEADPHONES,
    TILE_DITHER, TILE_METRONOME, TILE_COMPRESSOR, TILE_SEEK, TILE_SKIP,
    TILE_REWIND, TILE_BUFFER, TILE_FADE, TILE_SINGLE, TILE_PARTY,
    TILE_CROSSFADE, TILE_NEXT_FOLDER, TILE_CD, TILE_UNPLUG, TILE_REMOTE,
    TILE_TUNING_FORK, TILE_LOG, TILE_NOW_PLAYING, TILE_IPOD, TILE_POWER,
    TILE_RESUME, TILE_GLOBE, TILE_FONT, TILE_REC_SCREEN, TILE_BASE_SKIN,
    TILE_BACKDROP, TILE_LINE_SELECTOR, TILE_LINE_SEPARATOR, TILE_PALETTE,
    TILE_MAIN_MENU, TILE_CFG_FILE, TILE_CFG_SAVE, TILE_AUDIO_FILE, TILE_PLUG,
    TILE_SCISSORS, TILE_PRERECORD, TILE_REC_FOLDER, TILE_CLIP_LIGHT,
    TILE_TRIGGER, TILE_METER, TILE_MOON, TILE_NOTES_ARROW,
};

/* the sign of the row named by a phrase (LANG_...), TILE_NONE for a phrase
   without one: the caller's to fall back on its menu's */
enum setting_tile setting_tile(int lang_id);
/* and of a row whose name is made as it is drawn, by that name */
enum setting_tile setting_tile_named(const char *name);
/* and its text, a character of the font */
const char *setting_tile_text(enum setting_tile tile);

#endif /* _SETTING_TILES_H_ */
