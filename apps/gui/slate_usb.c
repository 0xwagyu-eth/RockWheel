/***************************************************************************
 * Glossy Slate's USB screen (slate_usb.h), after H0NG-MUSH1's GlossySlate:
 * its ground's bands, its dark bar, its disc and its places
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
#include "config.h"
#include "system.h"
#include "lcd.h"
#include "font.h"
#include "powermgmt.h"
#include "power.h"
#include "settings.h"
#include "gui/ui_theme.h"
#include "gui/slate_usb.h"

#ifdef UI_THEME_HAS_SLATE
#include "gui/slate_usb_art.h"

#define BAR_ROWS   21   /* and its line, the next */
#define BAND_ROWS  15   /* of the ground, each from its first colour to its second */
#define DISC_X     110
#define DISC_Y     60
#define BATTERY_X  288
#define BATTERY_Y  4

static const unsigned bands[2][LCD_HEIGHT / BAND_ROWS][2] = {
    {
        { 0x9ab5ce, 0x8faecb }, { 0x8faeca, 0x84a7c7 }, { 0x83a7c6, 0x7ca1c3 },
        { 0x7ca1c3, 0x7b9dbf }, { 0x7b9dbf, 0x7999bb }, { 0x7998bb, 0x7291b3 },
        { 0x7190b2, 0x6787a7 }, { 0x6786a6, 0x5d7d9c }, { 0x5c7c9b, 0x52708e },
        { 0x516f8d, 0x466380 }, { 0x45627f, 0x3c5673 }, { 0x3b5672, 0x324b68 },
        { 0x324a67, 0x2a405e }, { 0x293f5d, 0x22354e }, { 0x22354d, 0x1c2b3d },
        { 0x1c2b3c, 0x16222d },
    },
    {
        { 0x4c6a8f, 0x46668c }, { 0x45658c, 0x406189 }, { 0x406089, 0x3c5c86 },
        { 0x3c5c86, 0x3b5983 }, { 0x3b5983, 0x3a5780 }, { 0x3a5680, 0x365179 },
        { 0x365178, 0x314b70 }, { 0x304b6f, 0x2b4567 }, { 0x2b4566, 0x263d5d },
        { 0x263d5c, 0x223653 }, { 0x213653, 0x1d2f4a }, { 0x1d2f49, 0x192841 },
        { 0x192841, 0x152339 }, { 0x152239, 0x111c30 }, { 0x111c30, 0x0e1627 },
        { 0x0e1626, 0x0b111f },
    },
};

static int mixed(unsigned from, unsigned to, int shift, int at, int of)
{
    const int a = (from >> shift) & 255, b = (to >> shift) & 255;
    return a + (b - a) * at / of;
}

static void gradient(unsigned from, unsigned to, int y, int rows)
{
    for (int r = 0; r < rows; r++)
    {
        const int of = MAX(rows - 1, 1);
        lcd_set_foreground(LCD_RGBPACK(mixed(from, to, 16, r, of),
                                       mixed(from, to, 8, r, of),
                                       mixed(from, to, 0, r, of)));
        lcd_hline(0, LCD_WIDTH - 1, y + r);
    }
}

/* a picture over what is there, by its alpha */
static void picture(const unsigned short *px, const unsigned char *alpha,
                    int x, int y, int w, int h)
{
    for (int r = 0; r < h; r++)
    {
        for (int c = 0; c < w; c++, px++, alpha++)
        {
            if (!*alpha)
                continue;
            fb_data *const p = FBADDR(x + c, y + r);
            const unsigned under = FB_UNPACK_SCALAR_LCD(*p);
            const int a = *alpha;
            const int red = (*px >> 11) * 255 / 31, blue = (*px & 31) * 255 / 31,
                      green = ((*px >> 5) & 63) * 255 / 63;
            *p = FB_RGBPACK((red * a + RGB_UNPACK_RED(under) * (255 - a)) / 255,
                            (green * a + RGB_UNPACK_GREEN(under) * (255 - a)) / 255,
                            (blue * a + RGB_UNPACK_BLUE(under) * (255 - a)) / 255);
        }
    }
}

static void centred(const char *text, int font, int y, unsigned ink)
{
    int width;
    font_getstringsize(text, &width, NULL, font);
    lcd_setfont(font);
    lcd_set_foreground(ink);
    lcd_putsxy((LCD_WIDTH - width) / 2, y, text);
}

static int loaded(const char *file)
{
    const int font = font_find(file);
    return font >= 0 ? font : FONT_UI;
}

int slate_usb_bar_font(void)
{
    return loaded(FONT_DIR "/16-GlossySlate-Bold13.fnt");
}

int slate_usb_head_font(void)
{
    return loaded(FONT_DIR "/20-GlossySlate-Bold17.fnt");
}

int slate_usb_foot_font(void)
{
    return loaded(FONT_DIR "/14-GlossySlate-Bold11.fnt");
}

void slate_usb_draw(const char *name, bool ejected, const char *head,
                    const char *text, const char *foot)
{
    const unsigned white = LCD_RGBPACK(255, 255, 255);
    lcd_set_drawmode(DRMODE_SOLID);
    for (int i = 0; i < LCD_HEIGHT / BAND_ROWS; i++)
        gradient(bands[ui_theme_dark() ? 1 : 0][i][0], bands[ui_theme_dark() ? 1 : 0][i][1],
                 i * BAND_ROWS, BAND_ROWS);
    gradient(0x292c31, 0x101018, 0, BAR_ROWS);
    lcd_set_foreground(LCD_RGBPACK(0, 0, 0));
    lcd_hline(0, LCD_WIDTH - 1, BAR_ROWS);

    /* 12 frames, from empty to full */
    const int frame = MAX(0, MIN(battery_level() * 12 / 100, 11));
    const int size = SLATE_USB_BATTERY_W * SLATE_USB_BATTERY_H;
    const bool charge = charger_inserted();
    picture((charge ? charging_px : battery_px) + frame * size,
            (charge ? charging_alpha : battery_alpha) + frame * size,
            BATTERY_X, BATTERY_Y, SLATE_USB_BATTERY_W, SLATE_USB_BATTERY_H);
    picture(disc_px, disc_alpha, DISC_X, DISC_Y, SLATE_USB_DISC, SLATE_USB_DISC);
    if (ejected)
        picture(arrow_px, arrow_alpha, DISC_X + SLATE_USB_ARROW_X,
                DISC_Y + SLATE_USB_ARROW_Y, SLATE_USB_ARROW_W, SLATE_USB_ARROW_H);

    lcd_set_drawmode(DRMODE_FG);
    centred(name, slate_usb_bar_font(), 3, LCD_RGBPACK(0xee, 0xf3, 0xf5));
    centred(head, slate_usb_head_font(), 35, white);
    if (text)
        centred(text, slate_usb_bar_font(), 190, white);
    if (foot)
        centred(foot, slate_usb_foot_font(), 208, LCD_RGBPACK(0xdc, 0xe6, 0xf2));
    lcd_setfont(FONT_UI);
    lcd_set_drawmode(DRMODE_SOLID);
}
#endif /* UI_THEME_HAS_SLATE */
