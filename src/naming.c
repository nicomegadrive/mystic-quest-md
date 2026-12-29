// « Your name : » : la saisie du nom, comme l'original (00:BA1A et table 03:A37C)
#include "game.h"

#define LETTERS     8
#define END         0x02                        // la case END de la table
#define EDGE(k)     TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_UI + (k))

// Le nom est gardé avec les codes de l'original, complété par des 03
const char *hero_name(void)
{
    static char s[LETTERS + 1];
    const u8 *h = HERO;
    u16 n = 0;
    while (n < LETTERS && h[n] == start_bin[n]) n++;
    if (n == LETTERS || h[0] < 0x80) return "Benjamin";                         // partie commencée avant l'écran de saisie
    n = 0;
    while (n < LETTERS && h[n] >= 0x80) { s[n] = char_map[h[n] & 0x7F]; n++; }
    s[n] = 0;
    return s;
}

static void panel(u16 x, u16 y, u16 w, u16 h)   // sur le plan A : la fenêtre ne peut pas glisser
{
    u16 r = x + w - 1, b = y + h - 1;
    VDP_fillTileMapRect(BG_A, EDGE(5), x + 1, y, w - 2, 1);
    VDP_fillTileMapRect(BG_A, EDGE(5) | 0x1000, x + 1, b, w - 2, 1);
    VDP_fillTileMapRect(BG_A, EDGE(4), x, y + 1, 1, h - 2);
    VDP_fillTileMapRect(BG_A, EDGE(4) | 0x0800, r, y + 1, 1, h - 2);
    VDP_fillTileMapRect(BG_A, TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_FONT_INDEX), x + 1, y + 1, w - 2, h - 2);
    for (u16 k = 0; k < 4; k++) VDP_setTileMapXY(BG_A, EDGE(k), k & 2 ? r : x, k & 1 ? b : y);
}

static void show_name(u16 n)
{
    char s[LETTERS + 1];
    for (u16 i = 0; i < LETTERS; i++) s[i] = i < n ? char_map[HERO[i] & 0x7F] : ' ';
    s[LETTERS] = 0;
    VDP_drawTextBG(BG_A, s, 22, 5);
    VDP_setTileMapXY(BG_A, TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_FONT_INDEX), 30, 5);
    VDP_setTileMapXY(BG_A, EDGE(UI_DOT), 22 + n, 5);
}

static void cursor(u16 c, u16 r)
{
    s16 x = 56 + (c << 4), y = 72 + (r << 4);
    for (u16 k = 0; k < 4; k++) VDP_setSpriteFull(k, x + (k & 1 ? 8 : -7), y + (k & 2 ? 7 : -7), SPRITE_SIZE(1, 1), TILE_ATTR_FULL(PAL2, 1, 0, 0, TILE_UI + UI_CORNER) | (k & 1 ? 0x0800 : 0) | (k & 2 ? 0x1000 : 0), k < 3 ? k + 1 : 0);
    VDP_updateSprites(4, DMA_QUEUE);
}

void ask_name(void)
{
    u8 *name = HERO;
    u16 n = 0, c = 0, r = 0, held = 0;
    scene = FALSE;
    VDP_setEnable(FALSE);
    VDP_clearSprites(); VDP_updateSprites(1, CPU);
    VDP_clearPlane(BG_A, TRUE); VDP_clearPlane(BG_B, TRUE);
    VDP_setHorizontalScroll(BG_A, 0); VDP_setHorizontalScroll(BG_B, 0); VDP_setVerticalScroll(BG_B, 0);
    box_close();
    PAL_setColor(0, 0);
    PAL_setColors(48, party_pal, 16, CPU);
    PAL_setColor(62, ui_color());
    PAL_setColor(44, 0x00EE);                   // le curseur est d'un jaune plus vif que le texte
    memset(name, 3, LETTERS);
    panel(8, 4, 24, 3);
    VDP_drawTextBG(BG_A, "Your name :", 10, 5);
    show_name(0);
    panel(5, 7, 30, 15);
    for (u16 y = 0; y < 6; y++) for (u16 x = 0; x < 13; x++)
    {
        char s[2] = { name_grid[y * 13 + x] >= 0x80 ? char_map[name_grid[y * 13 + x] & 0x7F] : ' ', 0 };
        VDP_drawTextBG(BG_A, s, 7 + (x << 1), 9 + (y << 1));
    }
    for (u16 k = 0; k < 3; k++) VDP_setTileMapXY(BG_A, EDGE(UI_END + k), 30 + k, 19);
    VDP_setVerticalScroll(BG_A, -208);
    VDP_setEnable(TRUE);
    for (s16 v = -208; v <= 0; v += 8) { VDP_setVerticalScroll(BG_A, v); frame(); }       // le tableau monte du bas de l'écran
    for (;;)
    {
        cursor(c, r);
        frame();
        u16 way = joy & (BUTTON_UP | BUTTON_DOWN | BUTTON_LEFT | BUTTON_RIGHT);
        held = joy_new & way || !way ? 0 : held + 1;
        bool again = held >= 25 && (held - 25) % 6 == 0;                                // touche tenue : on avance, sans faire le tour
        if ((joy_new & way) || again)
        {
            u16 c0 = c, r0 = r;
            if (way & BUTTON_LEFT) c = c ? c - 1 : again ? 0 : 12;
            else if (way & BUTTON_RIGHT) c = c < 12 ? c + 1 : again ? 12 : 0;
            if (way & BUTTON_UP) r = r ? r - 1 : again ? 0 : 5;
            else if (way & BUTTON_DOWN) r = r < 5 ? r + 1 : again ? 5 : 0;
            if (c != c0 || r != r0) sfx(SFX_MOVE);
        }
        u8 k = name_grid[r * 13 + c];
        if ((joy_new & BUTTON_START) || ((joy_new & (BUTTON_A | BUTTON_C)) && k == END))
        {
            if (n) break;
            sfx(SFX_BAD);                       // il faut au moins une lettre
        }
        else if (joy_new & (BUTTON_A | BUTTON_C))
        {
            if (n == LETTERS) sfx(SFX_BAD); else { name[n++] = k; show_name(n); sfx(SFX_LETTER); }
        }
        else if (joy_new & BUTTON_B)
        {
            if (!n) sfx(SFX_BAD); else { name[--n] = 3; show_name(n); sfx(SFX_LETTER); }
        }
    }
    sfx(SFX_OK);
    PAL_fadeOutAll(15, FALSE);
    VDP_clearSprites(); VDP_updateSprites(1, CPU);
    VDP_clearPlane(BG_A, TRUE); VDP_setVerticalScroll(BG_A, 0);
    joy_new = 0;
}
