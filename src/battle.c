// Combats. Formules, probabilités des monstres et armes d'après FFMQRando (battlesim, licence MIT) ;
// monstres, attaques et formations lus dans la ROM.
#include "game.h"

enum { SILENCE = 1, BLIND = 2, POISON = 4, CONFUSED = 8, ASLEEP = 16, PARALYZED = 32, STONE = 64, FALLEN = 128 };
enum { K_PUNCH = 1, K_SWORD, K_AXE, K_CLAW, K_BOMB, K_SHOT, K_MAGIC1, K_MAGIC3, K_MAGIC9, K_DRAIN_STAT, K_EXIT, K_LIFE, K_HEAL, K_CURE,
       K_PHYS1, K_PHYS2, K_PHYS3, K_PHYS4, K_AIL1, K_PHYS5, K_PHYS6, K_PHYS7, K_PHYS8, K_PHYS9, K_BLAST, K_MULTIPLY, K_SEED, K_PURE1, K_PURE2 };

typedef struct {
    const char *name;
    u8 *c;                      // fiche, pour le héros et le compagnon
    const FoeData *f;
    s32 hp, max;                // le dernier boss a 40000 PV : trop pour 16 bits
    u8 att, def, spd, mag, mdef, meva, acc, eva, level, status, weak, guard, seen, used;
    u16 resist, tile, x, y;
    u8 flies, shown;
    const u8 *lut;              // autres numéros de couleur, si plusieurs espèces partagent la palette
} Unit;
typedef struct { u8 power, kind, hits, element, ailment, all, acc, id; } Move;

// 15 à 2E : livres, sceaux et armes
static const Move OURS[26] = {
    { 0x32, K_CURE, 1, 8, 0, 0, 100, 0 }, { 0, K_HEAL, 1, 0, 0, 0, 100, 0 }, { 0, K_LIFE, 1, 8, 0, 0, 100, 0 }, { 0x19, K_MAGIC9, 1, 0x80, 0, 1, 100, 0 },
    { 0x87, K_MAGIC3, 1, 0x40, 0, 0, 100, 0 }, { 0x55, K_MAGIC3, 1, 0x20, 0, 0, 100, 0 }, { 0xEB, K_MAGIC3, 1, 0x10, 0, 0, 100, 0 }, { 0xB4, K_MAGIC3, 1, 0x50, 0, 0, 100, 0 },
    { 0x8C, K_MAGIC9, 1, 0, 0, 1, 100, 0 }, { 0xAA, K_MAGIC9, 1, 0x80, 0, 1, 100, 0 }, { 0xC8, K_MAGIC9, 1, 0x20, 0, 1, 100, 0 },
    { 0x0A, K_SWORD, 1, 0, 0, 0, 100, 0 }, { 0x5A, K_SWORD, 1, 0, 0, 0, 100, 0 }, { 0xFA, K_SWORD, 1, 0, 0, 0, 100, 0 },
    { 0x12, K_AXE, 1, 4, 0, 0, 91, 0 }, { 0x7D, K_AXE, 1, 4, 0, 0, 91, 0 }, { 0xD2, K_AXE, 1, 4, 0, 0, 91, 0 },
    { 0x05, K_CLAW, 1, 0, 0x24, 0, 82, 0 }, { 0x4B, K_CLAW, 1, 0, 0x3E, 0, 82, 0 }, { 0xA0, K_CLAW, 1, 0, 0x7F, 0, 82, 0 },
    { 0x0E, K_BOMB, 1, 2, 0, 1, 100, 0 }, { 0x19, K_BOMB, 1, 2, 0, 1, 100, 0 }, { 0x24, K_BOMB, 1, 2, 0, 1, 100, 0 },
    { 0xC8, K_AXE, 1, 4, 0, 0, 100, 0 }, { 0x50, K_SHOT, 1, 1, BLIND, 0, 100, 0 }, { 0x28, K_SHOT, 1, 1, 0x24, 0, 100, 0 },
};
static const u8 OUR_SOUND[26] = { 0x14, 0x15, 0x15, 0x0B, 0x0D, 0x0E, 0x0F, 0x0C, 0x10, 0x13, 0x11, 2, 2, 2, 0x0A, 0x0A, 0x0A, 3, 3, 3, 0x3E, 0x3E, 0x3E, 0x0A, 9, 9 };
// chances de chacune des 6 attaques, + soin et guérison ; 0x80 : jouée en premier
static const u8 ODDS[22][8] = {
    { 0x2d, 0x23, 0x0a, 0x0a }, { 0x1e, 0x1e, 0x14, 0x14 }, { 0x28, 0x1e, 0x14, 0x0a }, { 0x23, 0x19, 0x0a, 0x0a },
    { 0x19, 0x19, 0x16, 0x0a, 0x0a, 0x0a }, { 0x14, 0x14, 0x14, 0x14, 0x0a, 0x08 }, { 0x1c, 0x17, 0x12, 0x0d, 0x0a, 0x0a }, { 0x14, 0x14, 0x0a, 0x0a, 0x0a, 0x08 },
    { 0x14, 0x0f, 0x0f, 0x0a, 0x0a, 0x0a, 0x0a, 0x0a }, { 0x13, 0x0f, 0x0f, 0x0f, 0x0a, 0x0a, 0x0a, 0x0a }, { 0x11, 0x0d, 0x0d, 0x0d, 0x0d, 0x0d, 0x09, 0x09 },
    { 0x2d, 0x23, 0x8a, 0x0a }, { 0x23, 0x19, 0x8a, 0x0a, 0x0a, 0x0a }, { 0x19, 0x19, 0x16, 0x8a, 0x0a, 0x08 }, { 0x14, 0x0f, 0x0f, 0x8a, 0x0a, 0x0a, 0x0a, 0x0a },
    { 0x13, 0x0f, 0x0f, 0x0f, 0x89, 0x09, 0x09, 0x09 }, { 0x26, 0x13, 0x13, 0x05, 0x05, 0x0e }, { 0x14, 0x14, 0x1e, 0x0e, 0x14 }, { 0x2e, 0x1b, 0x1b },
    { 0x19, 0x14, 0x19, 0x14, 0x0a }, { 0x14, 0x14, 0x14, 0x14, 0x14 }, { 0x28, 0x14, 0x14, 0x14 },
};
// états et éléments auxquels résiste chaque armure (2F à 3F)
static const u16 WARD[17] = { 0, 0x2000, 0x2000, 0, 0x4004, 0x5014, 0x4040, 0x5000, 0x2000, 0x0080, 0, 0x0020, 0x0060, 0x0830, 0, 0x0001, 0x000B };
static const u8 MATE_WARD[5][3] = { { 16, 16, 16 }, { 6, 15, 0 }, { 1, 9, 14 }, { 7, 15, 13 }, { 8, 0, 14 } };

static Unit team[2], foes[3];
static u16 foe_pal[16], back_pal[16];    // palettes : 0 le décor, 1 les monstres, 2 l'effet en cours, 3 l'équipe et les fenêtres
static u16 n_foes, n_team;
static s16 bump[2];

#define DOWN_(u) ((u)->status & (STONE | FALLEN))
static u16 rnd(u16 n) { return random() % n; }
static bool is_foe(const Unit *u) { return u->f != NULL; }

// ---------------------------------------------------------------- écran

enum { P_FACE, P_SIDE, P_KNEEL, P_BACK, P_STRIKE, P_DOWN, P_STONE, POSES };       // les six images de 02:E187, et une en gris
#define TILE_FX     (TILE_UI - 72 - 128)        // deux images d'effet de 64x64, une affichée pendant que l'autre se charge
#define TILE_DIGIT  (TILE_FX - 10)
#define TILE_STATE  (TILE_DIGIT - 21)           // icônes des états

static u16 state_clock;
static s16 rise[2];                             // le personnage avance d'un pas pour agir (02:F37A)
static u8 stance[2];
static u16 shadow_tile;
static struct { u8 n, flip; s16 x[3], y[3]; u16 tile; const u16 *image; } fx;
static struct { u8 left, len, text[4]; s16 x, y; } count;               // chiffre qui rebondit

static s16 home(const Unit *u) { return n_team < 2 ? 152 : u == team ? 128 : 176; }          // centré s'il est seul

static void feet(const Unit *u, s16 *x, s16 *y) // milieu et bas d'un combattant à l'écran
{
    if (is_foe(u)) { *x = (u->x + (u->f->w >> 1)) << 3; *y = (u->y + u->f->h) << 3; }
    else { *x = home(u) + 8; *y = 146; }
}

