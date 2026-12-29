// L'écran titre : le convertisseur a fait jouer la scène d'origine et relevé chaque image ; elles sont rejouées ici.
// Plan A : le logo fixe. Plan B : le logo qui tourne et le cristal qui grandit, puis les cristaux éteints. Sprites : le reste.
#include "game.h"

#define LEFT_COL    4                           // l'image d'origine fait 256 points de large, l'écran 320
#define TILE_STILL  16
#define PAGE        480                         // tuiles d'une image animée ; deux pages : une affichée, l'autre se prépare

static u16 time, page_tile;
static u8 page;

static bool next_frame(void)                    // vrai : on a appuyé sur un bouton
{
    frame();
    time++;
    return (joy_new & (BUTTON_A | BUTTON_B | BUTTON_C | BUTTON_START)) != 0;
}

static void show_still(u16 k, u16 t)
{
    const TitleStill *s = &title_data.still[k];
    VDP_loadTileData(s->tiles, t, s->ntiles, DMA_QUEUE);
    const u16 *c = s->cells;
    for (u16 y = 0; y < 28; y++) for (u16 x = 0; x < 32; x++, c++) if (*c) VDP_setTileMapXY(BG_A, TILE_ATTR_FULL(PAL0, 1, 0, 0, t + *c), x + LEFT_COL, y);
}

// Une image animée : ses tuiles et ses cases vont dans la page cachée, puis on tourne la page
static bool show_movie(const TitleMovie *m, u16 pal)
{
    u16 p = page ^ 1, t = page_tile + p * PAGE, half = m->ntiles > 220 ? m->ntiles >> 1 : m->ntiles;
    const u16 *c = m->cells;
    VDP_clearTileMapRect(BG_B, LEFT_COL, p << 5, 32, 28);
    if (half) VDP_loadTileData(m->tiles, t, half, DMA_QUEUE);
    for (u16 y = 0; y < m->h; y++) for (u16 x = 0; x < m->w; x++, c++) if (*c) VDP_setTileMapXY(BG_B, TILE_ATTR_FULL(pal, 0, 0, 0, t + *c - 1), x + m->x + LEFT_COL, (p << 5) + y + m->y);
    if (next_frame()) return TRUE;
    if (m->ntiles > half)
    {
        VDP_loadTileData(m->tiles + (half << 3), t + half, m->ntiles - half, DMA_QUEUE);
        if (next_frame()) return TRUE;
    }
    page = p;
    VDP_setVerticalScroll(BG_B, page << 8);
    return FALSE;
}

static u16 lighter(u16 c, u16 w)                // ajoute du blanc, comme l'original
{
    u16 r = ((c >> 1) & 7) + w, v = ((c >> 5) & 7) + w, b = ((c >> 9) & 7) + w;
    return (r > 7 ? 7 : r) << 1 | (v > 7 ? 7 : v) << 5 | (b > 7 ? 7 : b) << 9;
}

static void clean(void)
{
    VDP_setHilightShadow(FALSE);
    VDP_clearSprites(); VDP_updateSprites(1, CPU);
    VDP_clearPlane(BG_A, TRUE); VDP_clearPlane(BG_B, TRUE);
    VDP_setHorizontalScroll(BG_A, 0); VDP_setVerticalScroll(BG_A, 0);
    VDP_setHorizontalScroll(BG_B, 0); VDP_setVerticalScroll(BG_B, 0);
}

static bool play(void)
{
    const TitleData *d = &title_data;
    const TitleMovie *m = title_movie, *last = m + d->movies;
    u16 text = TILE_STILL + d->still[0].ntiles, gfx = text + d->still[1].ntiles, dark = gfx + d->ntiles;
    page_tile = text + d->still[1].ntiles;
    time = page = 0;
    // 1. le Q géant tourne, rapetisse, et le nom apparaît
    for (; m < last && m->time < d->flash; m++)
    {
        while (time + 2 < m->time) if (next_frame()) return TRUE;
        if (show_movie(m, PAL0)) return TRUE;
    }
    // 2. l'éclair, et le logo complet
    while (time < d->flash) if (next_frame()) return TRUE;
    sfx(0x30);
    VDP_clearPlane(BG_B, TRUE);
    show_still(0, TILE_STILL);
    for (const u8 *w = title_white; *w != 255; w++)
    {
        u16 p[16];
        for (u16 i = 0; i < 16; i++) p[i] = lighter(d->pal[i], *w);
        PAL_setColors(0, p, 16, DMA_QUEUE);
        if (next_frame()) return TRUE;
    }
    PAL_setColors(0, d->pal, 16, DMA_QUEUE);
    for (u16 i = 0; i < 11; i++) { if (next_frame()) return TRUE; time--; }          // la console d'origine marque ici un temps
    // 3. un cristal grandit sous une loupe
    for (; m < last; m++)
    {
        while (time + 1 < m->time) if (next_frame()) return TRUE;
        if (show_movie(m, PAL1)) return TRUE;
    }
    // 4. il se sépare en cinq, puis quatre s'éteignent
    VDP_clearPlane(BG_B, TRUE);
    VDP_loadTileData(d->tiles, gfx, d->ntiles, DMA_QUEUE);
    VDP_loadTileData(d->dark, dark, d->ndark, DMA_QUEUE);
    VDP_setVerticalScroll(BG_B, 1); VDP_setHorizontalScroll(BG_B, -4);
    while (time < d->start) if (next_frame()) return TRUE;
    bool seen = FALSE, said = FALSE;
    const TitleStep *s = title_step, *stop = s + d->steps;
    for (; s < stop; s++)
    {
        const u16 *q = s->sprites;
        u16 n = *q++;
        for (u16 i = 0; i < n; i++, q += 3)
            VDP_setSpriteFull(i, q[0], q[1], q[2] & 0x1000 ? SPRITE_SIZE(4, 4) : SPRITE_SIZE(2, 2), (q[2] & 0xE000) + gfx + (q[2] & 0x0FFF), i + 1);
        if (n) { VDP_setSpriteLink(n - 1, 0); VDP_updateSprites(n, DMA_QUEUE); }
        if (s->dim && !seen)
        {
            for (const u16 *c = title_cells; *c != 0xFFFF; c += 2) VDP_setTileMapXY(BG_B, TILE_ATTR_FULL(c[1] >> 13, 0, 0, 0, dark + (c[1] & 0x1FFF)), (c[0] & 255) + LEFT_COL, c[0] >> 8);
            seen = TRUE;
        }
        if (!said && time >= d->press) { show_still(1, text); said = TRUE; }
        for (u16 i = s->time; i; i--)
        {
            bool out = next_frame();
            VDP_setHilightShadow(s->dim);       // l'ombre de la console : la moitié de la lumière, comme l'original
            if (out) return TRUE;
        }
    }
    return FALSE;
}

void title_scene(void)
{
    scene = FALSE;                              // le bouton RESET n'efface pas la mémoire
    for (;;)
    {
        music(0);
        VDP_setEnable(FALSE);
        clean();
        PAL_setColors(0, title_data.pal, 64, CPU);
        VDP_setEnable(TRUE);
        music(SONG_TITLE);
        bool out = play();
        PAL_fadeOutAll(15, FALSE);
        clean();
        if (out) { joy_new = 0; return; }
    }
}