// L'état le plus grave d'un personnage, dessiné près de lui (relevé sur la SNES) : numéro de tuile depuis A6, miroir, décalage
static u16 put_state(u16 n, const Unit *u, s16 x, s16 y)
{
    typedef struct { u8 t, flip; s8 x, y; } Piece;
    static const Piece MUTE[2][4] = { { { 0, 0, 0, -13 }, { 1, 0, 8, -13 }, { 0, 1, 16, -13 }, { 2, 0, 8, -5 } }, { { 3, 0, 0, -13 }, { 4, 1, 8, -13 }, { 3, 1, 16, -13 }, { 2, 0, 8, -5 } } },
        BUBBLE[4][2] = { { { 19, 0, -4, -9 }, { 255, 0, 0, 0 } }, { { 19, 0, -4, -9 }, { 19, 0, 17, 0 } }, { { 20, 0, -4, -9 }, { 19, 0, 17, 0 } }, { { 20, 0, 17, 0 }, { 255, 0, 0, 0 } } },
        ASK[4][3] = { { { 255, 0, 0, 0 } }, { { 5, 0, -14, -14 }, { 6, 0, -14, -6 }, { 7, 0, -6, -6 } }, { { 8, 0, 6, -14 }, { 9, 0, 6, -6 }, { 255, 0, 0, 0 } }, { { 7, 1, 15, -6 }, { 10, 0, 23, -14 }, { 11, 0, 23, -6 } } },
        SNORE[4][2] = { { { 255, 0, 0, 0 } }, { { 14, 0, 8, -8 }, { 255, 0, 0, 0 } }, { { 14, 0, 8, -8 }, { 14, 0, 16, -12 } }, { { 14, 0, 16, -12 }, { 255, 0, 0, 0 } } },
        SPARK[2][4] = { { { 17, 0, -6, 0 }, { 18, 0, -6, 8 }, { 17, 1, 13, 0 }, { 18, 1, 13, 8 } }, { { 17, 0, -8, 0 }, { 18, 0, -8, 8 }, { 17, 1, 15, 0 }, { 18, 1, 15, 8 } } };
    const Piece *p;
    u16 k, t = state_clock;
    if (DOWN_(u)) return n;
    if (u->status & PARALYZED) { p = SPARK[t & 1]; k = 4; }
    else if (u->status & ASLEEP) { p = SNORE[(t >> 5) & 3]; k = 2; }
    else if (u->status & CONFUSED) { p = ASK[(t >> 5) & 3]; k = 3; }
    else if (u->status & POISON) { p = BUBBLE[(t >> 4) & 3]; k = 2; }
    else if (u->status & BLIND) return n;       // il se retourne, c'est tout
    else if (u->status & SILENCE) { p = MUTE[(t >> 6) & 1]; k = 4; }
    else return n;
    for (; k-- && p->t != 255; p++, n++) VDP_setSpriteFull(n, x + p->x, y + p->y, SPRITE_SIZE(1, 1), TILE_ATTR_FULL(PAL2, 1, 0, p->flip, TILE_STATE + p->t), n + 1);
    return n;
}

static u8 pose_of(u16 k)
{
    u8 s = team[k].status;
    if (s & FALLEN) return P_DOWN;
    if (s & STONE) return P_STONE;
    if (s & PARALYZED) return stance[k];
    if (s & ASLEEP) return P_DOWN;
    return (s & (BLIND | CONFUSED | POISON)) == BLIND && stance[k] == P_BACK ? P_FACE : stance[k];
}

static void draw(void)
{
    static const s8 BOUNCE[16] = { 4, 9, 13, 16, 18, 19, 18, 16, 13, 9, 4, 0, 3, 5, 3, 0 };
    u16 n = 0;
    if (count.left)
    {
        u16 t = 40 - --count.left;
        s16 y = count.y - (t < 16 ? BOUNCE[t] : 0);
        for (u16 i = 0; i < count.len; i++, n++) VDP_setSpriteFull(n, count.x + (i << 3), y, SPRITE_SIZE(1, 1), TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_DIGIT + count.text[i]), n + 1);
    }
    if (fx.image) for (u16 i = 0; i < fx.n; i++) for (u16 q = 0; q < 4; q++)
    {
        if (fx.image[q] == 0xFFFF) continue;
        s16 x = fx.x[i] + (((q ^ fx.flip) & 1) << 5), y = fx.y[i] + (((q ^ fx.flip) & 2) << 4);
        VDP_setSpriteFull(n, x, y, SPRITE_SIZE(4, 4), TILE_ATTR_FULL(PAL2, 1, fx.flip >> 1, fx.flip & 1, fx.tile + (q << 4)), n + 1);
        n++;
    }
    state_clock++;
    for (u16 k = 0; k < n_team; k++)
    {
        s16 x = home(&team[k]), y = 130 - rise[k] + bump[k];
        u16 pose = pose_of(k), t = TILE_ATTR_FULL(PAL3, 1, 0, 0, team[k].tile + (pose << 2));
        n = put_state(n, &team[k], x, y);
        // au repos, les jambes changent de côté toutes les seize images (02:F347)
        if ((pose == P_BACK || pose == P_FACE) && !rise[k] && !(team[k].status & PARALYZED) && (state_clock & 16))
        {
            VDP_setSpriteFull(n, x, y, SPRITE_SIZE(1, 1), t, n + 1); n++;
            VDP_setSpriteFull(n, x + 8, y, SPRITE_SIZE(1, 1), t + 2, n + 1); n++;
            VDP_setSpriteFull(n, x, y + 8, SPRITE_SIZE(1, 1), (t + 3) | TILE_ATTR_HFLIP_MASK, n + 1); n++;
            VDP_setSpriteFull(n, x + 8, y + 8, SPRITE_SIZE(1, 1), (t + 1) | TILE_ATTR_HFLIP_MASK, n + 1); n++;
        }
        else { VDP_setSpriteFull(n, x, y, SPRITE_SIZE(2, 2), t, n + 1); n++; }
    }
    for (u16 k = 0; k < n_foes; k++) if (foes[k].flies && foes[k].shown && foes[k].hp > 0 && !DOWN_(&foes[k]))
    {
        VDP_setSpriteFull(n, ((foes[k].x + (foes[k].f->w >> 1)) << 3) - 16, 114, SPRITE_SIZE(4, 1), TILE_ATTR_FULL(PAL3, 0, 0, 0, shadow_tile), n + 1);
        n++;
    }
    VDP_setSpriteLink(n - 1, 0);
    VDP_updateSprites(n, DMA_QUEUE);
}
static void pause(u16 n) { while (n--) { draw(); frame(); } }

static void show_count(const Unit *u, u16 v)
{
    char t[6];
    feet(u, &count.x, &count.y);
    uintToStr(v, t, 1);
    for (count.len = 0; count.len < 4 && t[count.len]; count.len++) count.text[count.len] = t[count.len] - '0';
    count.x -= count.len << 2; count.y -= is_foe(u) ? 10 : 24;
    count.left = 40;
}

static void shades(u8 how)                      // 0 : le décor normal, 1 assombri, 2 en plein éclair
{
    static u16 p[16];
    for (u16 i = 0; i < 16; i++) p[i] = how == 2 ? 0x0EEE : how ? (back_pal[i] >> 1) & 0x0666 : back_pal[i];
    PAL_setColors(0, p, 16, DMA_QUEUE);
}
static void shake(s16 v) { VDP_setVerticalScroll(BG_A, v); VDP_setVerticalScroll(BG_B, v); }

// Un effet de l'original (02:F1FE) sur une ou plusieurs cibles : des images de 64x64, leur durée, et quelques commandes
static void effect(u8 e, Unit **t, u16 n)
{
    static u8 page;
    const FxData *f = &fx_data[e];
    const u8 *s = fx_script + f->script;
    bool any = FALSE;
    s16 jolt = 0;
    fx.n = n; fx.image = NULL;
    for (u16 i = 0; i < n; i++)
    {
        s16 x, y;
        feet(t[i], &x, &y);
        fx.x[i] = x - 32; fx.y[i] = y - 64 + (is_foe(t[i]) ? 0 : 32);         // sur le personnage lui-même (mesuré sur la SNES)
        if (fx.y[i] < 0) fx.y[i] = 0;
    }
    PAL_setColors(33, f->pal + 1, 7, DMA_QUEUE);
    for (; s[0] != 0xFF; s += 2)
    {
        if (s[0] & 0x80)
        {
            switch (s[0] & 0x7F)
            {
                case 1: shades(1); break;
                case 2: shades(0); break;
                case 3: shades(2); pause(2); shades(0); break;
                case 4: for (u16 i = 0; i < n; i++) fx.x[i] += (s8) s[1]; break;
                case 5: jolt = 2; break;
                case 6: jolt = 0; break;
                case 8: for (u16 i = 0; i < 48; i++) { shake((i & 2) ? 3 : -3); pause(1); } any = TRUE; break;
                case 0x1D: for (u16 i = 0; i < n; i++) fx.y[i] += (s8) s[1]; break;
            }
            continue;
        }
        const u16 *q = fx_image[s[1]];
        fx.image = NULL;                        // jamais une moitié d'image
        page ^= 64;
        for (u16 i = 0; i < 4; i++) if (q[i] != 0xFFFF) VDP_loadTileData(fx_gfx + ((u32) q[i] << 7), TILE_FX + page + (i << 4), 16, DMA_QUEUE);
        fx.image = q; fx.tile = TILE_FX + page; fx.flip = (s[0] >> 5) & 3;
        for (u16 i = (s[0] & 7) << 2; i; i--) { if (jolt) shake(i & 2 ? jolt : -jolt); pause(1); }
        any = TRUE;
    }
    fx.image = NULL;
    shades(0);
    shake(0);
    if (any) return;
    // aucune image dans l'original : le personnage touché recule sous le coup (relevé image par image)
    static const u8 RECOIL[15] = { 8, 8, 8, 0, 0, 0, 4, 4, 0, 0, 2, 2, 0, 0, 1 };
    if (is_foe(t[0])) { effect(0x3F, t, n); return; }
    for (u16 i = 0; i < 15; i++) { for (u16 k = 0; k < n; k++) bump[t[k] - team] = RECOIL[i]; pause(1); }
    for (u16 k = 0; k < n; k++) bump[t[k] - team] = 0;
}
static void effect1(u8 e, Unit *t) { effect(e, &t, 1); }

static void draw_foe(Unit *u, bool seen)
{
    const FoeData *f = u->f;
    bool on = seen && u->hp > 0 && !DOWN_(u);
    u->shown = seen;
    const u16 *m = f->map + (u16) ((f->maps * (u32) (u->max - u->hp)) / (u->max + 1)) * f->w * f->h;     // une image par palier de vie perdue
    u16 attr = TILE_ATTR_FULL(PAL1, 0, 0, 0, u->tile);
    vu16 *data = (vu16 *) VDP_DATA_PORT;
    VDP_setAutoInc(2);
    for (u16 y = 0; y < f->h; y++)
    {
        *((vu32 *) VDP_CTRL_PORT) = VDP_WRITE_VRAM_ADDR((u32) (VDP_BG_A + ((u->y + y) << 7) + (u->x << 1)));
        for (u16 x = 0; x < f->w; x++, m++) *data = on && *m ? attr + *m : 0;
    }
}

static void show_foe(Unit *u) { draw_foe(u, TRUE); }

// Le nom des monstres au-dessus d'eux pendant qu'on choisit, sur deux lignes s'il est long
static void names(bool on)
{
    #define EDGE(k) TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_UI + (k))
    VDP_fillTileMapRect(BG_A, 0, 0, 0, 40, 4);
    for (u16 k = 0; k < n_foes && on; k++)
    {
        Unit *u = &foes[k];
        if (u->hp <= 0 || DOWN_(u)) continue;
        char a[10];
        const char *b = u->name;
        u16 n = strlen(b), i = 0, x = u->x + (u->f->w >> 1) - 5;
        if (n > 8) for (i = 1; b[i] < 'A' || b[i] > 'Z'; i++) ;
        memcpy(a, b, i); a[i] = 0; b += i; n -= i;
        VDP_fillTileMapRect(BG_A, EDGE(5), x + 1, 0, 8, 1);
        VDP_fillTileMapRect(BG_A, EDGE(5) | 0x1000, x + 1, 3, 8, 1);
        VDP_fillTileMapRect(BG_A, EDGE(4), x, 1, 1, 2);
        VDP_fillTileMapRect(BG_A, EDGE(4) | 0x0800, x + 9, 1, 1, 2);
        VDP_fillTileMapRect(BG_A, TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_FONT_INDEX), x + 1, 1, 8, 2);
        for (u16 c = 0; c < 4; c++) VDP_setTileMapXY(BG_A, EDGE(c), x + (c >> 1) * 9, (c & 1) * 3);
        VDP_drawTextBG(BG_A, a, x + 1, 1);
        VDP_drawTextBG(BG_A, b, x + 1 + (i ? 8 - n : (8 - n) >> 1), i ? 2 : 1);
    }
}

// En blanc, ou caché s'il n'est pas seul : ils ont tous la même palette
static void light(Unit *u, bool on)
{
    static u16 white[16];
    bool alone = TRUE;
    for (u16 i = 0; i < n_foes; i++) if (&foes[i] != u && !DOWN_(&foes[i])) alone = FALSE;
    if (!alone) { draw_foe(u, !on); return; }
    memsetU16(white, 0x0EEE, 16);
    PAL_setColors(17, (on ? white : foe_pal) + 1, 15, DMA_QUEUE);
}

static void status_lines(void)
{
    static const char *const WORD[8] = { "silence", "blind", "poison", "confusion", "sleep", "paralyze", "petrify", "fatal" };
    for (u16 k = 0; k < n_team; k++)
    {
        Unit *u = &team[k];
        u16 x = k ? 22 : 2;
        u8 w = u->c[C_WEAPON];
        if (u == team) w = WEAPON;
        box_text(u->name, x, 24);
        ui_tile(UI_LEV, 3, x + 9, 24); box_num(u->level, x + 12, 24, 2);
        if (w >= 0x20 && w < 0x2F) ui_small(k, w, x + 15, 24);
        box_text("HP", x, 25); ui_gauge(u->hp > 0 ? u->hp : 0, u->max, x + 3, 25, 11);
        // l'état le plus grave, en rouge sur le bord de la fenêtre, comme sur SNES
        s16 i = 7;
        while (i >= 0 && !((u->status >> i) & 1)) i--;
        const char *s = i < 0 ? "" : WORD[i];
        for (u16 c = 0; c < 9; c++) if (*s) ui_put(TILE_ATTR_FULL(PAL2, 1, 0, 0, TILE_FONT_INDEX + *s++ - 32), x + c, 27); else ui_put(TILE_ATTR_FULL(PAL3, 1, 1, 0, TILE_UI + 5), x + c, 27);
        box_num(u->hp > 0 ? u->hp : 0, x + 4, 26, 4); box_text("/", x + 8, 26); box_num(u->max, x + 9, 26, 4);
        if (ammo_of(u->c, w)) box_num(*ammo_of(u->c, w), x + 15, 26, 2); else box_text("  ", x + 15, 26);
    }
}

static void frames(void)
{
    ui_frame(0, 20, 40, 3);
    ui_frame(0, 23, 20, 5); ui_frame(20, 23, 20, 5);
    status_lines();
}

static void say(const char *s, u16 time)
{
    box_text("                                      ", 1, 21);
    box_text(s, 2, 21);
    status_lines();
    joy_new = 0;
    while (time-- && !(joy_new & (BUTTON_A | BUTTON_C))) pause(1);
}
static void say2(const char *a, const char *b, u16 time) { char s[44]; strcpy(s, a); strcat(s, b); say(s, time); }

// La mort d'un monstre (relevée sur la SNES) : sa dernière image, puis ses points s'éteignent en huit fois, toutes les cinq images,
// selon une trame de 8x8. Sur une copie de ses tuiles, car ses semblables se servent des mêmes.
static void dissolve(Unit *u)
{
    static const u8 FIRST[8] = { 5, 7, 2, 4, 6, 1, 0, 3 };      // l'étape où chaque point disparaît ; une de moins à chaque ligne
    const FoeData *f = u->f;
    const u16 *m = f->map + (f->maps - 1) * f->w * f->h;
    u16 size = f->w * f->h;
    vu16 *data = (vu16 *) VDP_DATA_PORT;
    for (u16 step = 0; step <= 8; step++)
    {
        u32 keep[8];
        for (u16 y = 0; y < 8; y++) { keep[y] = 0; for (u16 x = 0; x < 8; x++) keep[y] = keep[y] << 4 | (((FIRST[x] - y) & 7) >= step ? 15 : 0); }
        u16 t = shadow_tile + 4;
        for (u16 i = 0; i < size; i++) if (m[i])
        {
            u32 part[8];
            const u32 *s = f->tiles + (m[i] << 3);
            if (u->lut)
            {
                const u8 *b = (const u8 *) s;
                for (u16 k = 0; k < 32; k++) ((u8 *) part)[k] = u->lut[b[k] >> 4] << 4 | u->lut[b[k] & 15];
                s = part;
            }
            for (u16 k = 0; k < 8; k++) part[k] = s[k] & keep[k];
            VDP_loadTileData(part, t++, 1, CPU);
        }
        if (!step)                              // la copie prête, on l'affiche
        {
            t = TILE_ATTR_FULL(PAL1, 0, 0, 0, shadow_tile + 4);
            VDP_setAutoInc(2);
            for (u16 y = 0, i = 0; y < f->h; y++)
            {
                *((vu32 *) VDP_CTRL_PORT) = VDP_WRITE_VRAM_ADDR((u32) (VDP_BG_A + ((u->y + y) << 7) + (u->x << 1)));
                for (u16 x = 0; x < f->w; x++, i++) *data = m[i] ? t++ : 0;
            }
            pause(3);
            sfx(SFX_DEATH);
            pause(2);
        }
        else pause(5);
    }
}

// ---------------------------------------------------------------- calculs

static void advance(Unit *u, bool out)          // un pas vers les monstres, puis retour
{
    s16 *y = &rise[u - team];
    while (out ? *y < 10 : *y > 0) { *y += out ? 2 : -2; pause(1); }
}

static void hurt(Unit *u, s32 damage, u16 defense)
{
    char s[44], t[8];
    s32 n = damage - (defense > 255 ? 255 : defense);
    if (n < 1) n = 1;
    show_count(u, n > 9999 ? 9999 : n);
    u->hp = n >= u->hp ? 0 : u->hp - n;
    u->status &= ~ASLEEP;
    if (!u->hp && !is_foe(u)) u->status |= FALLEN;
    strcpy(s, u->name); strcat(s, ": "); uintToStr(n, t, 1); strcat(s, t); strcat(s, " damage");
    say(s, 45);
    if (is_foe(u))                              // le chiffre d'abord, puis sa mine déconfite
    {
        if (!u->hp) { dissolve(u); u->status |= FALLEN; }
        show_foe(u);
    }
    if (!u->hp) { say2(u->name, is_foe(u) ? " is defeated!" : " falls!", 45); }
}

static void mend(Unit *u, s32 n)
{
    char s[44], t[8];
    if (n > u->max - u->hp) n = u->max - u->hp;
    if (n < 0) n = 0;
    u->hp += n;
    if (n) show_count(u, n);
    strcpy(s, u->name); strcat(s, ": +"); uintToStr(n, t, 1); strcat(s, t); strcat(s, " HP");
    if (is_foe(u)) show_foe(u);
    say(s, 45);
}

static void afflict(Unit *u, u8 what)
{
    static const char *const WORD[8] = { " is silenced!", " is blinded!", " is poisoned!", " is confused!", " falls asleep!", " is paralyzed!", " turns to stone!", " meets its doom!" };
    what &= ~(u8) u->resist & ~u->status;
    if (DOWN_(u)) return;
    for (u16 i = 0; i < 8; i++)
        if (what & (1 << i))
        {
            u->status |= 1 << i;
            if (i == 7) u->hp = 0;
            if (is_foe(u) && i >= 6) show_foe(u);
            say2(u->name, WORD[i], 45);
            if (i >= 6) return;
        }
}

// Les règles qui suivent sont celles de 02:8FA8 à 02:A008, famille d'attaque par famille d'attaque. Un tirage va de 0 à 100 inclus.
static u8 d101(void) { return rnd(101); }
static s16 odds_hit, crit_max;                  // chance de toucher et seuil du coup critique de l'attaque en cours (02:97D9)

static bool roll(const Unit *u, const Unit *t, const Move *m)
{
    s16 h, c = 0;
    if (is_foe(u) == is_foe(t) && !(u->status & CONFUSED)) { odds_hit = 100; crit_max = 0; d101(); d101(); return TRUE; }
    switch (m->kind)
    {
        case K_PUNCH: h = u->acc; c = 5; break;
        case K_SWORD: h = (((u->att + u->spd) >> 3) + 75 + m->acc) / 3 + u->acc / 3; c = 8; break;
        case K_AXE: h = ((u->att >> 2) + 75 + m->acc) / 3 + u->acc / 3; c = 2; break;
        case K_CLAW: h = ((u->spd >> 2) + 75 + m->acc) / 3 + u->acc / 3; c = 16; break;
        case K_BOMB: h = m->acc; break;
        case K_SHOT: h = ((u->spd >> 2) + 75 + m->acc) / 3 + u->acc / 3; c = 20; break;
        case K_PHYS1: case K_PHYS2: h = ((u->spd >> 2) + 75 + u->acc) >> 1; c = 5; break;
        case K_PHYS3: case K_PHYS4: case K_AIL1: case K_PHYS5: h = ((u->att >> 2) + 75 + u->acc) >> 1; c = 5; break;
        case K_PHYS6: h = (((u->att + u->spd) >> 3) + 75 + m->acc + u->acc) >> 1; break;
        case K_PHYS7: h = u->acc; break;
        case K_MULTIPLY: h = 90; break;
        case K_PHYS9: h = 99; c = 48; break;    // une curiosité de l'original : le seuil n'y est pas réglé, et il vaut 48
        default: h = ((u->mag >> 2) + 75 + m->acc) >> 1;
    }
    if (h > 99) h = 99;
    if (u->status & BLIND) h >>= 1;
    // un monstre moins fort que sa cible touche selon l'esquive de celle-ci
    if (is_foe(u) && u->level < t->level && !(is_foe(t) && t->f - foe_data >= 0x42))
        h = 100 - (m->kind == K_PHYS8 || (m->kind >= K_MAGIC3 && m->kind < K_PHYS1) ? t->meva : t->eva);
    odds_hit = h; crit_max = c;
    return h >= d101();
}
static bool half_roll(void) { return (odds_hit >> 1) >= d101(); }

static u16 defense(const Unit *t) { u16 d = t->def; return t->guard ? (d * 2 > 250 ? 250 : d * 2) : d; }
static u16 ward(const Unit *t) { u16 d = t->mag + t->mdef; if (t->guard) d *= 2; return d > 255 ? 255 : d; }

// 9BED : ce que la cible encaisse à moitié, puis le coup critique ; turned : un mort-vivant que l'on veut vider de sa vie
static s32 resisted(const Unit *u, const Unit *t, const Move *m, s32 d, bool *turned)
{
    u8 r = (t->resist >> 8) & m->element;
    if (r)
    {
        if (m->element & 8) { if (turned) *turned = TRUE; }
        else if (m->element == 0x50) { if (r != 0x50) return d; d /= 2; }
        else d /= 2;
    }
    if (m->all || (!is_foe(u) && m->kind >= K_MAGIC1 && m->kind <= K_CURE)) return d;
    if (crit_max >= d101()) { d *= 2; say("Critical hit!", 25); }
    return d;
}

static s32 weakened(const Unit *t, const Move *m, s32 d)        // 9B39 : seulement les monstres
{
    u8 w = t->weak & m->element;
    return is_foe(t) && (m->element == 0x50 ? w == 0x50 : w != 0) ? d * 2 : d;
}

static s32 net(s32 d, u16 def) { d -= def; return d < 1 ? 1 : d; }

// 99FC : certains monstres rendent le coup, ou punissent qui les touche à la main
static void touched(Unit *u, Unit *t, const Move *m, s32 d)
{
    static const u8 STING[4] = { STONE, POISON, PARALYZED, CONFUSED };     // bits 80 à 10
    u8 trait = is_foe(t) ? t->f->trait & 0xF8 : 0;
    if (!trait || DOWN_(t) || DOWN_(u) || (m->element & 1) || m->all || is_foe(u) || (m->kind >= K_MAGIC1 && m->kind <= K_CURE)) return;
    if (!roll(u, t, m)) return;
    if (trait & 8)
    {
        d = d * (d101() + 10) / 100 - u->def;
        if (d <= 0) return;
        say2(t->name, " strikes back!", 35);
        hurt(u, d, 0);
    }
    else for (u16 i = 0; i < 4; i++) if (trait & (0x80 >> i)) { say2(t->name, " retaliates!", 35); afflict(u, STING[i]); return; }
}

// 9C9B : tous les points de vie d'un coup, sauf si la cible y résiste
static bool doomed(const Unit *t) { return !(t->resist & 0x80); }

static void strike(Unit *u, Unit *t, const Move *m, u16 split)
{
    static const char *const MISS = "Missed!", *const NOTHING = "No effect.";
    bool friend = is_foe(u) == is_foe(t) && !(u->status & CONFUSED);
    bool hits = roll(u, t, m), turned = FALSE, special = is_foe(t) && (t->f->trait & 4);
    s32 body = u->max >> 3, d;
    if (is_foe(u) && u->f - foe_data >= 0x44) body /= 10;       // les plus gros monstres ont trop de points de vie pour qu'ils comptent en entier
    s32 blow = ((s32) u->att + m->power + body) * 3 / 2;
    switch (m->kind)
    {
        case K_CURE:
            if (!friend && !is_foe(u))
            {
                if (!hits) { say(MISS, 35); return; }
                if (t->weak & m->element) { d = ((s32) u->mag + m->power) * 6 / split; hurt(t, d, ward(t)); return; }
                if (special) { say(NOTHING, 35); return; }
            }
            mend(t, (s32) (u->mag * 3 / 2 + m->power) * t->max / 100 / split);
            return;
        case K_HEAL:
            if (friend)
            {
                if (t->status & FALLEN) { say(NOTHING, 35); return; }
                t->status = 0; if (is_foe(t)) show_foe(t);
                say2(t->name, " feels better.", 45);
                return;
            }
            if (is_foe(u))
            {
                if (!half_roll()) { say(MISS, 35); return; }
                if (doomed(t)) hurt(t, t->hp, 0); else afflict(t, m->ailment);        // le regard qui pétrifie tue sur le coup, sauf si l'on résiste à la mort
                return;
            }
            if (!hits) { say(MISS, 35); return; }
            if (special || (t->status & 0x7F) == 0x7F) { say(NOTHING, 35); return; }
            { u8 a; do a = 1 << rnd(7); while (t->status & a); if (t->resist & a) say(NOTHING, 35); else afflict(t, a); }        // au hasard
            return;
        case K_LIFE:
            if (friend) { t->status = 0; t->hp = t->max; say2(t->name, " is back on its feet!", 45); return; }
            if (special || t->level > u->level) { say(NOTHING, 35); return; }
            if (!hits || (is_foe(u) && !half_roll())) { say(MISS, 35); return; }
            if (doomed(t)) hurt(t, t->hp, 0); else say(NOTHING, 35);
            return;
        case K_BLAST:
            d = u->max + m->power;
            u->hp = 0; u->status |= FALLEN; if (is_foe(u)) show_foe(u);
            hurt(t, d, defense(t));
            return;
        case K_DRAIN_STAT:
        {
            u8 *s[4] = { &t->att, &t->def, &t->spd, &t->mag }, k = m->power >> 6, plus = is_foe(t) ? 0 : t->c[C_BONUS + k];
            static const char *const WHAT[4] = { "'s attack drops!", "'s defense drops!", "'s speed drops!", "'s magic drops!" };
            if (!hits) { say(MISS, 35); return; }
            hurt(t, 30 * (m->power & 15) / split, defense(t));
            if (DOWN_(t)) return;
            s16 v = *s[k] - plus - ((m->power >> 4) & 3) * 25;
            *s[k] = (v < 0 ? 0 : v) + plus;
            say2(t->name, WHAT[k], 45);
            return;
        }
        case K_PUNCH:
            if (!hits) { say(MISS, 35); return; }
            d = resisted(u, t, m, (u->att + u->spd) * 2, NULL);
            break;
        case K_SWORD: case K_AXE: case K_CLAW: case K_SHOT:
            if (!hits) { say(MISS, 35); return; }
            d = (m->kind == K_SHOT ? u->att * 2 + m->power : u->att + u->spd + m->power) * 2;
            d = weakened(t, m, resisted(u, t, m, d, NULL));
            break;
        case K_BOMB: d = weakened(t, m, m->power * 18 / split); break;
        case K_MAGIC1: case K_MAGIC3: case K_MAGIC9:
            d = ((s32) u->mag + m->power) * (m->kind == K_MAGIC9 ? 9 : 3) / split;
            d = weakened(t, m, resisted(u, t, m, d, NULL));
            hurt(t, d, ward(t));
            return;
        case K_PHYS1: d = resisted(u, t, m, ((s32) u->att + m->power + body / 2) * 2, NULL) / split; break;
        case K_PHYS2: case K_PHYS3: case K_PHYS4: d = resisted(u, t, m, blow, NULL) / split; break;
        case K_AIL1:                            // la mort, ou rien
            if (!hits || !half_roll()) { say(MISS, 35); return; }
            if (doomed(t)) hurt(t, t->hp, 0); else { hurt(t, blow / 2, defense(t)); if (!DOWN_(t)) say2(t->name, " resists death.", 35); }
            return;
        case K_PHYS5: d = blow / 2 / split; break;
        case K_PHYS6:                           // un état, sans dégâts : seule la résistance de la cible l'arrête
            if (special) say(NOTHING, 35);
            else if (m->ailment & ~(t->resist | t->status)) afflict(t, m->ailment);
            else say(NOTHING, 35);
            return;
        case K_PHYS7: case K_PHYS8:
        {
            u16 n = hits;
            for (u16 i = 1; i < m->hits; i++) n += roll(u, t, m);
            if (!n) { say(MISS, 35); return; }
            d = m->kind == K_PHYS7 ? ((s32) u->att + u->spd + m->power) * n : blow / 2 * n / 2;
            d = resisted(u, t, m, d, NULL);
            break;
        }
        case K_PHYS9:                           // vole la vie ; un mort-vivant la vole à son tour
            d = net(resisted(u, t, m, blow / 2, &turned), defense(t));
            if (turned) { hurt(u, d, 0); mend(t, d * d101() / 100); return; }
            if (d > t->hp) d = t->hp;
            hurt(t, d, 0);
            if (t->level <= u->level) mend(u, d * d101() / 100);
            return;
        case K_PURE1: case K_PURE2:
            hurt(t, resisted(u, t, m, net(m->power * 8, defense(t)), NULL), 0);
            afflict(t, m->ailment);
            if (m->id == 0xD0) mend(u, 1000);   // les derniers grands monstres reprennent des forces
            return;
        default: say("Nothing happens.", 35); return;
    }
    // la défense, les dégâts, puis ce qui s'ensuit
    d = net(d, defense(t));
    hurt(t, d, 0);
    if (m->id == 0x8A && !DOWN_(u)) mend(u, 200);
    if (!DOWN_(t) && m->ailment && (m->kind == K_SHOT || ((m->kind == K_CLAW || m->kind == K_PHYS5) && !special && half_roll()))) afflict(t, m->ailment);
    touched(u, t, m, d);
}

// ---------------------------------------------------------------- tours

static u16 alive(Unit *side, u16 n, Unit **out)
{
    u16 k = 0;
    for (u16 i = 0; i < n; i++) if (!DOWN_(&side[i])) out[k++] = &side[i];
    return k;
}

static void foe_turn(Unit *u)
{
    Unit *t[3];
    u16 n = alive(team, n_team, t), total = 0, k, roll;
    const u8 *s = u->f->script, *odds = ODDS[s[0] < 22 ? s[0] : 0];
    if (!n) return;
    for (k = 0; k < 8; k++)
    {
        u8 id = s[1 + k];
        if (id == 0xFF || id < 0x40 || id >= 0x40 + ATTACKS) continue;
        if ((odds[k] & 0x80) && !(u->used & (1 << k))) { u->used |= 1 << k; break; }
        total += odds[k] & 0x7F;
    }
    if (k == 8)
    {
        if (!total) { say2(u->name, " is watching you.", 35); return; }
        roll = rnd(total);
        for (k = 0; k < 7; k++)
        {
            u8 id = s[1 + k], o = odds[k] & 0x7F;
            if (id == 0xFF || id < 0x40 || id >= 0x40 + ATTACKS) continue;
            if (roll < o) break;
            roll -= o;
        }
    }
    u8 id = s[1 + k];
    if (id < 0x40 || id >= 0x40 + ATTACKS) return;
    const AttackData *a = &attack_data[id - 0x40];
    Move m = { a->power, a->kind, a->hits, a->element, a->ailment, a->all == 2 ? rnd(2) : a->all, a->acc, id };
    char line[44];
    strcpy(line, u->name); strcat(line, ": "); strcat(line, item_name[id]); strcat(line, "!");
    sfx(a->sound);
    for (u16 i = 0; i < 2; i++) { light(u, TRUE); pause(3); light(u, FALSE); pause(3); }
    say(line, 24);
    u8 e = a->fx ? a->fx : 0x16;
    if (m.kind == K_CURE) { effect1(0x23, u); strike(u, u, &m, 1); return; }
    if (m.kind == K_HEAL) for (k = 0; k < n_foes; k++) if (!DOWN_(&foes[k]) && foes[k].status) { effect1(0x24, &foes[k]); strike(u, &foes[k], &m, 1); return; }
    if (m.kind == K_MULTIPLY)
    {
        for (k = 0; k < n_foes; k++)
            if (DOWN_(&foes[k]) && foes[k].f == u->f) { foes[k].hp = u->hp; foes[k].status = u->status; show_foe(&foes[k]); say("It multiplied!", 45); return; }
        say("Nothing happens.", 35);
        return;
    }
    if (u->status & CONFUSED) { n = alive(foes, n_foes, t); m.all = 0; }
    if (m.all) { effect(e, t, n); for (k = 0; k < n; k++) strike(u, t[k], &m, n); }
    else { k = rnd(n); effect(e, &t[k], 1); strike(u, t[k], &m, 1); }
}

static u8 mp_kind(u8 id) { return id < 0x18 ? 0 : id < 0x1C ? 1 : 2; }
static bool knows(const Unit *u, u8 id) { return (u->c[C_SPELLS + ((id - 0x14) >> 3)] & (0x80 >> ((id - 0x14) & 7))) != 0; }

static void do_move(Unit *u, u8 id, Unit *t, bool all)
{
    Unit *l[3];
    const Move *m = &OURS[id - 0x15];
    char line[44];
    static const Move BARE = { 0, K_PUNCH, 1, 0, 0, 0, 100, 0 };
    u8 *ammo = ammo_of(u->c, id), sound = OUR_SOUND[id - 0x15];
    strcpy(line, u->name); strcat(line, ": "); strcat(line, item_name[id]);
    u8 e = id == 0x1E ? 0x21 : id + 0x0E;       // le météore de l'original est dessiné par le décor : ici, ceux des monstres
    if (ammo && !*ammo)                         // plus rien à lancer : à mains nues (mesuré sur la SNES)
    {
        strcpy(line, u->name); strcat(line, " attacks with bare hands.");
        m = &BARE; e = 0x16; sound = 0x16; all = FALSE;
        ammo = NULL;
    }
    say(line, 1);
    advance(u, TRUE);
    stance[u - team] = P_STRIKE; pause(6);
    if (id < 0x20) u->c[C_MP + mp_kind(id)]--;
    if (ammo) { --*ammo; status_lines(); }
    sfx(sound);
    if (t && !is_foe(t)) { effect1(e, t); strike(u, t, m, 1); return; }
    u16 n = alive(foes, n_foes, l);
    if (!n) return;
    if (all || m->all) { effect(e, l, n); for (u16 i = 0; i < n; i++) strike(u, l[i], m, n); return; }
    if (!t || DOWN_(t))
    {
        t = l[0];                               // le plus mal en point (02:A497)
        for (u16 i = 1; i < n; i++) if (l[i]->hp < t->hp) t = l[i];
    }
    effect1(e, t);
    strike(u, t, m, 1);
}

static void use_move(Unit *u, u8 id, Unit *t, bool all)
{
    do_move(u, id, t, all);
    stance[u - team] = P_BACK;
    advance(u, FALSE);
}

static void mate_turn(Unit *u)
{
    if (u->c[C_MP] && knows(u, 0x17)) for (u16 i = 0; i < n_team; i++) if (team[i].status & FALLEN) { use_move(u, 0x17, &team[i], FALSE); return; }
    if (u->c[C_MP] && knows(u, 0x15)) for (u16 i = 0; i < n_team; i++) if (!DOWN_(&team[i]) && team[i].hp < team[i].max * 2 / 5) { use_move(u, 0x15, &team[i], FALSE); return; }
    if (u->c[C_MP] && knows(u, 0x16)) for (u16 i = 0; i < n_team; i++) if (team[i].status & (STONE | PARALYZED | CONFUSED)) { use_move(u, 0x16, &team[i], FALSE); return; }
    if (!(u->status & SILENCE) && rnd(100) < 35)
        for (u8 id = 0x1F; id >= 0x18; id--) if (knows(u, id) && u->c[C_MP + mp_kind(id)]) { use_move(u, id, NULL, id >= 0x1D || id == 0x18); return; }
    u8 w = u->c[C_WEAPON];
    use_move(u, w >= 0x20 && w < 0x2F ? w : 0x20, NULL, FALSE);
}

// 02:88E0 : une chance de se remettre, mais le tour est perdu quand même ; la confusion, elle, laisse agir
static bool turn_starts(Unit *u)
{
    if (DOWN_(u)) return FALSE;
    if (!(u->status & (PARALYZED | ASLEEP | CONFUSED))) return TRUE;
    if ((u->status & PARALYZED) && d101() < 20) u->status &= ~PARALYZED;
    if ((u->status & ASLEEP) && d101() < 30) u->status &= ~ASLEEP;
    if ((u->status & CONFUSED) && d101() < 40) u->status &= ~CONFUSED;
    if (u->status & PARALYZED) { say2(u->name, " can't move.", 35); return FALSE; }
    if (u->status & ASLEEP) { say2(u->name, " is asleep.", 35); return FALSE; }
    if (u->status & CONFUSED) return TRUE;
    say2(u->name, " feels better.", 35);
    return FALSE;
}
static void poison(Unit *u)                      // 02:886B, à la fin de chaque tour
{
    s32 d = u->max / 20;
    if (DOWN_(u) || !(u->status & POISON) || !d) return;
    say2(u->name, " suffers from poison.", 30);
    hurt(u, d > 99 ? 99 : d, 0);
}

// 02:A654 : il ne sait plus qui frapper ; une fois sur deux, un sort plutôt que son arme
static void stagger(Unit *u)
{
    Unit *at[5];
    u8 id = u->c[C_WEAPON], known[8];
    u16 n = 0, k = alive(team, n_team, at);
    k += alive(foes, n_foes, at + k);
    if (id < 0x20 || id > 0x2E) id = 0x20;
    for (u8 i = 0x18; i < 0x20; i++) if (knows(u, i) && u->c[C_MP + mp_kind(i)]) known[n++] = i;
    if (n && !(u->status & SILENCE) && rnd(2)) id = known[rnd(n)];
    say2(u->name, " is confused!", 35);
    use_move(u, id, at[rnd(k)], FALSE);
}

// ---------------------------------------------------------------- commandes du joueur

static u8 cmd, cmd_id;
static bool cmd_all, manual;                    // manual : le joueur choisit aussi pour le compagnon
static Unit *cmd_at;
enum { C_FIGHT, C_ITEM, C_GUARD, C_RUN };


static bool pick_foe(bool may_all)
{
    Unit *l[3];
    u16 n = alive(foes, n_foes, l), k = 0, t = 0, max = n + (may_all && n > 1);
    if (n == 1) { cmd_at = l[0]; cmd_all = FALSE; return TRUE; }
    for (;;)
    {
        box_text("                                      ", 1, 21);
        box_text("Target:", 2, 21);
        box_text(k == n ? "All" : l[k]->name, 10, 21);
        do
        {
            // la cible clignote
            if (!(t++ & 7)) for (u16 i = 0; i < n; i++) if (k == n || i == k)
                light(l[i], !(t & 8));
            pause(1);
        } while (!joy_new);
        for (u16 i = 0; i < n; i++) light(l[i], FALSE);
        if (joy_new & (BUTTON_RIGHT | BUTTON_DOWN)) k = k + 1 < max ? k + 1 : 0;
        if (joy_new & (BUTTON_LEFT | BUTTON_UP)) k = k ? k - 1 : max - 1;
        if (joy_new & BUTTON_B) return FALSE;
        if (joy_new & (BUTTON_A | BUTTON_C)) { cmd_all = k == n; cmd_at = cmd_all ? NULL : l[k]; return TRUE; }
    }
}

static bool pick_friend(void)
{
    const char *l[2] = { team[0].name, team[1].name };
    cmd_all = FALSE;
    if (n_team == 1) { cmd_at = team; return TRUE; }
    ui_frame(0, 20, 40, 3);
    u16 k = choose_in(l, 2, 2, 4, 21, 14, 1, 0);
    if (k == NONE) return FALSE;
    cmd_at = &team[k];
    return TRUE;
}

// BATTLE, RUN, CONTROL, puis ATTACK, SPELL, ITEM, DEFENSE (scripts 03:B07A et B0F4 de l'original)
static bool command(Unit *u)                    // faux : on revient au choix précédent
{
    static const char *const FIRST[3] = { "BATTLE", "RUN", "CONTROL" }, *const MAIN[4] = { "ATTACK", "SPELL", "ITEM", "DEFENSE" };
    bool hero = u == team;
    u16 k = 0;
    for (;;)
    {
        frames();
        if (hero)
        {
            for (k = 0;;)
            {
                ui_frame(0, 20, 12, 3); ui_frame(12, 20, 9, 3); ui_frame(21, 20, 19, 3);
                ui_tile(manual ? UI_MANUAL : UI_AUTO, manual ? 3 : 2, 33, 21);
                box_text(FIRST[0], 3, 21); box_text(FIRST[1], 15, 21); box_text(FIRST[2], 24, 21);
                u16 x = k == 0 ? 2 : k == 1 ? 14 : 23;
                box_text(">", x, 21);
                do pause(1); while (!joy_new);
                if (joy_new & BUTTON_LEFT) k = k ? k - 1 : 2;
                if (joy_new & BUTTON_RIGHT) k = k < 2 ? k + 1 : 0;
                if (!(joy_new & (BUTTON_A | BUTTON_C))) continue;
                sfx(SFX_OK);
                if (k < 2) break;
                manual = !manual;
            }
            if (k == 1) { cmd = C_RUN; return TRUE; }
        }
        for (k = 0;;)
        {
            const char *l[12];
            char text[12][20];
            u8 id[16];
            u16 n = 0, first = 0;
            frames();
            for (u16 i = 0; i < 4; i++) ui_frame(i * 10, 20, 10, 3);
            if (n_team > 1) box_text(">", hero ? 1 : 21, 24);        // à qui le tour
            k = choose_in(MAIN, 4, 4, 2, 21, 10, 1, k);
            if (k == NONE) { if (hero) break; return FALSE; }
            if (k == 3) { cmd = C_GUARD; return TRUE; }
            if (k == 0)
            {
                if (!hero) id[n++] = u->c[C_WEAPON] >= 0x20 && u->c[C_WEAPON] < 0x2F ? u->c[C_WEAPON] : 0x20;
                else for (u16 i = 0; i < 12; i++) if (bit(A_WEAPONS, i) && (i < 9 || BOMBS)) { if (0x20 + i == WEAPON) first = n; id[n++] = 0x20 + i; }
            }
            if (k == 1 && !(u->status & SILENCE)) for (u8 i = 0x15; i < 0x20; i++) if (knows(u, i)) id[n++] = i;
            if (k == 2) for (u16 i = 0; i < 4; i++) if (M(0xE9E + 2 * i) >= 0x10 && M(0xE9E + 2 * i) < 0x14 && M(0xE9F + 2 * i)) id[n++] = M(0xE9E + 2 * i);
            if (!n) { frames(); say(k == 1 ? "No spell available." : "No item.", 40); continue; }
            u16 was = k;
            for (u16 i = 0; i < n; i++)
            {
                char t[6];
                strcpy(text[i], item_name[id[i]]);
                if (id[i] < 0x14) { strcat(text[i], " x"); uintToStr(count_item(id[i]), t, 1); strcat(text[i], t); }
                else if (ammo_of(u->c, id[i])) { strcat(text[i], " x"); uintToStr(*ammo_of(u->c, id[i]), t, 1); strcat(text[i], t); }
                else if (id[i] < 0x20) { strcat(text[i], "  "); uintToStr(u->c[C_MP + mp_kind(id[i])], t, 1); strcat(text[i], t); }
                l[i] = text[i];
            }
            if (hero || n > 1)
            {
                ui_frame(0, 20, 40, 8);
                k = choose_in(l, n, 2, 3, 21, 19, 1, first);
                frames();
            }
            else k = 0;
            if (k == NONE) { k = was; continue; }
            k = id[k];
            cmd_id = k; cmd_all = FALSE; cmd_at = NULL;
            cmd = k < 0x14 ? C_ITEM : C_FIGHT;
            if (k >= 0x15 && k < 0x20 && !u->c[C_MP + mp_kind(k)]) { sfx(SFX_BAD); say("Not enough magic.", 40); k = was; continue; }
            if (k >= 0x20 && hero) { WEAPON = k; hero_stats(); u->spd = HERO[C_SPD]; u->mag = HERO[C_MAG]; }
            if (k < 0x18) { if (!pick_friend()) { k = was; continue; } }
            else if (!OURS[k - 0x15].all) { if (!pick_foe(k >= 0x19 && k <= 0x1C)) { k = was; continue; } }
            return TRUE;
        }
    }
}

static void use_item(Unit *u)
{
    Unit *t = cmd_at;
    if (!take_item(cmd_id)) return;
    say2(u->name, ": item", 1);
    advance(u, TRUE);
    stance[u - team] = P_STRIKE; pause(6);
    sfx(cmd_id < 0x12 ? SFX_CURE : SFX_ITEM);
    effect1(cmd_id == 0x10 ? 0x23 : cmd_id == 0x11 ? 0x24 : 0x2B, t);
    stance[u - team] = P_BACK;
    advance(u, FALSE);
    switch (cmd_id)
    {
        case 0x10: if (t->status & FALLEN) { say("No effect.", 35); return; } mend(t, t->max / 2); break;
        case 0x11: t->status &= FALLEN; say2(t->name, " feels better.", 45); break;
        case 0x12: memcpy(t->c + C_MP, t->c + C_MAXMP, 3); say2(t->name, " recovers magic.", 45); break;
        case 0x13: t->att = t->c[C_ATT]; t->def = t->c[C_DEF]; t->spd = t->c[C_SPD]; t->mag = t->c[C_MAG]; say2(t->name, " is refreshed.", 45); break;
    }
}

// ---------------------------------------------------------------- un combat

// Décor : un motif de 8x8 tuiles répété sur les lignes 1 à 8, puis le sol
static void scenery(u8 n)
{
    const BackData *b = &back_data[n < BACKS ? n : 0];
    u16 t = TILE_UI - 72;
    if (!n) { memset(back_pal, 0, sizeof back_pal); PAL_setColors(0, back_pal, 16, CPU); return; }       // le dernier boss attend dans le noir
    memcpy(back_pal, b->pal, sizeof back_pal);
    PAL_setColors(0, b->pal, 16, CPU);
    VDP_loadTileData(b->tiles, t, b->ntiles, DMA);
    for (u16 y = 0; y < 19; y++) for (u16 x = 0; x < 40; x++)
    {
        u16 c = y < 8 ? ((y >> 1) << 2 | ((x >> 1) & 3)) : 16;
        VDP_setTileMapXY(BG_B, TILE_ATTR_FULL(PAL0, 0, 0, 0, t) + b->cells[(c << 2) + ((y & 1) << 1) + (x & 1)], x, y + 1);
    }
}

// Tuiles d'un monstre, avec d'autres numéros de couleur s'il partage sa palette
static void load_foe(const FoeData *f, u16 t, const u8 *lut)
{
    if (!lut) { VDP_loadTileData(f->tiles, t, f->ntiles, DMA); return; }
    static u8 both[256];
    u32 part[8 * 8];
    for (u16 i = 0; i < 256; i++) both[i] = lut[i >> 4] << 4 | lut[i & 15];
    for (u16 i = 0; i < f->ntiles; i += 8)
    {
        u16 n = f->ntiles - i < 8 ? f->ntiles - i : 8;
        const u8 *s = (const u8 *) (f->tiles + (i << 3));
        u8 *d = (u8 *) part;
        for (u16 k = n << 5; k--; ) *d++ = both[*s++];
        VDP_loadTileData(part, t + i, n, CPU);
    }
}

static void setup(u8 formation, u8 back)
{
    iris_close(TRUE);
    scene = FALSE;
    u16 t = TILE_BG;
    memset(foes, 0, sizeof foes);
    memset(team, 0, sizeof team);
    VDP_setEnable(FALSE);
    box_close();
    VDP_clearPlane(BG_A, TRUE); VDP_clearPlane(BG_B, TRUE);
    VDP_setHorizontalScroll(BG_A, 0); VDP_setVerticalScroll(BG_A, 0);
    VDP_setHorizontalScroll(BG_B, 0); VDP_setVerticalScroll(BG_B, 0);
    memset(foe_pal, 0, sizeof foe_pal);
    scenery(back);
    const MixData *mix = mix_data;
    while (mix->form != 255 && mix->form != formation) mix++;
    if (mix->form == 255) mix = NULL;
    n_team = HAS_MATE ? 2 : 1;
    for (u16 k = 0; k < n_team; k++)
    {
        Unit *u = &team[k];
        u8 *c = u->c = k ? MATE : HERO;
        u16 who = k ? (PARTNER - 1) % 4 + 1 : 0;
        u->name = k ? mate_name() : hero_name();
        u->hp = word_at(c + C_HP); u->max = word_at(c + C_MAXHP); u->status = c[C_STATUS] & 0x7F;
        if (k) u->status &= ~0x07;
        if (u->hp <= 0) u->hp = 1;
        if (u->hp > u->max) u->hp = u->max;
        u->att = c[C_ATT]; u->def = c[C_DEF]; u->spd = c[C_SPD]; u->mag = c[C_MAG];
        u->mdef = c[C_MDEF]; u->meva = u->eva = c[C_EVA]; u->acc = c[C_ACC]; u->level = c[C_LEVEL];
        if (k) for (u16 i = 0; i < 3; i++) u->resist |= WARD[MATE_WARD[who][i]];
        else for (u16 i = 0; i < 17; i++) if (bit(A_ARMORS, i)) u->resist |= WARD[i];
        u->tile = t;
        for (u16 i = 0; i < POSES; i++, t += 4) VDP_loadTileData(party_gfx[POSES * who + i], t, 4, DMA);
        stance[k] = P_BACK; rise[k] = 0;
    }
    // le héros étourdi au départ d'un combat ne le reste pas
    team[0].status &= POISON | BLIND | SILENCE;
    n_foes = 0;
    for (u16 k = 0; k < 3; k++)
    {
        u8 id = form_data[formation][k];
        if (id == 0xFF || (id & 0x7F) >= FOES) continue;
        Unit *u = &foes[n_foes++];
        const FoeData *f = u->f = &foe_data[id & 0x7F];
        u->name = f->name; u->hp = u->max = f->hp;
        u->att = f->att; u->def = f->def; u->spd = f->spd; u->mag = f->mag; u->mdef = f->mdef; u->meva = f->meva; u->acc = f->acc; u->eva = f->eva;
        u->level = f->level; u->resist = f->resist; u->weak = f->weak;
        u->flies = id >> 7;                     // le grand bit du numéro : il plane, son ombre au sol
        u->tile = t;
        u->lut = mix ? mix->lut[n_foes - 1] : NULL;
        for (u16 i = 0; i < n_foes - 1; i++) if (foes[i].f == f) { u->tile = foes[i].tile; u->lut = foes[i].lut; }
        if (u->tile == t) { load_foe(f, t, u->lut); t += f->ntiles; }
        memcpy(foe_pal, mix ? mix->pal : f->pal, 32);
    }
    foe_pal[0] = 0;
    PAL_setColors(16, foe_pal, 16, CPU);
    VDP_loadTileData(digit_gfx, TILE_DIGIT, 10, DMA);
    VDP_loadTileData(state_gfx, TILE_STATE, 21, DMA);
    static const u16 HUES[8] = { 0xA4A, 0xE0E, 0x48E, 0x222, 0xE64, 0xEEE, 0, 0x00E };       // violet, magenta, orange, contour, bleu, blanc, fond noir, rouge
    PAL_setColors(40, HUES, 8, CPU);
    count.left = 0; fx.image = NULL;
    PAL_setColors(48, party_pal, 16, CPU);
    PAL_setColor(62, ui_color());
    static const u32 SHADE[8] = { 0x00002222, 0x02222222, 0x22222222, 0x22222222, 0x22222222, 0x22222222, 0x02222222, 0x00002222 };
    shadow_tile = t;
    VDP_fillTileData(0x22, t + 1, 2, TRUE);
    VDP_loadTileData(SHADE, t, 1, CPU);
    { u32 b[8]; for (u16 i = 0; i < 8; i++) b[i] = i == 0 || i == 7 ? 0x22220000 : i == 1 || i == 6 ? 0x22222220 : 0x22222222; VDP_loadTileData(b, t + 3, 1, CPU); }
    // comme l'original : tous les quatre-vingts points, autour du milieu
    for (u16 k = 0; k < n_foes; k++) { foes[k].x = 25 - 5 * n_foes + 10 * k - (foes[k].f->w >> 1); foes[k].y = 14 - foes[k].f->h; show_foe(&foes[k]); }
    box_open(8);
    frames();
    bump[0] = bump[1] = 0;
    draw();
    frame();
    u16 full[64];                               // le combat sort du noir, comme l'original
    PAL_getColors(0, full, 64);
    PAL_setColors(0, palette_black, 64, CPU);
    VDP_setEnable(TRUE);
    PAL_fadeInAll(full, 12, FALSE);
}

static void put_back(void)
{
    for (u16 k = 0; k < n_team; k++)
    {
        Unit *u = &team[k];
        put_word(u->c + C_HP, u->hp > 0 ? u->hp : 1);
        u->c[C_STATUS] = k ? 0 : u->status & (POISON | BLIND | SILENCE);
    }
}

static bool alive_one(const Unit *u) { return !DOWN_(u); }

// Qui surprend qui (02:8187) : 0 personne, 1 les monstres, 2 nous. Plus l'écart de niveau est grand, plus c'est fréquent ;
// la somme compte deux fois le deuxième monstre, comme l'original (255 s'il n'existe pas).
static u8 first_blow(u8 group, u8 formation)
{
    if (form_data[formation][3] & 0x80) return 0;
    u8 b = n_foes > 1 ? foes[1].level : 255, theirs = (u8) (foes[0].level + b + b + 3) / n_foes;
    u8 ours = n_team > 1 ? (team[0].level + team[1].level) >> 1 : team[0].level;
    if (theirs == ours) return 0;
    u8 gap = theirs > ours ? theirs - ours : ours - theirs;
    if (gap > 10) gap = 10;
    if (rnd(101) < 100 - 10 * gap) return 0;
    if (theirs < ours) return 2;
    return group < 0x14 ? 1 : 0;                // les monstres ne surprennent que sur les champs de bataille
}

// Réussite d'une fuite (02:8219) : vitesses moyennes des deux camps, de plus en plus facile au fil des tours
static bool flees(u8 formation, u8 round)
{
    if (form_data[formation][3] & 0x40) return FALSE;
    u16 us = 0, them = 0, n = 0;
    for (u16 k = 0; k < n_team; k++) if (alive_one(&team[k])) { us += team[k].spd; n++; }
    if (n) us /= n;
    n = 0;
    for (u16 k = 0; k < n_foes; k++) if (alive_one(&foes[k])) { them += foes[k].spd; n++; }
    if (n) them /= n;
    u16 roll = rnd((u8) (them / 5 * round) + 1);
    return (u8) (them - roll) < us;
}

#ifdef TEST_HOOK
vu16 test_move;
#endif

static bool fight(u8 group, u8 back)
{
    static u8 before[sizeof g.main];
    static const u16 BONUS[3] = { 3, 6, 10 };
    u8 song = music_now(), formation = group_data[group][rnd(3)];
    Unit *l[3], *order[5];
    memcpy(before, g.main, sizeof before);
again:
    { u8 t = ((form_data[formation][3] >> 2) + 1) & 3; if (t) music(t); }
    setup(formation, back);
    say(n_foes > 1 ? "Monsters appear!" : "A monster appears!", 50);
    u8 edge = first_blow(group, formation), round = 0;
    if (edge == 2) say("Strike first!", 50);
    if (edge == 1) say("Unexpected attack!!", 50);
    for (;; edge = 0, round++)
    {
        bool acts = !DOWN_(&team[0]) && !(team[0].status & (ASLEEP | PARALYZED | CONFUSED)), ran = FALSE;
        for (u16 k = 0; k < 2; k++) team[k].guard = 0;
        bool mate = n_team > 1 && manual && !DOWN_(&team[1]) && !(team[1].status & (ASLEEP | PARALYZED | CONFUSED));
        struct { u8 cmd, id; bool all; Unit *at; } plan[2];
        memset(plan, 0, sizeof plan);
        if (edge != 1) names(TRUE);
        for (s16 k = acts ? 0 : 1; k < 2 && edge != 1; k++)
        {
            if (k)
            {
                mate = n_team > 1 && manual && !DOWN_(&team[1]) && !(team[1].status & (ASLEEP | PARALYZED | CONFUSED));
                if (!mate || (acts && plan[0].cmd == C_RUN)) { mate = FALSE; break; }
            }
            if (!command(&team[k])) { k = acts ? -1 : 0; continue; }
            plan[k].cmd = cmd; plan[k].id = cmd_id; plan[k].all = cmd_all; plan[k].at = cmd_at;
        }
        names(FALSE);
        frames();
        if (acts && plan[0].cmd == C_GUARD) { team[0].guard = 1; say2(team[0].name, " defends.", 1); effect1(0x3E, &team[0]); }
        if (mate && plan[1].cmd == C_GUARD) { team[1].guard = 1; say2(team[1].name, " defends.", 1); effect1(0x3E, &team[1]); }
        if (acts && plan[0].cmd == C_RUN)
        {
            if (edge == 2 || flees(formation, round)) ran = TRUE;
            else { say("Can't escape!", 45); edge = 1; }        // fuite ratée : le tour est aux monstres
        }
        // ordre selon la vitesse, avec un peu de hasard ; au premier tour, un camp peut être pris de court
        u16 n = 0, speed[5];
        for (u16 k = 0; k < n_team + n_foes; k++)
        {
            Unit *u = k < n_team ? &team[k] : &foes[k - n_team];
            if (edge && (edge == 1) != is_foe(u)) continue;
            u16 v = !alive_one(u) ? 2 : u->spd, s = v + (v > 1 ? rnd(v >> 1) : 0), i = n++;
            while (i && speed[i - 1] < s) { speed[i] = speed[i - 1]; order[i] = order[i - 1]; i--; }
            speed[i] = s; order[i] = u;
        }
        for (u16 k = 0; k < n && !ran; k++)
        {
            Unit *u = order[k];
            if (!alive(foes, n_foes, l) || !alive(team, n_team, l)) break;
            if (!turn_starts(u)) continue;
            if (!is_foe(u)) { u16 p = u - team; cmd = plan[p].cmd; cmd_id = plan[p].id; cmd_all = plan[p].all; cmd_at = plan[p].at; }
            if (is_foe(u)) foe_turn(u);
            else if (u->status & CONFUSED) stagger(u);
            else if (u != team && !mate) mate_turn(u);
            else if (u == team && !acts) ;
            else if (cmd == C_RUN) ;
            else if (cmd == C_ITEM) use_item(u);
#ifdef TEST_HOOK
            else if (test_move) use_move(u, test_move, &foes[0], FALSE);
#endif
            else if (cmd == C_FIGHT) use_move(u, cmd_id, cmd_at, cmd_all);
        }
        for (u16 k = 0; k < n_team + n_foes && !ran && alive(foes, n_foes, l) && alive(team, n_team, l); k++) poison(k < n_team ? &team[k] : &foes[k - n_team]);
        if (ran) { sfx(0x14); say("Got away!", 50); put_back(); music(song); return FALSE; }
        if (!alive(team, n_team, l))
        {
            const char *const YES[1] = { "Try again" };
            music(0);
            say("Your party has fallen...", 90);
            ui_frame(0, 20, 40, 3);
            choose(YES, 1, 4, 21);
            memcpy(g.main, before, sizeof before);
            heal_party();                       // plus doux que l'original : on repart avec tous ses points de vie
            goto again;
        }
        if (!alive(foes, n_foes, l)) break;
    }
    u32 xp = 0, gold = 0;
    for (u16 k = 0; k < n_foes; k++)
    {
        u16 id = foes[k].f - foe_data, m = BONUS[id < 0x42 ? 0 : id < 0x4A ? 1 : 2];
        xp += foes[k].f->xp * m; gold += foes[k].f->gp * m;
    }
    put_back();
    music(SONG_VICTORY);
    // les trois messages de l'original, avec leurs durées ; l'équipe reste de dos
    char s[44], t[8];
    say("Defeated the enemy.", 136);
    strcpy(s, "Acquired "); uintToStr(xp, t, 1); strcat(s, t); strcat(s, " EXP."); say(s, 52);
    strcpy(s, "Found "); uintToStr(gold, t, 1); strcat(s, t); strcat(s, " GP."); say(s, 136);
    if (group < 0x14 && M(0xFD4 + group) > 1)   // champ de bataille : combats qui restent
    {
        uintToStr(M(0xFD4 + group) - 1, s, 1); strcat(s, " more to go!"); say(s, 104);
    }
    add_gp(gold);
    add_xp(xp);
    music(song);
    return TRUE;
}

bool battle(u8 group, u8 back)
{
    quiet = TRUE;
    bool won = fight(group, back);
    quiet = FALSE;
    return won;
}
