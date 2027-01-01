// Mystic Quest MD : cartes, déplacements et actions des scripts. Les données viennent de la ROM SNES du joueur.
// Règles d'après le désassemblage de ffmq-info : marche 01:EAB0, saut 01:EF24, armes 01:EC0C, actions 01:B24C.
#include "game.h"

#define WORLD_SPEED 1
static const s8 DX[4] = { 0, 1, 0, -1 }, DY[4] = { -1, 0, 1, 0 };

Obj obj[MAX_OBJ];
s16 hx, hy, px, py;             // héros, en cases et en pixels
u16 joy, joy_new;

static const AreaData *area;
static const MapData *map;
static u8 cells[4096], prop[256];               // copies modifiables : les scripts changent le décor
static u16 meta[512], meta_b[512];
static u16 latch;               // boutons enfoncés depuis la dernière lecture : on peut agir au milieu d'une chute
static u16 pal_now[64];
static bool under;              // le héros (niveau 1) passe sous un pont : 0E8D du jeu d'origine
static u8 facing, layer, step_anim, visible;
static s16 cam_x, cam_y, col0, row0, lift;      // lift : hauteur du héros pendant un saut
static u16 obj_pal[MAX_OBJ + 1], obj_tile[MAX_OBJ + 1], clock, n_obj, place_tile;
static u8 region;                               // salles cachées : seules les cases du même côté que le héros sont visibles (01:F9A3)
static s16 veil_x[2] = { -1, -1 }, veil_y[2];   // cases d'un pont qui cachent le héros
static bool dark;
bool scene, quiet;
static u8 shown[160];                           // lieux visibles sur la carte du monde

// ---------------------------------------------------------------- affichage

static void vram_at(u16 addr) { *((vu32 *) VDP_CTRL_PORT) = VDP_WRITE_VRAM_ADDR((u32) addr); }

#define BAR         4                           // hauteur de la barre d'état
// ---- transitions : la bande de décor autour du héros, préparée en mémoire telle quelle ou en gros pixels de 8 ou 16 (la mosaïque de la SNES)
#define BAND        14                          // hauteur de la bande, en cases
#define TILE_SOLID  980                         // seize tuiles unies, une par couleur
#define TILE_WET    880                         // les jambes du héros dans l'eau
#define TILE_WIDE   700                         // sur la carte du monde : la longue étiquette, puis les flèches
#define TILE_VEIL   (TILE_SOLID + 16)           // seize tuiles noires : les côtés du carré
static u16 band[2][2][BAND * 2][64];            // deux brouillons, deux plans
static u16 flat[2][512];                        // pour chaque bloc des deux plans, ses quatre tuiles réduites à la couleur de leur premier pixel
static s16 band_row[2];                         // première case de la bande dans chaque plan
static s16 iris = -1;                           // demi-côté du carré visible, -1 : tout l'écran

static u16 solid(u16 w)
{
    u16 i = (w & 0x7FF) - TILE_BG;
    if (i >= map->ntiles) return 0;
    const u32 *t = map->tiles + (i << 3);
    u32 line = w & TILE_ATTR_VFLIP_MASK ? t[7] : t[0];
    u16 c = w & TILE_ATTR_HFLIP_MASK ? line & 15 : line >> 28;
    return c ? (w & 0xE000) | (TILE_SOLID + c) : 0;
}

// Un bloc de 2x2 tuiles, à sa place dans un plan de 64x64 tuiles ; over : 1 et 2, la moitié basse ou haute passe devant les personnages
static void put_block(u16 plane, s16 cx, s16 cy, u8 cell, const u16 *table, u8 over)
{
    const u16 *m = table + ((u16) (cell & 0x7F) << 2);
    u16 top = (over & 2) << 14, low = (over & 1) << 15;
    u16 at = plane + ((u16) (cy & 31) << 8) + ((u16) (cx & 31) << 2);
    vu16 *data = (vu16 *) VDP_DATA_PORT;
    vram_at(at);
    *data = m[0] | top;
    *data = m[1] | top;
    vram_at(at + 128);
    *data = m[2] | low;
    *data = m[3] | low;
}

static bool inside(s16 x, s16 y) { return x >= 0 && y >= 0 && x < (s16) map->w && y < (s16) map->h; }
// La carte boucle dans les deux sens (01:F22B) : on sort par le haut, on revient par le bas
static s16 wrap(s16 v, u16 size) { while (v < 0) v += size; while (v >= (s16) size) v -= size; return v; }
static u8 cell_at(s16 x, s16 y) { x = wrap(x, map->w); return cells[mulu(wrap(y, map->h), map->w) + x]; }

static bool sunk;                               // la tour de l'introduction a sombré

// Notre écran montre une case de plus en haut et deux de chaque côté : au bord d'une carte qui ne boucle pas, on prolonge le bord
static s16 edge(s16 v, u16 size, bool loop) { return loop ? v : v < 0 ? 0 : v >= (s16) size ? (s16) size - 1 : v; }

static void put_cell(s16 x, s16 y)
{
    bool cloud = area->mode == 4;               // la tour de l'introduction occupe la moitié droite de sa carte
    u8 c = cell_at(edge(x, cloud ? 32 : map->w, !cloud && (map->loop & 1)), edge(y, map->h, !cloud && (map->loop & 2))), over = 0;
    if ((c ^ region) & 0x80) c = 0;
    else
    {
        over = (prop[(u16) (c & 0x7F) << 1] >> 4) & 7;          // 01:B00F : l'eau cache les jambes, un plafond la tête...
        over = over == 7 || area->mode == 6 ? 0 : over & 3;     // mode 6 : on marche sous l'étage du dessus
        for (u16 i = 0; i < 2; i++) if (veil_x[i] >= 0 && wrap(x, map->w) == veil_x[i] && wrap(y, map->h) == veil_y[i]) over = 3;
    }
    put_block(VDP_BG_A, x, y, c, meta, over);
    if (area->back == 4)                        // les régions inconnues sont sous les nuages
    {
        static const u8 LIFT[3] = { 3, 2, 1 };
        u16 n = 0;
        while (n < 3 && !flag(LIFT[n])) n++;
        put_block(VDP_BG_B, x, y, cloud_data[3 - n][((u16) edge(y, 48, FALSE) << 6) + edge(x, 64, FALSE)], meta_b, 3);
    }
    if (area->back == 2 && !sunk)               // la même carte, décalée ; mode 4 : elle passe devant (la tour de l'introduction)
    {
        c = cell_at(x + area->bx, y + area->by);
        put_block(VDP_BG_B, x, y, area->mode != 4 && (c & 0x80) ? 0 : c, meta_b, area->mode == 4 || area->mode == 6 ? 3 : 0);
    }
}

// Redessine une case de la carte si elle est dans la fenêtre du plan
static void near_cell(s16 x, s16 y)
{
    while (x < col0) x += map->w;
    while (x >= col0 + (s16) map->w) x -= map->w;
    while (y < row0) y += map->h;
    while (y >= row0 + (s16) map->h) y -= map->h;
    VDP_setAutoInc(2);
    if (x < col0 + 22 && y < row0 + 16) put_cell(x, y);
}

static void put_column(s16 x) { for (s16 y = row0; y < row0 + 16; y++) put_cell(x, y); }
static void put_row(s16 y)    { for (s16 x = col0; x < col0 + 22; x++) put_cell(x, y); }

// Ce qui bouge tout seul : tuiles, couleurs et second plan (07:9030, 01:A2A6, 0B:8659)
static u8 live_t[8], live_at[8], glow_t[16], glow_at[16], flow_t;
static s16 flow_x, flow_y;

static void scroll_back(void)
{
    // un second plan de type 3 défile deux fois moins vite, comme sur SNES
    s16 x = area->back == 3 ? (cam_x >> 1) - 20 : cam_x, y = area->back == 3 ? (cam_y >> 1) - 5 + (s8) area->by : cam_y;       // 0B:85BF
    VDP_setHorizontalScroll(BG_B, -(x + flow_x));
    VDP_setVerticalScroll(BG_B, y + flow_y);
}

static void still(void) { memset(live_t, 0, 8); memset(live_at, 0, 8); memset(glow_t, 0, 16); memset(glow_at, 0, 16); }

static void animate(void)
{
    if (area->flow && (area->flowx || area->flowy) && ++flow_t >= area->flow) { flow_t = 0; flow_x += area->flowx; flow_y += area->flowy; scroll_back(); }
    if (clock & 1) return;
    const LiveData *l = live_data + area->live;
    for (u16 i = 0; i < area->nlive && i < 8; i++, l++)
        if (++live_t[i] >= l->period)
        {
            live_t[i] = 0;
            if (++live_at[i] >= l->n) live_at[i] = 0;
            VDP_loadTileData(l->frames + (live_at[i] << 3), l->tile, 1, DMA_QUEUE);
        }
    if (dark) return;
    const GlowData *w = glow_data + area->glow;
    for (u16 i = 0; i < area->nglow && i < 16; i++, w++)
        if (++glow_t[i] >= w->period)
        {
            glow_t[i] = 0;
            if (++glow_at[i] >= w->n) glow_at[i] = 0;
            PAL_setColors(w->at, w->colors + glow_at[i], 1, DMA_QUEUE);
        }
}

static s8 shake_x, shake_y;                     // tremblement de terre : seul le décor bouge, les personnages non
static void camera(bool all)
{
    cam_x = px + 8 - SCREEN_W / 2;      // toujours centrée, comme sur SNES : la carte boucle
    cam_y = py + 8 - FIELD_H / 2;
    s16 c = cam_x >> 4, r = cam_y >> 4;
    VDP_setAutoInc(2);                  // un remplissage par DMA (VDP_clearPlane) le laisse à 1
    if (all)
    {
        col0 = c; row0 = r;
        for (s16 y = r; y < r + 16; y++) put_row(y);
    }
    while (col0 < c) { col0++; put_column(col0 + 21); }
    while (col0 > c) { col0--; put_column(col0); }
    while (row0 < r) { row0++; put_row(row0 + 15); }
    while (row0 > r) { row0--; put_row(row0); }
    VDP_setHorizontalScroll(BG_A, -cam_x - shake_x);
    VDP_setVerticalScroll(BG_A, cam_y + shake_y);
    scroll_back();
}

// Changer de côté : 01:EB2E, dès que le pas commence
static void enter_region(s16 x, s16 y)
{
    if (!g.area || !((cell_at(x, y) ^ region) & 0x80)) return;
    region ^= 0x80;
    camera(TRUE);
}

// Le héros a franchi un bord : même endroit, de l'autre côté
static void wrap_hero(void)
{
    s16 x = wrap(hx, map->w) - hx, y = wrap(hy, map->h) - hy;
    if (!x && !y) return;
    hx += x; hy += y; px += x << 4; py += y << 4;
    if ((x | y) & 31) camera(TRUE); else { col0 += x; row0 += y; }     // le plan de 32 blocs boucle aussi
}

static void wrap_object(Obj *o)
{
    s16 x = wrap(o->x, map->w) - o->x, y = wrap(o->y, map->h) - o->y;
    o->x += x; o->y += y; o->px += x << 4; o->py += y << 4;
}

static u16 box_rows;

// Fenêtres de dialogue, posées sur le plan de la carte près de celui qui parle : 38 tuiles sur 6. Deux au plus, comme sur SNES
#define TALK_H      48
typedef struct { bool on, below; s16 top, tail; } Talk;
static Talk talks[2];
static s16 pane = -1;                           // la fenêtre où l'on écrit ; -1 : la barre du bas, les menus, les combats
static bool covered(s16 y)                      // un sprite de 16 pixels de haut est-il sous une de ces fenêtres ?
{
    for (u16 k = 0; k < 2; k++) if (talks[k].on && y > talks[k].top - 16 && y < talks[k].top + TALK_H) return TRUE;
    return FALSE;
}
static u8 beats[2];
static u16 put_object(u16 n, u16 i, u16 attr)
{
    const Obj *o = &obj[i];
    s16 x = o->px - cam_x, y = o->py - cam_y;
    if (x <= -16) x += map->w << 4; else if (x >= SCREEN_W) x -= map->w << 4;
    if (y <= -16) y += map->h << 4; else if (y >= SCREEN_H) y -= map->h << 4;
    if (area->mode == 4 && ((box_rows && y > FIELD_H - 12 - (s16) (box_rows << 3)) || covered(y) || (iris >= 0 && y < FIELD_H / 2 - iris))) return n;       // sprites prioritaires : pas sur la fenêtre, ni hors du carré
    if (((cell_at(o->x, o->y) ^ region) & 0x80) || !o->on || o->gfx == NONE || x <= -16 || y <= -16 || x >= SCREEN_W || y >= SCREEN_H) return n;
    u16 t = obj_tile[o->gfx];
    u16 beat = o->left ? (o->left >> 3) & 1 : o->pace ? beats[o->pace == 6] : 0;       // 12 ou 6 images par pas, comme sur SNES
    if (o->person) t += ((o->face << 1) + beat) << 2;
    else if (o->open || beat) t += 4;
    VDP_setSpriteFull(n, x, y, SPRITE_SIZE(2, 2), (attr & ~TILE_ATTR_PALETTE_MASK) + obj_pal[o->gfx] + t, n + 1);
    return n + 1;
}

// Villes, tours, champs de bataille... : des sprites, comme sur SNES (01:E641)
#define LAVA_Y      25
static struct { u8 first, n, kind; s16 x, y; u8 step; } trek;                    // des lieux en mouvement : 1 le rocher, 2 l'arbre géant, 3 le bateau
static u8 lava;                                 // morceaux de lave visibles
static u16 put_places(u16 n)
{
    static const u8 FLOW[9][3] = { { 0, 0, 0 }, { 0, 8, 0 }, { 0, 24, 2 }, { 16, 24, 1 }, { 32, 24, 1 }, { 48, 24, 1 }, { 64, 24, 3 }, { 64, 40, 0 }, { 64, 56, 0 } };   // 07:EE65
    for (u16 i = 0; i < lava && n < 78; i++, n++)
        VDP_setSpriteFull(n, px - cam_x + FLOW[i][0], py - cam_y + FLOW[i][1] + LAVA_Y, SPRITE_SIZE(2, 2), TILE_ATTR_FULL(PAL2, 0, 0, 0, place_tile + ((place_blocks - 4 + FLOW[i][2]) << 2)), n + 1);
    s16 mw = map->w << 4, mh = map->h << 4;
    const PlaceData *p = place_data;
    for (u16 i = 0; i < places && n < 78; i++, p++)
    {
        if (!shown[i]) continue;
        s16 x = (p->x << 4) - cam_x, y = (p->y << 4) - cam_y;
        u16 block = p->block, flip = p->flip, k = i - trek.first;
        if (k < trek.n)                         // 01:F706 et F79B : ils ont deux images
        {
            x += trek.x; y += trek.y;
            if (trek.kind == 1 && (trek.step & 1)) block = place_blocks - 6 + (k & 1);
            if (trek.kind == 2 && (trek.step & 1) && (k & 1)) { block = p[k == 1 ? 2 : -2].block; flip = 1; }
            if (trek.kind == 3) block = p[1].block;
        }
        if (x <= -16) x += mw; else if (x >= SCREEN_W) x -= mw;
        if (x <= -16 || x >= SCREEN_W) continue;
        if (y <= -16) y += mh; else if (y >= SCREEN_H) y -= mh;
        if (y <= -16 || y >= SCREEN_H) continue;
        VDP_setSpriteFull(n, x, y, SPRITE_SIZE(2, 2), TILE_ATTR_FULL(p->pal, 0, 0, flip, place_tile + (block << 2)), n + 1);
        n++;
    }
    return n;
}

// Gestes du héros et outils : scripts de l'original (00:F13C à FA6B), quatre tuiles pour le corps et quatre pour l'outil
#define TILE_ACT    (TILE_UI - 160)
#define ACT(a)      (act_data + (a) - 0xF13C)
static u8 pose = NONE8;
static bool shove;                              // il pousse quelque chose
static bool away;                               // 5690 : la caméra part, le héros reste où il est (stay_x, stay_y)
static s16 stay_x, stay_y;
static struct { u8 on, tile, attr; s16 x, y; } tool_part[8];
#define SPARK       156                         // l'étincelle : tuile 0x59 du corps, aux couleurs des outils
static Obj *guest;                              // un personnage qui se sert d'un outil à la place du héros, et vers où (aim)
static u8 aim;
static bool blank, unseen;                      // éclair : aucun personnage ; scène sans le héros
static u16 rope;                                // longueur du grappin

static u16 put_part(u16 n, s16 x, s16 y, u16 tile, u8 attr)
{
    VDP_setSpriteFull(n, x, y, SPRITE_SIZE(1, 1), TILE_ATTR_FULL(PAL3, area->mode == 4, attr >> 7, (attr >> 6) & 1, TILE_ACT + tile), n + 1);
    return n + 1;
}

static struct { u8 w; s16 x; u16 tile; } label[2];
static u16 put_labels(u16 n), mark(u16 n, u16 k, s16 x, s16 y, u16 flip);
static bool road(u16 d);
static u8 prop_at(s16 x, s16 y, u16 k);
static const u32 *wet_gfx;                      // ses jambes à travers l'eau, et leur palette (255 : pas dans cette zone)
static u16 wet_pal = 255;
// Le héros est-il, ou entre-t-il, dans l'eau ou le sable (01:8E86) ? Dès que le pas commence, comme sur SNES
static bool in_water(void)
{
    if (wet_pal > 3 || away || lift) return FALSE;
    s16 x = px - (hx << 4), y = py - (hy << 4);
    return (prop_at(hx + (x > 0) - (x < 0), hy + (y > 0) - (y < 0), 0) & 0x70) == 0x70;
}
static u16 put_veil(u16 n)
{
    s16 side = SCREEN_W / 2 - iris, low = FIELD_H / 2 + iris;
    if (low > SCREEN_H) low = SCREEN_H;
    for (s16 k = 0; k < side; k += 32)          // de l'intérieur vers les bords
    {
        u16 w = side - k >= 32 ? 4 : (side - k + 7) >> 3, a = TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_VEIL);
        for (s16 y = iris < FIELD_H / 2 ? FIELD_H / 2 - iris : 0; y < low; y += 32)
        {
            VDP_setSpriteFull(n, SCREEN_W / 2 - iris - k - (w << 3), y, SPRITE_SIZE(w, 4), a, n + 1); n++;
            VDP_setSpriteFull(n, SCREEN_W / 2 + iris + k, y, SPRITE_SIZE(w, 4), a, n + 1); n++;
        }
    }
    return n;
}
static u16 put_tool(u16 n)
{
    s16 x = (guest ? guest->px : px) - cam_x, y = (guest ? guest->py : py) - cam_y;
    u8 f = guest ? aim : facing;
    for (u16 i = 0; i < 8; i++) if (tool_part[i].on) n = put_part(n, x + tool_part[i].x, y + tool_part[i].y, tool_part[i].tile, tool_part[i].attr);
    if (rope)
        for (u16 k = 8; k < rope; k += 8) n = put_part(n, x + 4 + DX[f] * (s16) k, y + 4 + DY[f] * (s16) k, f & 1 ? 121 : 120, f == UP ? 0x80 : f == RIGHT ? 0x40 : 0);
    return n;
}

static s16 object_at(s16 x, s16 y);
static bool climbing;                           // accroché à un mur par la griffe : de dos, les bras levés, où qu'il aille (01:948D et 94CD)
static bool is_wall(s16 x, s16 y) { return g.area && (prop_at(x, y, 1) & 0x84) == 4; }
static void sprites(void)
{
    if (blank) { VDP_setSpriteFull(0, -32, -32, SPRITE_SIZE(1, 1), 0, 0); VDP_updateSprites(1, DMA_QUEUE); return; }
    u16 n = iris < 0 ? put_labels(0) : 0, attr = TILE_ATTR_FULL(PAL3, area->mode == 4, 0, 0, 0);
    for (u16 k = 0; k < 2; k++) if (talks[k].on)        // la pointe tournée vers celui qui parle
        n = mark(n, 3, talks[k].tail, talks[k].below ? talks[k].top - 2 : talks[k].top + TALK_H - 6, talks[k].below ? TILE_ATTR_VFLIP_MASK : 0);
    n = put_tool(n);
    if (!g.area && iris < 0 && label[0].w && !talks[0].on && !talks[1].on)                  // où peut-on aller ?
    {
        s16 x = px - cam_x, y = py - cam_y;
        static const s8 AT[4][2] = { { 4, -10 }, { 18, 4 }, { 4, 18 }, { -10, 4 } };
        for (u16 d = 0; d < 4; d++) if (node_data[NODE].to[d])
        {
            u16 k = (d & 1) + (road(d) ? (clock >> 4 & 1) << 1 : 4);
            VDP_setSpriteFull(n, x + AT[d][0], y + AT[d][1], SPRITE_SIZE(1, 1), TILE_ATTR_FULL(PAL3, 1, d == DOWN, d == LEFT, TILE_WIDE + 84 + k), n + 1);
            n++;
        }
    }
    if (iris < 0) for (u16 i = 0; i < n_obj; i++) if (obj[i].py > py) n = put_object(n, i, attr);
    s16 hero_x = (away ? stay_x : px) - cam_x, hero_y = (away ? stay_y : py) - cam_y - lift;
    if (area->mode == 4 && ((box_rows && hero_y > FIELD_H - 12 - (s16) (box_rows << 3)) || covered(hero_y))) ;
    else if (visible && shove)                  // arc-bouté : ses propres images, un pas toutes les huit
    {
        static const u8 LEAN[4][2][4] = { { { 0x1C, 0x1D, 0x1E, 0x1F }, { 0x1C, 0x1D, 0x9F, 0x9E } }, { { 0x99, 0x98, 0x9B, 0x9A }, { 0x95, 0x94, 0x97, 0x96 } },
                                          { { 0x10, 0x11, 0x93, 0x92 }, { 0x10, 0x11, 0x12, 0x13 } }, { { 0x18, 0x19, 0x1A, 0x1B }, { 0x14, 0x15, 0x16, 0x17 } } };
        const u8 *q = LEAN[facing][(step_anim >> 3) & 1];
        for (u16 i = 0; i < 4; i++) n = put_part(n, hero_x + ((i & 1) << 3), hero_y + ((i >> 1) << 3), q[i] & 0x7F, q[i] & 0x80 ? 0x40 : 0);
    }
    else if (visible && pose != NONE8)
    {
        const u8 *q = ACT(0xF13C + (pose << 3));
        for (u16 i = 0; i < 4; i++, q += 2) n = put_part(n, hero_x + ((i & 1) << 3), hero_y + ((i >> 1) << 3), q[0], q[1]);
    }
    else if (visible && climbing)
    {
        const u8 *q = ACT(0xF13C + ((0x10 + ((step_anim >> 3) & 1)) << 3));
        for (u16 i = 0; i < 4; i++, q += 2) n = put_part(n, hero_x + ((i & 1) << 3), hero_y + ((i >> 1) << 3), q[0], q[1]);
    }
    else if (visible && in_water())
    {
        u16 f = (facing << 1) + ((step_anim >> 3) & 1), t = attr + obj_tile[0] + (f << 2);      // la tête comme d'habitude, les jambes mélangées à l'eau
        VDP_setSpriteFull(n, hero_x, hero_y, SPRITE_SIZE(1, 1), t, n + 1); n++;
        VDP_setSpriteFull(n, hero_x + 8, hero_y, SPRITE_SIZE(1, 1), t + 2, n + 1); n++;
        VDP_setSpriteFull(n, hero_x, hero_y + 8, SPRITE_SIZE(2, 1), TILE_ATTR_FULL(wet_pal, attr >> 15, 0, 0, TILE_WET + (f << 1)), n + 1); n++;
    }
    else if (visible)
    {
        VDP_setSpriteFull(n, hero_x, hero_y, SPRITE_SIZE(2, 2), attr + obj_tile[0] + (((facing << 1) + ((step_anim >> 3) & 1)) << 2), n + 1);
        n++;
    }
    if (iris >= 0)                              // pendant une transition : le héros, les côtés noirs, puis tout le reste derrière
    {
        n = put_veil(n);
        for (u16 i = 0; i < n_obj && n < 76; i++) if (obj[i].py > py) n = put_object(n, i, attr);
    }
    for (u16 i = 0; i < n_obj && n < 77; i++) if (obj[i].py <= py) n = put_object(n, i, attr);
    if (lift > 8 && n < 77 && !talks[0].on) { n = mark(n, 2, px - cam_x, py - cam_y + 9, 0); n = mark(n, 2, px - cam_x + 8, py - cam_y + 9, TILE_ATTR_HFLIP_MASK); }
    if (!g.area) n = put_places(n);
    if (n) VDP_setSpriteLink(n - 1, 0); else { VDP_setSpriteFull(0, -32, -32, SPRITE_SIZE(1, 1), 0, 0); n = 1; }
    VDP_updateSprites(n, DMA_QUEUE);
}

// Le haut du carré : la fenêtre du VDP, toute noire, jusqu'à la première ligne visible ; le bas : l'écran éteint. Réarmé à chaque trame, même en retard.
// Le compteur de lignes a une interruption de retard, d'où les deux premières
static vu8 cut_step, cut_top, cut_height;
static HINTERRUPT_CALLBACK cut(void)
{
    vu16 *port = (vu16 *) VDP_CTRL_PORT;
    switch (cut_step++)
    {
        case 0: *port = 0x8A00 | cut_top; break;
        case 1: *port = 0x8A00 | cut_height; break;
        case 2: *port = 0x9280 | (28 - BAR); *port = 0x8AFF; break;
        case 3: *port = 0x8134; break;
    }
}
static void cut_again(void)
{
    if (iris < 0) return;
    vu16 *port = (vu16 *) VDP_CTRL_PORT;
    cut_step = 0;
    *port = 0x8174; *port = 0x8A00;
    if (cut_top) *port = 0x921F;
}

void frame(void)
{
    if (iris < 0) SYS_doVBlankProcess();
    else
    {
        s16 top = FIELD_H / 2 - iris, low = FIELD_H / 2 + iris;
        if (top < 2) top = 2;
        if (low > SCREEN_H - 1) low = SCREEN_H - 1;
        VDP_waitVInt();                         // l'écran éteint à mi-hauteur trompe l'attente ordinaire
        cut_top = top - 2; cut_height = low - top - 1;
        cut_again();
        SYS_doVBlankProcessEx(IMMEDIATELY);
    }
    if (scene) animate();
    clock++;
    if (clock % 6 == 0) { beats[1] ^= 1; if (beats[1]) beats[0] ^= 1; }
    u16 now = JOY_readJoypad(JOY_1);
    joy_new = now & ~joy;
    latch |= joy_new;
    joy = now;
}

// Les villageois se promènent (01:AD01) : un sur trois par image, un pas au hasard une fois sur seize
static bool stroll;                             // faux pendant les scènes
static void roam(void)
{
    static u8 turn;
    if (++turn == 3) turn = 0;
    for (u16 i = turn; i < n_obj; i += 3)
    {
        Obj *o = &obj[i];
        if (!o->roam || !o->on) continue;
        if (o->left)                            // 01:AC1F : un, deux ou quatre pixels à la fois, selon l'allure
        {
            u16 v = o->speed > 2 ? 4 : 1 << o->speed;
            o->px += DX[o->face] * (s16) v; o->py += DY[o->face] * (s16) v;
            if (!(o->left -= v)) wrap_object(o);
            continue;
        }
        if (random() & 15) continue;
        u8 d = random() & 3;
        s16 x = o->x + DX[d], y = o->y + DY[d];
        if (!inside(x, y) || (x == hx && y == hy) || object_at(x, y) >= 0 || ((cell_at(x, y) ^ cell_at(o->x, o->y)) & 0x80)) continue;
        u8 a = prop_at(x, y, 0), q = prop_at(x, y, 1);
        if ((q & 0x84) || (a & 7) == 7 || (a & 7) != o->layer || (a & 0x70) == 0x70) continue;
        o->face = d; o->x = x; o->y = y; o->left = 16;
    }
}
static void halt(void)                          // une scène commence : chacun à sa place
{
    stroll = FALSE;
    label[0].w = 0;
    for (u16 i = 0; i < n_obj; i++) if (obj[i].left) { obj[i].left = 0; obj[i].px = obj[i].x << 4; obj[i].py = obj[i].y << 4; }
}

void tick(void) { if (stroll) roam(); camera(FALSE); sprites(); frame(); }
void wait(u16 n) { while (n--) tick(); }

// ---------------------------------------------------------------- texte

// La police de SGDK, avec un fond opaque (couleur 14) pour les boîtes
static void box_font(void)
{
    vu16 *data = (vu16 *) VDP_DATA_PORT;
    VDP_setAutoInc(2);
    for (u16 i = 0; i < FONT_LEN * 16; i++)
    {
        u16 at = TILE_FONT_INDEX * 32 + i * 2;
        *((vu32 *) VDP_CTRL_PORT) = VDP_READ_VRAM_ADDR((u32) at);
        u16 v = *data;
        for (u16 k = 0; k < 16; k += 4) if (!((v >> k) & 15)) v |= 14 << k;
        vram_at(at);
        *data = v;
    }
}

void talk_end(void);
static u16 mark(u16 n, u16 k, s16 x, s16 y, u16 flip);
static u16 ui_lift;                  // ui_lift : la barre d'état reste visible sous les dialogues
static bool talked;

// La police du jeu à la place de celle de SGDK, puis les morceaux de l'interface
static void ui_load(void)
{
    for (u16 i = 0; glyph_code[i]; i++) VDP_loadTileData(glyph_gfx + (i << 3), TILE_FONT_INDEX + glyph_code[i] - 32, 1, CPU);
    VDP_loadTileData(ui_gfx, TILE_UI, ui_tiles, CPU);
}

u16 ui_color(void)
{
    u16 c = word_at(&M(WINDOW_COLOR));
    if (!c) c = 0x5140;                         // la couleur de départ (07:800A)
    return ((((c >> 10) & 31) * 7 + 15) / 31) << 9 | ((((c >> 5) & 31) * 7 + 15) / 31) << 5 | (((c & 31) * 7 + 15) / 31) << 1;
}

#define UI_ATTR(k) TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_UI + (k))
// Dans les menus, les cadres à icônes sont noirs : une seconde copie des 160 tuiles, le fond (14) devenu noir (13)
#define TILE_DARK (TILE_BG + 256)
static u16 ui_dark;
void ui_black(bool on) { ui_dark = on ? TILE_UI - TILE_DARK : 0; }

// Une tuile de l'interface, dans la fenêtre du bas ou dans celle d'un dialogue
void ui_put(u16 attr, u16 x, u16 y)
{
    if (pane < 0) VDP_setTileMapXY(WINDOW, attr - ui_dark, x, y - ui_lift);
    else VDP_setTileMapXY(BG_A, attr, (x + (cam_x >> 3)) & 63, (y + ((cam_y + talks[pane].top) >> 3)) & 63);
}
void ui_tile(u16 k, u16 n, u16 x, u16 y) { while (n--) ui_put(UI_ATTR(k++), x++, y); }

void ui_frame(u16 x, u16 y, u16 w, u16 h)
{
    u16 r = x + w - 1, b = y + h - 1, up = ui_lift;
    if (pane >= 0)
    {
        for (u16 j = y; j <= b; j++) for (u16 i = x; i <= r; i++)
            ui_put(j == y ? UI_ATTR(5) : j == b ? UI_ATTR(5) | 0x1000 : i == x ? UI_ATTR(4) : i == r ? UI_ATTR(4) | 0x0800 : TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_FONT_INDEX), i, j);
        ui_tile(0, 1, x, y); ui_tile(1, 1, x, b); ui_tile(2, 1, r, y); ui_tile(3, 1, r, b);
        return;
    }
    VDP_fillTileMapRect(WINDOW, UI_ATTR(5) - ui_dark, x + 1, y - up, w - 2, 1);
    VDP_fillTileMapRect(WINDOW, UI_ATTR(5) + 0x1000 - ui_dark, x + 1, b - up, w - 2, 1);
    VDP_fillTileMapRect(WINDOW, UI_ATTR(4) - ui_dark, x, y + 1 - up, 1, h - 2);
    VDP_fillTileMapRect(WINDOW, UI_ATTR(4) + 0x0800 - ui_dark, r, y + 1 - up, 1, h - 2);
    VDP_fillTileMapRect(WINDOW, TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_FONT_INDEX) - ui_dark, x + 1, y + 1 - up, w - 2, h - 2);
    ui_tile(0, 1, x, y); ui_tile(1, 1, x, b); ui_tile(2, 1, r, y); ui_tile(3, 1, r, b);
}

void ui_gauge(u32 v, u32 max, u16 x, u16 y, u16 w)
{
    u16 full = max ? v * (w << 3) / max : 0;
    if (v && !full) full = 1;
    while (w--) { u16 n = full > 8 ? 8 : full; ui_tile(UI_GAUGE + n, 1, x++, y); full -= n; }
}

void icon_open(void)
{
    vu16 *data = (vu16 *) VDP_DATA_PORT;
    u16 part[16];
    VDP_loadTileData(icon_gfx, TILE_BG, 256, DMA);
    PAL_setColors(0, icon_pal, 48, CPU);
    VDP_setAutoInc(2);
    for (u16 t = 0; t < 160; t++)
    {
        *((vu32 *) VDP_CTRL_PORT) = VDP_READ_VRAM_ADDR((u32) (TILE_UI + t) << 5);
        for (u16 i = 0; i < 16; i++) part[i] = *data;
        vram_at((TILE_DARK + t) << 5);
        for (u16 i = 0; i < 16; i++)
        {
            u16 v = part[i];
            for (u16 k = 0; k < 16; k += 4) if (((v >> k) & 15) == 14) v ^= 3 << k;
            *data = v;
        }
    }
}

void ui_icon(u8 item, u16 x, u16 y)
{
    u16 t = TILE_ATTR_FULL(icon_line[item & 63], 1, 0, 0, TILE_BG + ((item & 63) << 2));
    VDP_setTileMapXY(WINDOW, t, x, y); VDP_setTileMapXY(WINDOW, t + 1, x + 1, y);
    VDP_setTileMapXY(WINDOW, t + 2, x, y + 1); VDP_setTileMapXY(WINDOW, t + 3, x + 1, y + 1);
}

// Icône d'un objet sur la fenêtre pendant le jeu ou un combat : quatre tuiles par place, ramenées aux couleurs du moment
void ui_small(u16 slot, u8 item, u16 x, u16 y)
{
    static u16 seen[3];
    const u16 *pal = scene ? pal_now + 48 : party_pal, t = TILE_UI + UI_ICONS + (slot << 2);
    u16 key = item + 1;
    for (u16 i = 1; i < 16; i++) key = key * 3 + pal[i];
    if (key != seen[slot])
    {
        u8 lut[16], both[256];
        u32 part[32];
        const u16 *from = icon_pal + (icon_line[item & 63] << 4);
        const u8 *s = (const u8 *) (icon_gfx + ((item & 63) << 5));
        seen[slot] = key;
        lut[0] = 14;
        for (u16 k = 1; k < 16; k++)
        {
            u16 best = 0xFFFF;
            for (u16 i = 1; i < 16; i++)
            {
                if (i == 14) continue;
                s16 r = ((from[k] >> 1) & 7) - ((pal[i] >> 1) & 7), v = ((from[k] >> 5) & 7) - ((pal[i] >> 5) & 7), b = ((from[k] >> 9) & 7) - ((pal[i] >> 9) & 7);
                u16 d = muls(r, r) * 3 + muls(v, v) * 4 + muls(b, b) * 2;
                if (d < best) { best = d; lut[k] = i; }
            }
        }
        for (u16 k = 0; k < 256; k++) both[k] = lut[k >> 4] << 4 | lut[k & 15];
        for (u16 k = 0; k < 128; k++) ((u8 *) part)[k] = both[s[k]];
        VDP_loadTileData(part, t, 4, CPU);
    }
    for (u16 i = 0; i < 4; i++) ui_put(TILE_ATTR_FULL(PAL3, 1, 0, 0, t + i), x + (i & 1), y + (i >> 1));
}

// Munitions d'une arme : bombes, flèches, étoiles ; NULL si elle ne s'use pas
u8 *ammo_of(u8 *c, u8 w) { return (w >= 0x29 && w <= 0x2B) || w == 0x2D || w == 0x2E ? c + 0x30 : NULL; }

static void bar(bool force);
static void sprites(void);

// ---- dialogues (00:B567)
void talk_clear(void) { if (pane >= 0) ui_frame(1, 0, 38, TALK_H >> 3); }

void talk_close(u16 k)
{
    if (!talks[k].on) return;
    talks[k].on = FALSE;
    if (pane == (s16) k) pane = -1;
    s16 y = (cam_y + talks[k].top) >> 4, last = (cam_y + talks[k].top + TALK_H - 1) >> 4, x0 = cam_x >> 4;
    VDP_waitVSync();
    VDP_setAutoInc(2);
    for (; y <= last; y++) for (s16 x = x0; x < x0 + 21; x++) put_cell(x, y);
    sprites();
}
void talk_end(void) { talk_close(1); talk_close(0); pane = -1; }
bool talk_on(u16 k) { return talks[k].on; }
void talk_use(u16 k) { pane = talks[k].on ? (s16) k : -1; }

// Ouvre la fenêtre k près du personnage dont le numéro de dialogue est who (0 : le héros) ; how : 0 au mieux, 1 dessous, 2 au-dessus et au milieu
void talk_open(u16 k, u8 who, u8 how)
{
    const Obj *o = NULL;
    talk_close(k);
    if (box_rows) box_close();
    if (who) for (u16 i = 0; i < n_obj && !o; i++) if (obj[i].on && obj[i].value == who && obj[i].type == 0) o = &obj[i];
    s16 x = (o ? o->px : away ? stay_x : px) - cam_x, y = (o ? o->py : (away ? stay_y : py) - lift) - cam_y;
    if (o)                                      // la carte boucle ; le héros, lui, peut s'envoler hors de l'écran
    {
        if (x <= -16) x += map->w << 4; else if (x >= SCREEN_W) x -= map->w << 4;
        if (y <= -16) y += map->h << 4; else if (y >= FIELD_H) y -= map->h << 4;
    }
    u8 face = o ? o->face : facing;
    bool below = how == 1 || face == UP || face == LEFT;        // un personnage tourné vers nous parle au-dessus de sa tête
    if (how == 2) { x = SCREEN_W / 2 - 8; y = 88; below = FALSE; }
    else
    {
        if (who == 0x0B || who == 0xA7) below = FALSE;
        if (who == 0x01 || who == 0x1B || who == 0x30 || who == 0x31 || who == 0x4E || (who >= 0x77 && who < 0x7B)) { x += 8; below = FALSE; }      // les grands
        if (y < TALK_H) below = TRUE; else if (y > FIELD_H - 16 - TALK_H) below = FALSE;
    }
    if (y < 0) y = 0;
    if (y > FIELD_H - 16) y = FIELD_H - 16;
    s16 top = below ? y + 16 : y - TALK_H;
    const Talk *t = &talks[k ^ 1];
    if (t->on && top < t->top + TALK_H && top + TALK_H > t->top)        // l'autre fenêtre est déjà là
    {
        s16 flip = below ? y - TALK_H : y + 16;
        if (flip >= 0 && flip <= FIELD_H - TALK_H && (flip >= t->top + TALK_H || flip + TALK_H <= t->top)) { top = flip; below = !below; }
        else { below = t->top < FIELD_H / 2 - TALK_H / 2; top = below ? FIELD_H - TALK_H : 0; }
    }
    if (top < 0) top = 0;
    if (top > FIELD_H - TALK_H) top = FIELD_H - TALK_H;
    top = ((cam_y + top) & ~7) - cam_y;         // sur la grille des tuiles
    talks[k].on = TRUE; talks[k].below = below; talks[k].top = top;
    talks[k].tail = x < 12 ? 16 : x > SCREEN_W - 28 ? SCREEN_W - 24 : x + 4;
    pane = k;
    talked = TRUE;
    talk_clear();
    sprites();
}

void box_open(u16 rows)
{
    talk_end();
    talked = TRUE;
    ui_lift = scene && rows <= 28 - BAR ? BAR : 0;
    if (rows != box_rows) { box_rows = rows; box_clear(); VDP_setWindowOnBottom(rows + ui_lift); }
    if (scene) sprites();                       // les étiquettes s'effacent sous la fenêtre
}
void box_close(void) { talk_end(); box_rows = 0; ui_lift = 0; if (scene) { bar(TRUE); VDP_setWindowOnBottom(BAR); } else VDP_setWindowOnBottom(0); }

// L'état le plus grave (poison, silence...), écrit sur le bord du bas comme sur SNES, dans la teinte la plus rouge de la zone
#define TILE_STATUS 860
static void copy_ink(u16 to, u16 from, u16 ink)
{
    u32 t[8];
    VDP_setAutoInc(2);
    *((vu32 *) VDP_CTRL_PORT) = VDP_READ_VRAM_ADDR((u32) from << 5);
    for (u16 i = 0; i < 8; i++) t[i] = *((vu32 *) VDP_DATA_PORT);
    for (u16 i = 0; i < 8; i++) for (u16 k = 0; k < 32; k += 4) if (((t[i] >> k) & 15) == 15) t[i] ^= (u32) (15 ^ ink) << k;
    VDP_loadTileData(t, to, 1, CPU);
}
void status_word(u8 status, u16 slot, u16 x, u16 y)
{
    static const char *const WORD[7] = { "silence", "blind", "poison", "confusion", "sleep", "paralyze", "petrify" };
    const u16 *pal = scene ? pal_now + 48 : party_pal;
    s16 i = 6, best = 999;
    u16 ink = 12, t = TILE_STATUS + 9 * slot;
    while (i >= 0 && !((status >> i) & 1)) i--;
    if (i < 0) return;
    for (u16 k = 1; k < 13; k++)
    {
        s16 r = pal[k] & 14, g = (pal[k] >> 4) & 14, b = (pal[k] >> 8) & 14, d = (14 - r) * 3 + g + b;
        if (d < best) { best = d; ink = k; }
    }
    for (const char *s = WORD[i]; *s; s++, t++, x++) { copy_ink(t, TILE_FONT_INDEX + *s - 32, ink); ui_put(TILE_ATTR_FULL(PAL3, 1, 0, 0, t) + ui_dark, x, y); }
}

// Barre d'état : nom, niveau, vie et arme du héros et de son compagnon
static void bar(bool force)
{
    static u16 seen;
    u8 *c[2] = { HERO, HAS_MATE ? MATE : NULL };
    u16 sum = WEAPON + (PARTNER << 5) + (MATE[C_WEAPON] << 8), up = ui_lift;
    for (u16 k = 0; k < 2; k++) if (c[k]) sum = sum * 5 + word_at(c[k] + C_HP) + word_at(c[k] + C_MAXHP) * 3 + c[k][C_LEVEL] + c[k][0x30] * 7 + c[k][C_STATUS] * 11;
    if (sum == seen && !force) return;
    seen = sum;
    s16 was = pane;
    pane = -1;
    ui_lift = 0;
    for (u16 k = 0; k < 2; k++)
    {
        u16 x = k * 20;
        ui_frame(x, 24, 20, BAR);
        if (!c[k]) continue;
        u8 w = k ? c[k][C_WEAPON] : WEAPON;
        box_text(k ? mate_name() : hero_name(), x + 1, 25);
        ui_tile(UI_LEV, 3, x + 10, 25); box_num(c[k][C_LEVEL], x + 13, 25, 2);
        ui_gauge(word_at(c[k] + C_HP), word_at(c[k] + C_MAXHP), x + 1, 26, 11);
        if (w >= 0x20 && w < 0x2F) ui_small(k, w, x + 16, 25);
        if (ammo_of(c[k], w)) box_num(*ammo_of(c[k], w), x + 13, 26, 2);
        status_word(c[k][C_STATUS], k, x + 1, 27);
    }
    ui_lift = up;
    pane = was;
}
void box_clear(void) { if (box_rows) ui_frame(0, 28 - box_rows, 40, box_rows); }
void box_text(const char *s, u16 x, u16 y) { while (*s) ui_put(TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_FONT_INDEX + (u8) *s++ - 32), x++, y); }
void box_num(u32 n, u16 x, u16 y, u16 w) { char s[12]; uintToStr(n, s, 1); u16 l = strlen(s); while (l < w) { box_text(" ", x++, y); w--; } box_text(s, x, y); }

void message(const char *s)
{
    if (scene) { talk_end(); talk_open(0, 0, 1); box_text(s, strlen(s) < 36 ? (40 - strlen(s)) >> 1 : 2, 2); }
    else { box_open(4); box_clear(); box_text(s, 2, 25); }
    do frame(); while (!(joy_new & (BUTTON_A | BUTTON_B | BUTTON_C)));
    box_close();
}

// Un nouveau compagnon (03:855B, FEF8) : le jingle, et Benjamin qui bondit de joie ; la fenêtre se ferme d'elle-même
void joined(const char *s)
{
    u8 song = music_now();
    talk_end();
    if (scene) bar(FALSE);                      // son nom et sa vie s'affichent aussitôt
    talk_open(0, 0, 1);
    talks[0].tail = -32;                        // sans pointe : personne ne parle
    box_text(s, (40 - strlen(s)) >> 1, 2);
    music(SONG_JOINED);
    wait(80);
    do_action(0x55D0); do_action(0x55E0);
    wait(20);
    do_action(0x54A0);
    wait(12);
    music(song);
    wait(20);
    box_close();
}

// « Found... » : le texte au milieu, l'icône et la quantité dessous (03:878A)
void found(const char *s, u8 icon, u8 qty)
{
    talk_end();
    talk_open(0, 0, 1);
    box_text(s, (40 - strlen(s)) >> 1, 1);
    ui_small(2, icon, qty ? 17 : 19, 3);
    if (qty) { box_text("x", 20, 4); box_num(qty, 21, 4, 1); }
    do frame(); while (!(joy_new & (BUTTON_A | BUTTON_B | BUTTON_C)));
    box_close();
}

// Liste avec curseur, sur cols colonnes écartées de dx ; NONE si B
u16 choose_in(const char *const *list, u16 n, u16 cols, u16 x, u16 y, u16 dx, u16 dy, u16 first)
{
    u16 k = first < n ? first : 0;
    for (u16 i = 0; i < n; i++) box_text(list[i], x + (i % cols) * dx, y + (i / cols) * dy);
    for (;;)
    {
        u16 was = k, cx = x - 1 + (k % cols) * dx, cy = y + (k / cols) * dy;
        box_text(">", cx, cy);
        do frame(); while (!joy_new);
        box_text(" ", cx, cy);
        if (n > cols)
        {
            if (joy_new & BUTTON_UP) k = k >= cols ? k - cols : ((n - 1 - k) / cols) * cols + k;
            if (joy_new & BUTTON_DOWN) k = k + cols < n ? k + cols : k % cols;
        }
        if (cols > 1)
        {
            if (joy_new & BUTTON_LEFT) k = k ? k - 1 : n - 1;
            if (joy_new & BUTTON_RIGHT) k = k + 1 < n ? k + 1 : 0;
        }
        if (joy_new & (BUTTON_B | BUTTON_START)) return NONE;
        if (joy_new & (BUTTON_A | BUTTON_C)) { sfx(SFX_OK); return k; }
        if (k != was && !quiet) sfx(SFX_MOVE);
    }
}

u16 choose(const char *const *list, u16 n, u16 x, u16 y) { return choose_in(list, n, 1, x, y, 0, 1, 0); }

// ---------------------------------------------------------------- décor modifiable (tables 06:B800-BFFF)

#define Z(a) (&zones_bin[(a) - 0xB800])

static void change(u8 n)                        // 01:C589
{
    const u8 *p = Z(0xBA0E) + word_at(Z(0xB93A) + 2 * n);
    u8 x = p[0], y = p[1], w = p[2] >> 4, h = p[2] & 15;
    p += 3;
    for (u16 j = 0; j < h; j++) for (u16 i = 0; i < w; i++, p++) if (inside(x + i, y + j)) cells[mulu(y + j, map->w) + x + i] = *p;
}

static void changes(u8 n)                       // F0 et F1 : plusieurs à la fois
{
    if (n < 0xF0) { change(n); return; }
    for (const u8 *p = n == 0xF0 ? Z(0xB8AD) : Z(0xB8B9); *p != 0xFF; p++) change(*p);
}

static void swap_blocks(u8 n)                   // 01:B743 : des blocs en remplacent d'autres
{
    for (const u8 *p = Z(0xBD78) + word_at(Z(0xBD62) + 2 * n); *p != 0xFF; p += 2)
    {
        memcpy(&meta[(p[0] & 127) << 2], &meta[(p[1] & 127) << 2], 8);
        memcpy(&meta_b[(p[0] & 127) << 2], &meta_b[(p[1] & 127) << 2], 8);
        prop[(p[0] & 127) << 1] = prop[(p[1] & 127) << 1];
        prop[((p[0] & 127) << 1) + 1] = prop[((p[1] & 127) << 1) + 1];
    }
}

// Les lieux visibles : recalculés à l'arrivée, puis chaque fois que la carte change sous nos yeux
static void find_places(void)
{
    if (g.area) return;
    for (u16 i = 0; i < places; i++)
    {
        shown[i] = !place_data[i].flag || flag(place_data[i].flag);
        // champs de bataille : une image tant qu'il reste des combats, une autre ensuite
        if (i >= 0x11 && i < 0x39) shown[i] = (M(0xFD4 + (i - 0x11) % 20) != 0) == (i < 0x25);
    }
}

static void redraw(bool shake)
{
    VDP_waitVSync();
    camera(TRUE);
    if (shake) for (s16 i = 10; i >= 0; i--) { sprites(); frame(); VDP_setVerticalScroll(BG_A, cam_y + ((i & 1) ? i >> 1 : -(i >> 1))); }
    find_places();
    tick();
}

// Murs à bombes (06:B800, drapeaux 0F48) et choses à couper (06:B8CD, drapeaux 0F68), rangés par case
static s16 breakable(u16 table, s16 x, s16 y)
{
    const u8 *p = Z(table), *end = table == 0xB800 ? Z(0xB8AD) : Z(0xB93A);
    x = wrap(x, map->w); y = wrap(y, map->h);
    for (s16 n = 0; p < end && *p != 0xFF; n++, p += 4) if (p[0] == g.area && p[1] == x && p[2] == y) return n;
    return -1;
}

static void broken_already(u16 table, u16 done)
{
    const u8 *p = Z(table), *end = table == 0xB800 ? Z(0xB8AD) : Z(0xB93A);
    for (u16 n = 0; p < end && *p != 0xFF; n++, p += 4) if (p[0] == g.area && bit(done, n)) changes(p[3]);
}


static void break_it(u16 table, u16 done, s16 x, s16 y)
{
    s16 n = breakable(table, x, y);
    if (n < 0) return;
    bit_set(done, n, TRUE);
    changes(Z(table)[4 * n + 3]);
    redraw(TRUE);
}

// ---------------------------------------------------------------- zones

static u8 prop_at(s16 x, s16 y, u16 k) { return prop[((u16) (cell_at(x, y) & 0x7F) << 1) + k]; }

// Le dessus d'un pilier porte le héros : la case prend alors le niveau de l'objet
static s16 top_at(s16 x, s16 y)
{
    x = wrap(x, map->w); y = wrap(y, map->h);
    for (u16 i = 0; i < n_obj; i++) if (obj[i].on && obj[i].solid && obj[i].top && obj[i].push && obj[i].x == x && obj[i].y == y) return i;
    return -1;
}

// Sous un pont ? (le héros est au niveau 1, la case à un niveau plus haut mais on peut passer dessous)
static bool passes(s16 x, s16 y, u8 *level)
{
    u8 p = prop_at(x, y, 0), t = p & 7;
    s16 o = top_at(x, y);
    if (o >= 0 && obj[o].layer != 7 && (!layer || !obj[o].layer || layer == obj[o].layer)) t = obj[o].layer;
    *level = t;
    return layer == 1 && t > 1 && t < 7 && (p & 8);
}

static void veil(u16 i, s16 x, s16 y, bool on)
{
    s16 ox = veil_x[i], oy = veil_y[i];
    x = wrap(x, map->w); y = wrap(y, map->h);
    if (on ? ox == x && oy == y : ox < 0) return;
    veil_x[i] = on ? x : -1; veil_y[i] = y;
    if (ox >= 0) near_cell(ox, oy);
    if (on) near_cell(x, y);
}

static void set_layer(void)
{
    u8 t;
    under = passes(hx, hy, &t);
    if (t != 7 && !under) layer = t;
    veil(0, hx, hy, under);
    veil(1, 0, 0, FALSE);
}

// Au départ d'un pas : la case où l'on va
static void leave_to(s16 x, s16 y)
{
    u8 t;
    enter_region(x, y);
    if (passes(x, y, &t)) veil(1, x, y, TRUE);
}

static bool foe_beaten(u16 i) { return (g.beaten[g.area] >> i) & 1; }

static bool emptied(const ObjData *d) { return d->type == OBJ_CHEST && (d->value < 0x1D ? !flag(0xA9 + d->value) : bit(A_BOXES, d->value)); }

// all : tout replacer (arrivée) ; sinon n'ajouter et n'enlever que ce qui a changé (01:B0C8), comme une porte qui s'ouvre
static void refresh_objects(bool all)
{
    n_obj = area->nobj < MAX_OBJ ? area->nobj : MAX_OBJ;
    const ObjData *d = obj_data + area->obj;
    for (u16 i = 0; i < n_obj; i++, d++)
    {
        Obj *o = &obj[i];
        u8 on = flag(d->flag) && !(d->type == OBJ_BATTLE && foe_beaten(i));
        if (!all && (on != 0) == (o->on != 0)) continue;
        if (!all && !on) { o->on = 0; continue; }
        o->x = d->x; o->y = d->y; o->px = d->x << 4; o->py = d->y << 4;
        o->face = d->facing; o->layer = d->layer; o->solid = d->solid; o->person = d->person; o->push = d->push; o->top = d->top;
        o->type = d->type; o->gfx = d->gfx; o->flag = d->flag; o->value = d->value; o->pace = d->pace; o->roam = d->roam; o->left = 0; o->speed = d->speed; o->look = 0;
        o->open = emptied(d);
        o->on = on != 0;
    }
}

// Étiquettes : le nom du lieu jusqu'au premier pas, l'étage tout le temps (sprites, au-dessus de la barre d'état)
#define TILE_LABEL  900                         // libre partout : décor et personnages s'arrêtent à 505, les gestes du héros commencent à 1024

static void copy_tile(u16 to, u16 from, bool h, bool v)
{
    u32 t[8], o[8];
    VDP_setAutoInc(2);
    *((vu32 *) VDP_CTRL_PORT) = VDP_READ_VRAM_ADDR((u32) from << 5);
    for (u16 i = 0; i < 8; i++) t[i] = *((vu32 *) VDP_DATA_PORT);
    for (u16 i = 0; i < 8; i++)
    {
        u32 a = t[v ? 7 - i : i], b = a;
        if (h) { b = 0; for (u16 k = 0; k < 8; k++, a >>= 4) b = b << 4 | (a & 15); }
        o[i] = b;
    }
    VDP_loadTileData(o, to, 1, CPU);
}

static s16 gold;                                // dans l'étiquette d'un champ de bataille : où est le numéro, en jaune
static void put_label(u16 n, const char *s)
{
    bool wide = !n && !g.area;                                  // sur la carte du monde, une étiquette peut être plus longue
    u16 l = strlen(s), t = label[n].tile = wide ? TILE_WIDE : n ? TILE_LABEL + 60 : TILE_LABEL;
    label[n].w = l ? l + 2 : 0;
    if (!l) return;
    if (l > (wide ? 26 : 18)) l = wide ? 26 : 18;
    label[n].w = (l + 2 + 3) & ~3;                              // par sprites de 4 tuiles de large : on centre le texte
    u16 pad = (label[n].w - 2 - l) >> 1;
    label[n].x = n ? SCREEN_W - 8 - (label[n].w << 3) : (SCREEN_W - (label[n].w << 3)) >> 1;
    for (u16 c = 0; c < label[n].w; c++)
    {
        bool left = !c, right = c == label[n].w - 1;
        char ch = c > pad && c <= pad + l ? s[c - 1 - pad] : ' ';
        copy_tile(t++, TILE_UI + (left ? 0 : right ? 2 : 5), FALSE, FALSE);
        if (gold && ch >= '0' && ch <= '9' && c - 1 - pad < gold + 2) copy_ink(t++, TILE_FONT_INDEX + ch - 32, 12);
        else copy_tile(t++, left || right ? TILE_UI + 4 : TILE_FONT_INDEX + ch - 32, right, FALSE);
        copy_tile(t++, TILE_UI + (left ? 1 : right ? 3 : 5), FALSE, !left && !right);
    }
}

// Petites images à nous : flèches des chemins ouverts, ombre du saut
#define TILE_MARK   (TILE_LABEL + 72)
#define TILE_ARROW  (TILE_WIDE + 84)
static void marks_load(void)
{
    static const u32 T[4][8] = {
        { 0x000DD000, 0x00DFFD00, 0x00DFFD00, 0x0DFFFFD0, 0x0DFFFFD0, 0xDFFFFFFD, 0xDDDDDDDD, 0 },
        { 0xDD000000, 0xDFDD0000, 0xDFFFDD00, 0xDFFFFFD0, 0xDFFFFFD0, 0xDFFFDD00, 0xDFDD0000, 0xDD000000 },
        { 0, 0, 0, 0x00DDDDDD, 0xDDDDDDDD, 0xDDDDDDDD, 0x00DDDDDD, 0 },
        { 0xDEEEEEED, 0xFDEEEEDF, 0xFFDEEDFF, 0xDFFDDFFD, 0x0DFFFFD0, 0x00DFFD00, 0x000DD000, 0 } };
    VDP_loadTileData(T[0], TILE_MARK, 4, CPU);
    // les flèches de la carte : rouges et jaunes tour à tour si le chemin est ouvert, grises sinon (07:EE84, 03:A433)
    static const u8 INK[3] = { 12, 4, 8 };
    if (!g.area) for (u16 i = 0; i < 6; i++) copy_ink(TILE_ARROW + i, TILE_MARK + (i & 1), INK[i >> 1]);
    for (u16 i = 0; i < 16; i++) { VDP_fillTileData(i * 0x11, TILE_SOLID + i, 1, TRUE); VDP_fillTileData(0xDD, TILE_VEIL + i, 1, TRUE); }
    VDP_setAutoInc(2);
}

static u16 mark(u16 n, u16 k, s16 x, s16 y, u16 flip)
{
    VDP_setSpriteFull(n, x, y, SPRITE_SIZE(1, 1), TILE_ATTR_FULL(PAL3, k != 2 || area->mode == 4, 0, 0, TILE_MARK + k) | flip, n + 1);
    return n + 1;
}

static u16 put_labels(u16 n)
{
    if (box_rows || covered(FIELD_H - 24)) return n;
    for (u16 k = 0; k < 2; k++) for (u16 c = 0; c < label[k].w; c += 4)
    {
        VDP_setSpriteFull(n, label[k].x + (c << 3), FIELD_H - 24, SPRITE_SIZE(4, 3), TILE_ATTR_FULL(PAL3, 1, 0, 0, label[k].tile + c * 3), n + 1);
        n++;
    }
    return n;
}

static void area_label(void)
{
    char f[4] = "";
    u8 n = area->floor;
    if (n >= 10) { u16 v = n - 10; f[0] = v ? '0' + v : 'G'; f[1] = 'F'; f[2] = 0; } else if (n) { f[0] = 'B'; f[1] = '0' + n; f[2] = 0; }
    put_label(0, area->name < place_names ? place_name[area->name] : "");
    put_label(1, f);
}

static bool hush;                               // l'introduction n'affiche pas de nom de lieu
static void node_label(void)
{
    if (hush) { put_label(0, ""); put_label(1, ""); return; }
    const NodeData *n = &node_data[NODE];
    char s[32], t[4];
    put_label(1, "");
    if (NODE <= 0x14) 
    {
        u8 left = M(0xFD3 + NODE);
        if (!left) { put_label(0, "Already cleaned out!"); return; }
        strcpy(s, "Battlefield Round "); uintToStr(left, t, 1); if (left < 10) strcat(s, " "); strcat(s, t); strcat(s, " of 10");
        gold = 18;
        put_label(0, s);
        gold = 0;
    }
    else put_label(0, n->name);
}

// Les couleurs du héros changent d'une zone à l'autre : ses gestes et ses outils aussi
static void act_load(void)
{
    static u8 both[256];
    u32 part[8 * 8];
    const u8 *s = (const u8 *) tool_gfx;
    for (u16 i = 0, n; i < tool_tiles; i += n)
    {
        if (i == 0 || i == 96)
        {
            const u8 *ink = area->ink[i ? 1 : 0];
            for (u16 k = 0; k < 0x78; k++) both[k] = ink[(k >> 4) & 7] << 4 | ink[k & 7];
        }
        n = i < 96 && i + 8 > 96 ? 96 - i : tool_tiles - i < 8 ? tool_tiles - i : 8;
        u8 *d = (u8 *) part;
        for (u16 k = n << 5; k--; ) *d++ = both[*s++];
        VDP_loadTileData(part, TILE_ACT + i, n, CPU);
    }
    s = (const u8 *) (tool_gfx + (0x59 << 3));
    for (u16 k = 0; k < 32; k++) ((u8 *) part)[k] = both[s[k]];
    VDP_loadTileData(part, TILE_ACT + SPARK, 1, CPU);
    s = (const u8 *) (tool_gfx + (0x2D << 3));      // bulles et ampoule : parmi les poses, mais aux couleurs des outils
    for (u16 i = 0x2D; i < 0x40; i++, s += 32)
    {
        if (i > 0x2F && i < 0x38) continue;
        for (u16 k = 0; k < 32; k++) ((u8 *) part)[k] = both[s[k]];
        VDP_loadTileData(part, TILE_ACT + i, 1, CPU);
    }
}

// ---- le carré noir qui se referme sur le héros, et se rouvre (01:85xx ; courbes relevées image par image sur la SNES)
static const u8 SHUT[] = { 1, 5, 9, 13, 17, 21, 26, 30, 35, 40, 45, 50, 55, 60, 65, 70, 76, 81, 87, 93, 98, 104, 110, 116, 122, 255 };
static const u8 SHUT_SLOW[] = { 1, 3, 5, 7, 9, 11, 14, 16, 19, 22, 25, 28, 31, 34, 37, 40, 44, 47, 51, 55, 58, 62, 66, 70, 74, 79, 83, 87, 92, 97, 101, 106, 111, 116, 121, 255 };

static void band_start(void)
{
    s16 by = area->back == 3 ? (cam_y >> 1) - 5 + (s8) area->by : cam_y;
    band_row[0] = cam_y >> 4;
    band_row[1] = (by + flow_y) >> 4;
}

// La couleur de chaque tuile de chaque bloc ; calculée dans le noir, à l'arrivée
static void flat_load(void)
{
    for (u16 i = 0; i < 512; i++) { flat[0][i] = solid(meta[i]); flat[1][i] = solid(meta_b[i]); }
}

// Une ligne de cases en gros pixels : n cases à partir de la colonne x du plan p, tirées de row (large de w)
static void flat_line(u16 (*to)[64], u16 p, u8 level, s16 x, u16 n, const u8 *row, s16 from, u16 w, bool loop, u16 front)
{
    const u16 *table = flat[p];
    s16 at = loop ? wrap(from, w) : from;
    for (; n--; x++, at++)
    {
        if (loop && at >= (s16) w) at -= w;
        u8 c = row[loop ? at : at < 0 ? 0 : at >= (s16) w ? (s16) w - 1 : at];
        if (area->back != 4 || !p) if ((p ? area->mode != 4 && (c & 0x80) && area->back == 2 : (c ^ region) & 0x80)) c = 0;
        const u16 *m = table + ((u16) (c & 0x7F) << 2);
        u16 k = (x & 31) << 1;
        if (level == 1) { to[0][k] = m[0] | front; to[0][k + 1] = m[1] | front; to[1][k] = m[2] | front; to[1][k + 1] = m[3] | front; }
        else to[0][k] = to[0][k + 1] = to[1][k] = to[1][k + 1] = m[0] | front;
    }
}

// Prépare la ligne r de la bande, pour les cases que le carré laissera voir
static void band_line(u16 page, u8 level, u16 r)
{
    u16 skip = level == 1 ? 2 : 5, n = level == 1 ? 17 : 11, front = area->mode == 4 || area->mode == 6 ? 0x8000 : 0;
    s16 x = (cam_x >> 4) + skip, y = band_row[0] + r;
    bool cloud = area->mode == 4, wide = !cloud && (map->loop & 1), tall = !cloud && (map->loop & 2);
    memset(band[page][0][r << 1], 0, 256); memset(band[page][1][r << 1], 0, 256);
    flat_line(&band[page][0][r << 1], 0, level, x, n, cells + mulu(wrap(edge(y, map->h, tall), map->h), map->w), x, cloud ? 32 : map->w, wide, 0);
    if (area->back == 2 && !sunk)
        flat_line(&band[page][1][r << 1], 1, level, x, n, cells + mulu(wrap(y + area->by, map->h), map->w), x + area->bx, map->w, TRUE, front);
    if (area->back == 4)
    {
        static const u8 LIFT[3] = { 3, 2, 1 };
        u16 k = 0;
        while (k < 3 && !flag(LIFT[k])) k++;
        flat_line(&band[page][1][r << 1], 1, level, x, n, cloud_data[3 - k] + ((u16) edge(y, 48, FALSE) << 6), x, 64, FALSE, 0x8000);
    }
    if (area->back == 1 || area->back == 3)
    {
        s16 bx = area->back == 3 ? (cam_x >> 1) - 20 : cam_x;
        x = ((bx + flow_x) >> 4) + skip; y = (band_row[1] + r) & 31;
        if (area->back == 3) { const MapData *b = &map_data[area->arg]; flat_line(&band[page][1][r << 1], 1, level, x, n, b->cells + mulu(y, b->w), x & 31, 32, TRUE, 0); }
        else
        {
            const u16 *m = &flat[1][(u16) (area->arg & 0x7F) << 2];
            for (u16 i = 0; i < n; i++, x++) for (u16 j = 0; j < 4; j++) band[page][1][(r << 1) + (j >> 1)][((x & 31) << 1) + (j & 1)] = level == 1 ? m[j] : m[0];
        }
    }
}

// Relit la bande telle qu'elle est dessinée, écran éteint
static void band_read(u16 page, u16 p)
{
    VDP_setAutoInc(2);
    u16 *d = band[page][p][0];
    for (u16 r = 0; r < BAND * 2; r++)
    {
        *((vu32 *) VDP_CTRL_PORT) = VDP_READ_VRAM_ADDR((u32) ((p ? VDP_BG_B : VDP_BG_A) + ((((band_row[p] << 1) + r) & 63) << 7)));
        for (u16 i = 0; i < 32; i++) { *(u32 *) d = *((vu32 *) VDP_DATA_PORT); d += 2; }
    }
}

static bool two_planes(void) { return area->back == 1 || area->back == 3 || area->back == 4 || (area->back == 2 && !sunk); }
static void band_show(u16 page, u16 p)
{
    if (p && !two_planes()) return;
    u16 r = (band_row[p] & 31) << 1, plane = p ? VDP_BG_B : VDP_BG_A, first = 64 - r < BAND * 2 ? 64 - r : BAND * 2;
    DMA_queueDma(DMA_VRAM, band[page][p][0], plane + (r << 7), first << 6, 2);
    if (first < BAND * 2) DMA_queueDma(DMA_VRAM, band[page][p][first], plane, (BAND * 2 - first) << 6, 2);
}

static void iris_step(u8 inset) { iris = 160 - inset - (inset >> 2); sprites(); frame(); }
static void iris_hint(bool on)
{
    if (on)
    {
        cut_step = 9; cut_top = 0; cut_height = SCREEN_H - 4;
        VDP_fillTileMapRect(WINDOW, TILE_ATTR_FULL(PAL3, 1, 0, 0, TILE_VEIL), 0, 0, 40, 28 - BAR);
        SYS_setHIntCallback(cut);
        SYS_setVIntCallback(cut_again);
        VDP_setBackgroundColor(61);
    }
    VDP_setHInterrupt(on);
    if (!on) { SYS_setVIntCallback(NULL); VDP_setHIntCounter(255); VDP_setWindowOnBottom(BAR); VDP_setBackgroundColor(0); }
}

void iris_close(bool slow)
{
    if (!scene || dark) return;
    const u8 *p = slow ? SHUT_SLOW : SHUT;
    u16 made = 0, done = 0;
    if (box_rows || pane >= 0) box_close();
    band_start();
    iris_hint(TRUE);
    for (; *p != 255; p++)
    {
        // les gros pixels de 8 se préparent d'abord, puis ceux de 16, au milieu seulement
        for (u16 k = 0; k < 2; k++)
        {
            if (made < BAND) band_line(0, 1, made++);
            else if (made < BAND + 8) { band_line(1, 2, made - BAND + 2); made++; }
        }
        if (made >= BAND && *p >= 40 && done < 2) band_show(0, done++);
        else if (made >= BAND + 8 && *p >= 86 && done >= 2 && done < 4) band_show(1, done++ - 2);
        iris_step(*p);
    }
    VDP_waitVInt();
    iris = -1;
    VDP_setEnable(FALSE);
    iris_hint(FALSE);
    PAL_setColors(0, palette_black, 64, CPU);
    dark = TRUE;
}

static void iris_open(void)
{
    s16 k = sizeof SHUT - 2;
    u16 done = 0;
    band_start();
    flat_load();
    band_read(1, 0);
    if (two_planes()) band_read(1, 1);
    memset(band[0], 0, sizeof band[0]);
    for (u16 r = 2; r < 10; r++) band_line(0, 2, r);
    band_show(0, 0); band_show(0, 1);
    iris = 6;
    sprites();
    VDP_waitVInt();
    SYS_doVBlankProcessEx(IMMEDIATELY);
    for (u16 r = 0; r < BAND; r++) band_line(0, 1, r);
    iris = -1;
    PAL_setColors(0, pal_now, 64, CPU);
    iris_hint(TRUE);
    VDP_waitVInt();
    VDP_setEnable(TRUE);
    *((vu16 *) VDP_CTRL_PORT) = 0x8134;         // encore éteint : cut_again l'allumera avec le premier carré
    for (; k >= 0; k--)
    {
        if (SHUT[k] <= 90 && done < 2) band_show(0, done++);
        else if (SHUT[k] <= 44 && done < 4) band_show(1, done++ - 2);
        iris_step(SHUT[k]);
    }
    VDP_waitVInt();
    iris = -1;
    iris_hint(FALSE);
    VDP_setEnable(TRUE);
    sprites();
    SYS_doVBlankProcessEx(IMMEDIATELY);
}

static bool plain;                              // retour du menu : un simple fondu
// Remet tout à l'écran (arrivée dans une zone, retour d'un combat ou du menu)
void draw_area(void)
{
    VDP_setEnable(FALSE);
    PAL_setColors(0, palette_black, 64, CPU);
    scene = TRUE;
    box_close();
    pal_now[62] = ui_color();
    still(); dark = TRUE; marks_load();
    act_load();
    if (wet_pal < 4) VDP_loadTileData(wet_gfx, TILE_WET, 16, CPU);
    VDP_loadTileData(map->tiles, TILE_BG, map->ntiles, DMA);
    u16 t = TILE_BG + map->ntiles;
    for (u16 i = 0; i < area->ngfx && i <= MAX_OBJ; i++)
    {
        const GfxData *f = &gfx_data[area->gfx + i];
        obj_tile[i] = t;
        obj_pal[i] = f->pal << 13;
        for (u16 k = 0; k < f->n; k++, t += 4) VDP_loadTileData(f->frame[k], t, 4, DMA);
    }
    if (!g.area)
    {
        place_tile = t;
        VDP_loadTileData(place_gfx, t, place_blocks << 2, DMA);
        find_places();
    }
    VDP_setAutoInc(2);
    if (area->back == 1)
        for (s16 r = 0; r < 32; r++) for (s16 c = 0; c < 32; c++) put_block(VDP_BG_B, c, r, area->arg, meta_b, 0);
    else if (area->back == 3)
    {
        const MapData *b = &map_data[area->arg];
        for (s16 r = 0; r < 32; r++) for (s16 c = 0; c < 32; c++) put_block(VDP_BG_B, c, r, b->cells[mulu(r, b->w) + c] & 0x7F, meta_b, 0);
    }
    else VDP_clearPlane(BG_B, TRUE);
    camera(TRUE);
    if (g.area) area_label(); else node_label();
    if (plain) { sprites(); frame(); VDP_setEnable(TRUE); PAL_fadeInAll(pal_now, 8, FALSE); }
    else iris_open();
    plain = dark = FALSE;
}

void load_area(u8 no, s16 x, s16 y, u8 f)
{
    iris_close(FALSE);
    scene = FALSE;
    g.area = no;
    area = &area_data[no];
    map = &map_data[area->map];
    memcpy(pal_now, area->pal, sizeof pal_now);
    wet_gfx = area->wet; wet_pal = area->wet_pal;
    for (const AltData *a = alt_data; a->area != 255; a++)
        if (a->area == no && flag(a->flag)) { map = &map_data[a->map]; memcpy(pal_now, a->pal, sizeof a->pal); wet_gfx = a->wet; wet_pal = a->wet_pal; }
    memcpy(cells, map->cells, mulu(map->w, map->h));
    memcpy(meta, map->meta, sizeof meta);
    memcpy(meta_b, map->meta_b, sizeof meta_b);
    memcpy(prop, map->prop, sizeof prop);
    hx = x; hy = y; px = x << 4; py = y << 4;
    music(area->music);
    facing = f; step_anim = 0; visible = !unseen; lift = 0;
    // changements liés aux drapeaux (06:BE77), puis ce que le joueur a cassé
    u8 k = *(Z(0xBE77) + no);
    if (!(k & 0x80))
        for (const u8 *p = Z(0xBF15) + word_at(Z(0xBEE3) + 2 * k); *p != 0xFF; p += 3)
            if (flag(p[0])) { if (p[2] == 0x22) changes(p[1]); else if (p[2] == 0x23) swap_blocks(p[1]); }
    broken_already(0xB800, A_BOMBED);
    broken_already(0xB8CD, A_CUT);
    climbing = is_wall(x, y);
    refresh_objects(TRUE);
    layer = 0;
    away = sunk = FALSE; pose = NONE8;
    region = g.area ? cell_at(hx, hy) & 0x80 : 0;
    flow_x = flow_y = 0;
    col0 = row0 = 0x4000;                       // rien à l'écran : draw_area dessine tout
    veil_x[0] = veil_x[1] = -1;
    set_layer();
    draw_area();
}

void to_world(u8 place)
{
    if (place && place < NODES) NODE = place;
    g.depth = 0;
    memset(g.beaten, 0, sizeof g.beaten);       // les monstres reviennent
    load_area(0, node_data[NODE].x, node_data[NODE].y, DOWN);
    node_label();
}

static void teleport(const TeleData *t)
{
    if (t->area) { load_area(t->area, t->x, t->y, t->facing); return; }
    u8 to = t->place;
    for (u16 i = 1; i < NODES; i++) if (node_data[i].x == t->x && node_data[i].y == t->y) to = i;
    to_world(to);
}

static void push_spot(bool door)
{
    if (g.depth == STACK) { for (u16 i = 1; i < STACK; i++) g.stack[i - 1] = g.stack[i]; g.depth--; }
    g.stack[g.depth].area = g.area;
    g.stack[g.depth].x = hx;
    g.stack[g.depth].y = hy + door;             // on ressort devant la porte
    g.depth++;
}

// ---------------------------------------------------------------- mouvements des scènes

// speed : pixels par image, comme sur SNES (01:1928)
static void hero_step(u8 dir, u8 look, u16 n, u16 speed)
{
    facing = look;
    climbing = FALSE;
    while (n--)
    {
        leave_to(hx + DX[dir], hy + DY[dir]);
        for (u16 i = 0; i < 16; i += speed) { px += DX[dir] * (s16) speed; py += DY[dir] * (s16) speed; step_anim++; tick(); }
        hx += DX[dir]; hy += DY[dir];
        wrap_hero();
    }
    step_anim = 0;
    set_layer();
}

// Le saut de l'original (00:F24C) : 32 images, une pose et une hauteur pour chacune ; n cases, une toutes les 16 images
static void leap(u16 n)
{
    const u8 *p = ACT(0xF254) + word_at(ACT(0xF24C) + (facing << 1));
    for (u16 i = 0; i < 32; i++, p += 3)
    {
        pose = p[0]; lift = -(s8) p[2];
        if (i < n << 4) { px += DX[facing]; py += DY[facing]; }
        tick();
    }
    pose = NONE8; lift = 0;
}

static void hero_leap(u8 dir)                   // 01:C1AA : saut de deux cases
{
    facing = dir;
    enter_region(hx + (DX[dir] << 1), hy + (DY[dir] << 1));
    leap(2);
    hx += DX[dir] << 1; hy += DY[dir] << 1;
    wrap_hero();
    set_layer();
}

static void obj_step(Obj *o, u8 dir, u8 look, u16 n)
{
    o->face = look;
    while (n--)
    {
        // 01:CB53 : allure 0, un pixel toutes les deux images ; 1, 2 et 3 : un, deux ou quatre pixels par image
        static const u8 PER[4] = { 1, 1, 2, 4 };
        for (u16 i = 0; i < 16; i += PER[o->speed]) { o->left = 16 - i; o->px += DX[dir] * PER[o->speed]; o->py += DY[dir] * PER[o->speed]; tick(); if (!o->speed) tick(); }
        o->left = 0;
        o->x += DX[dir]; o->y += DY[dir];
        wrap_object(o);
    }
}

static void glide(u8 dir, u16 n)                // les objets 0 et 1 ensemble
{
    obj[0].face = dir;
    while (n--)
    {
        for (u16 i = 0; i < 8; i++) { for (u16 k = 0; k < 2; k++) { obj[k].px += DX[dir] << 1; obj[k].py += DY[dir] << 1; } tick(); }
        for (u16 k = 0; k < 2; k++) { obj[k].x += DX[dir]; obj[k].y += DY[dir]; }
    }
}

static void fly_away(u8 dir)                    // 01:B66B : le vieil homme (objet 0) et son nuage (1) quittent l'écran
{
    if (n_obj < 2) return;
    obj[0].face = dir;
    for (u16 i = 0; i < (dir & 1 ? 44 : 32); i++)
    {
        for (u16 k = 0; k < 2; k++) { obj[k].px += DX[dir] * (i < 16 ? 2 : 4); obj[k].py += DY[dir] * (i < 16 ? 2 : 4); }
        tick();
    }
    obj[0].on = obj[1].on = 0;
    tick();
}

static void spin(Obj *o)
{
    for (u16 i = 0; i < 8; i++) { if (o) o->face = (o->face + 1) & 3; else facing = (facing + 1) & 3; wait(4); }
}

// ---------------------------------------------------------------- outils (01:9787 épée, 9512 et 953A hache, 9871 griffe, E202 et 9CF3 bombe)

// ---------------------------------------------------------------- gestes des scènes

// Pose d'un personnage : elle prend en mémoire vidéo la place de l'image qu'il montrait. 0-3 : bras tendu, 4 : à terre, 5 : bras écartés, 6 et 7 : perplexe, salut, 8 : bras levés
static void obj_look(Obj *o, u8 k)
{
    if (o->gfx == NONE || !o->person) return;
    const GfxData *f = &gfx_data[area->gfx + o->gfx];
    u16 t = obj_tile[o->gfx];
    if (o->look) { u16 i = (o->look - 1) << 1; VDP_loadTileData(f->frame[i], t + (i << 2), 4, DMA_QUEUE); o->look = 0; }
    if (k == NONE8 || f->pose == 0xFFFF) return;
    VDP_loadTileData(pose_gfx[f->pose][k], t + (o->face << 3), 4, DMA_QUEUE);
    o->look = o->face + 1;
}

static void piece(u16 i, u16 tile, u8 attr, s16 x, s16 y) { tool_part[i].on = 1; tool_part[i].tile = tile; tool_part[i].attr = attr; tool_part[i].x = x; tool_part[i].y = y; }
static void no_piece(void) { for (u16 i = 0; i < 8; i++) tool_part[i].on = 0; }

// Bulle de 16x16 près d'un personnage (NULL : le héros), au coin c (01:C581) ; mirror : la moitié droite est le reflet de la gauche
static void bubble(const Obj *o, u8 c, u16 tile, bool mirror, u16 n)
{
    s16 x = (o ? o->px - px : 0) + (c < 2 ? 10 : -10), y = (o ? o->py - py : 0) + (c == 1 || c == 2 ? 12 : -12);
    for (u16 i = 0; i < 4; i++) piece(i, tile + (mirror ? i >> 1 : i), mirror && (i & 1) ? 0x40 : 0, x + ((i & 1) << 3), y + ((i >> 1) << 3));
    wait(n);
    no_piece();
}

static void turn_round(Obj *o)                  // 01:BDF4, C241
{
    for (u16 i = 0; i < 4; i++) { if (o) o->face = (o->face + 1) & 3; else facing = (facing + 1) & 3; wait(4); }
}

static void emotion(Obj *o, u8 n)               // 45xx et 55xx (01:BD9E, C1E8)
{
    if (n < 4) bubble(o, n, 0x2E, TRUE, 45);                        // « !! »
    else if (n >= 8 && n < 12) bubble(o, n & 3, 0x3C, FALSE, 45);   // « ?? »
    else if (n == 12)                           // il fulmine (01:C8F4)
        for (u16 i = 0; i < 4; i++)
        {
            s16 x = o ? o->px - px : 0, y = (o ? o->py - py : 0) - 4;
            if (!(i & 1)) { piece(0, 0x2D, 0x40, x - 4, y); piece(1, 0x2D, 0, x + 12, y); }
            wait(20);
            no_piece();
        }
    else if (n == 13) turn_round(o);
    else if (n == 14)
    {
        for (u16 i = 0; i < 12; i++) { if (o) o->py -= 2; else lift += 2; tick(); }
        turn_round(o);
        for (u16 i = 0; i < 12; i++) { if (o) o->py += 2; else lift -= 2; tick(); }
    }
}

static void shrug(const Obj *o)                 // les deux mains, de part et d'autre (01:CA4B)
{
    s16 x = o ? o->px - px : 0, y = (o ? o->py - py : 0) + 8;
    for (u16 i = 0; i < 3; i++) { piece(0, 0x58, 0x40, x - 8, y - (i & 1)); piece(1, 0x58, 0, x + 16, y - (i & 1)); wait(44); }
    no_piece();
}

static u8 way(void) { return guest ? aim : facing; }
static void body(u8 k) { if (!guest) pose = k; }
static void guest_cuts(void);
static u16 act_at(u16 table) { return word_at(ACT(table) + (way() << 1)); }

// Le corps et l'outil suivent chacun leur script, image par image
static void swing(u16 n, u16 body_, u16 body_base, u16 tool_, u16 tool_base)
{
    const u8 *b = ACT(body_base) + act_at(body_), *t = ACT(tool_base) + act_at(tool_);
    u8 hold = 0;
    while (n--)
    {
        if (guest)                              // 01:D7B1 : à droite, en haut, à gauche
        {
            if (n == 20 || n == 14 || n == 4) obj_look(guest, n == 20 ? RIGHT : n == 14 ? UP : LEFT);
            if (n == 10) guest_cuts();
        }
        if (hold) hold--; else if (*b & 0x80) hold = *b++ & 0x7F; else body(*b++);
        while (*t != 0xFF)
        {
            if (*t == 0x80) { tool_part[t[1] & 7].on = 0; t += 2; continue; }
            u16 i = t[0] & 7;
            tool_part[i].on = 1; tool_part[i].tile = t[1] == 0x69 ? SPARK : t[1] - 0x10; tool_part[i].attr = t[2]; tool_part[i].x = (s8) t[3]; tool_part[i].y = (s8) t[4];
            t += 5;
        }
        t++;
        tick();
    }
    pose = NONE8;
    for (u16 i = 0; i < 8; i++) tool_part[i].on = 0;
}

static void swing_sword(void) { sfx(SFX_SLASH); swing(16, 0xF3D4, 0xF3DC, 0xF53A, 0xF542); }
static void swing_axe(bool chop) { sfx(SFX_CHOP); swing(21, 0xF3EC, 0xF3F4, chop ? 0xF5EA : 0xF5E2, 0xF5F2); }

static bool has(u8 first, u8 n) { while (n--) if (bit(A_WEAPONS, first + n - 0x20)) return TRUE; return FALSE; }

// Un carré de 16x16 au point (x, y) par rapport au héros ; spread : ses quarts s'écartent
static void square(u16 tile, s16 x, s16 y, s16 spread)
{
    for (u16 i = 0; i < 4; i++)
    {
        tool_part[i].on = tile != 0; tool_part[i].tile = tile + i; tool_part[i].attr = 0;
        tool_part[i].x = x + (i & 1 ? 8 + spread : -spread); tool_part[i].y = y + (i & 2 ? 8 + spread : -spread);
    }
}

// La bombe : posée devant soi, ou lancée à n cases ; une petite, une moyenne ou une grosse explosion
static void blast(u16 kind, s16 x, s16 y)
{
    square(96 + 48 + (kind << 2), x, y, 0);
    for (u16 i = 0; i < 28; i++)                // la mèche se consume
    {
        if (i == 14) body(NONE8);
        tool_part[4].on = i & 2; tool_part[4].tile = SPARK; tool_part[4].attr = 0;
        tool_part[4].x = x + 10 - (i >> 3); tool_part[4].y = y - (kind ? 7 : 3) + (i >> 4);
        tick();
    }
    tool_part[4].on = 0;
    sfx(kind ? SFX_BIG_BOMB : SFX_BOMB);        // 01:E392
    if (kind == 2) { square(96 + 32, x, y, 0); wait(8); }
    if (kind) { square(96 + (kind == 2 ? 36 : 32), x, y, 0); wait(8); square(96 + 40, x, y, 0); wait(8); }
    else { square(96 + 36, x, y, 0); wait(18); }
    for (u16 i = 0; i < 7; i++) { square(96 + 44, x, y, i); tick(); }
    square(0, 0, 0, 0);
}
static void bomb(u16 n)
{
    u8 f = way();
    static const u8 CROUCH[4] = { 0x00, 0x1A, 0x04, 0x1B }, ARC[8] = { 6, 10, 13, 14, 13, 10, 6, 0 };
    u16 kind = n > 1 || WEAPON == 0x2B ? 2 : has(0x2A, 1) ? 1 : 0;
    s16 x = DX[f] << 4, y = DY[f] << 4;
    body(CROUCH[way()]);
    if (WEAPON == 0x2B || n > 1) sfx(SFX_SHOT);
    if (n > 1)
        for (u16 k = 0; k < 8; k++) { square(96 + 48 + (kind << 2), (x * (s16) (n * (k + 1))) >> 3, ((y * (s16) (n * (k + 1))) >> 3) - ARC[k], 0); wait(2); }
    blast(kind, x * (s16) n, y * (s16) n);
    body(NONE8);
}

// La griffe s'élance de n pixels, puis se referme ou revient
static void claw_tip(u16 shut)
{
    u8 f = way();
    static const u8 TILE[4][4] = { { 0, 0, 1, 1 }, { 5, 4, 5, 4 }, { 1, 1, 0, 0 }, { 4, 5, 4, 5 } },
                    ATTR[4][4] = { { 0x80, 0xC0, 0x80, 0xC0 }, { 0x40, 0x40, 0xC0, 0xC0 }, { 0, 0x40, 0, 0x40 }, { 0, 0, 0x80, 0x80 } };
    square(1, DX[f] * (s16) rope, DY[f] * (s16) rope, 0);
    for (u16 i = 0; i < 4; i++) { tool_part[i].tile = 96 + 16 + TILE[f][i] + shut; tool_part[i].attr = ATTR[f][i]; }
}
static void claw_out(u16 n, u8 end)              // end : le bruit au bout de la course
{
    body(0x0C + way());
    sfx(SFX_CLAW);
    for (rope = 4; rope < n; rope += 4) { claw_tip(0); tick(); }
    claw_tip(0); sfx(end); wait(4); claw_tip(2); wait(1); sfx(SFX_CLAW); wait(3);
}
static void claw_in(void) { while (rope > 4) { rope -= 4; claw_tip(2); tick(); } rope = 0; sfx_stop(); square(0, 0, 0, 0); body(NONE8); }

// Sorties propres à certaines cases (01:B458) : une table par type, à partir de 0x16
static void special_exit(u8 t)
{
    static const u16 TABLE[8] = { 0xBDEB, 0xBE1B, 0xBE2F, 0xBE43, 0xBE53, 0xBE5F, 0xBE67, 0xBE6F };
    for (const u8 *p = Z(TABLE[t]); *p != 0xFF; p += 4)
        if (p[0] == g.area) { TeleData d = { p[1], p[3] & 63, p[2], p[3] >> 6, 0 }; sfx(SFX_SPIN); spin(NULL); spin(NULL); if (d.area) load_area(d.area, d.x, d.y, d.facing); return; }
}

static void set_flag(u8 n, bool on) { bit_set(A_FLAGS, n, on); }

// Le gouvernail (01:F595 et F5D5) : du quai à la tour du Destin, ou retour
static void sail(bool there)
{
    static const u8 GO[] = { LEFT, 13, DOWN, 7, LEFT, 3, DOWN, 5, LEFT, 5 }, BACK[] = { RIGHT, 5, UP, 5, RIGHT, 3, UP, 7, RIGHT, 13 };
    const u8 *p = there ? GO : BACK;
    NODE = there ? 55 : 56;
    load_area(0, node_data[NODE].x, node_data[NODE].y, DOWN);
    set_flag(there ? 0x54 : 0x55, FALSE);
    for (u16 i = 0; i < 5; i++, p += 2) hero_step(p[0], p[0], p[1], 1);
    NODE = there ? 56 : 55;
    set_flag(there ? 0x55 : 0x54, TRUE);
    do_action(0x0151);                          // retour sur le pont
}

// ---------------------------------------------------------------- effets des scènes (01:B7B9)

static const u16 PALE_SKY[48] = { [0 ... 47] = 0xCCC };
static u16 dusk[48];                            // la palette du décor, assombrie ou éclaircie
static u32 clay[MAX_OBJ][32];                   // images de personnages en train de changer

// L'écran entier devient blanc n images ; back : la palette à remettre
static const u16 *sky = PALE_SKY;
static void flash_to(u16 n, const u16 *back)
{
    bool was = dark;
    dark = blank = TRUE;
    PAL_setColors(0, sky, 48, DMA_QUEUE);
    wait(n);
    blank = FALSE; dark = was;
    PAL_setColors(0, back, 48, DMA_QUEUE);
}
static void flash(u16 n) { flash_to(n, pal_now); }
static void two_flashes(void) { flash(2); wait(4); flash(2); }

// Les secousses (01:B4F7 et F7A3) ne touchent que le décor, une image sur deux
static void quake(void)
{
    for (u16 i = 0; i < 16; i++) { shake_x = -2; tick(); shake_x = 2; tick(); }
    shake_x = 0;
}
static void thump(u16 n) { while (n--) { shake_y = 2; tick(); shake_y = 0; tick(); } }

static u32 full(u32 v) { v |= v >> 1; v |= v >> 2; v &= 0x11111111; return (v << 4) - v; }       // F partout où un pixel est dessiné
static u32 lightest(const u16 *pal)             // la couleur la plus claire de la palette d'un personnage, huit fois
{
    u16 best = 1, top = 0;
    for (u16 i = 1; i < 16; i++) { u16 s = (pal[i] & 14) + ((pal[i] >> 4) & 14) + ((pal[i] >> 8) & 14); if (s >= top) { top = s; best = i; } }
    return 0x11111111UL * best;
}

// Refait l'image d'un personnage, de k = 0 à 16. GROW : il apparaît ligne par ligne (01:D462) ; MELT : il s'efface de même (01:D0BB) ; TINT : une silhouette blanche prend ses couleurs
enum { GROW, MELT, TINT };
static void mould(const Obj *o, u8 how, u16 k)
{
    static const u16 RANK[4] = { 0x0819, 0xC4D5, 0x3B2A, 0xF7E6 };
    if (o->gfx == NONE) return;
    u16 f = o->person ? o->face << 1 : 0, i = o - obj;
    const u32 *from = gfx_data[area->gfx + o->gfx].frame[f];
    u32 white = lightest(pal_now + (obj_pal[o->gfx] >> 9)), show[8], pale[8], *to = clay[i];
    for (u16 l = 0; l < 8; l++) show[l] = pale[l] = 0;
    if (how == TINT)
        for (u16 l = 0; l < 8; l++)
        {
            u16 m = 0;
            for (u16 c = 0; c < 4; c++) m = (m << 4) | (((RANK[l & 3] >> (12 - (c << 2))) & 15) < k ? 15 : 0);
            show[l] = ((u32) m << 16) | m;
            pale[l] = ~show[l];
        }
    else
    {
        u8 n[8] = { 0 };
        for (u16 j = 0; j < k; j++) { u16 w = how == GROW ? (j * 9) & 7 : ((j * 3) & 15) >> 1; n[w]++; }       // chaque ligne en deux temps
        for (u16 l = 0; l < 8; l++) { u8 q = how == GROW ? n[l] : 2 - n[l]; if (q == 2) show[l] = 0xFFFFFFFF; else if (q == 1) { pale[l] = 0xF0F0F0F0; show[l] = 0x0F0F0F0F; } }
    }
    for (u16 l = 0; l < 32; l++) { u32 v = from[l]; to[l] = (v & show[l & 7]) | (full(v) & white & pale[l & 7]); }
    VDP_loadTileData(to, obj_tile[o->gfx] + (f << 2), 4, DMA_QUEUE);
}

static void appear(u16 i)                       // 463x : à sa place d'origine
{
    const ObjData *od = obj_data + area->obj + i;
    obj[i].x = od->x; obj[i].y = od->y; obj[i].px = od->x << 4; obj[i].py = od->y << 4; obj[i].on = 1;
    obj[i].open = emptied(od);                  // un coffre laissé par un boss vient d'être rempli : il doit se montrer fermé
}

// Les personnages from à from + n s'effacent ligne par ligne ; sway : le Dark King tremble
static void melt_away(u16 from, u16 n, bool sway)
{
    for (u16 i = from; i < from + n && i < n_obj; i++) if (obj[i].on) obj[i].pace = obj[i].open = 0;
    for (u16 k = 1; k <= 16; k++)
    {
        for (u16 i = from; i < from + n && i < n_obj; i++) if (obj[i].on) mould(&obj[i], MELT, k);
        if (sway) shake_x = k & 1 ? 4 : -4;
        tick();
    }
    shake_x = 0;
    for (u16 i = from; i < from + n && i < n_obj; i++) obj[i].on = 0;
    tick();
    for (u16 i = from; i < from + n && i < n_obj; i++) mould(&obj[i], GROW, 16);
}

// 01:B603 : cinq explosions sur le monstre vaincu, puis il disparaît
static void boss_dies(void)
{
    static const s8 AT[5][2] = { { 0, 16 }, { 16, 0 }, { 16, 16 }, { 0, 0 }, { 8, 8 } };
    u16 first = g.area == 0x6B ? 3 : g.area == 0x16 || g.area == 0x2A || g.area == 0x40 ? 1 : 0;
    if (first >= n_obj) return;
    if (first == 3) { two_flashes(); wait(4); two_flashes(); }
    const Obj *o = &obj[first];
    for (u16 i = 0; i < 5; i++)
    {
        s16 x = o->px - px + AT[i][0], y = o->py - py + AT[i][1];
        sfx(SFX_BIG_BOMB);
        square(96 + 36, x, y, 0); wait(6);
        square(96 + 32, x, y, 0); wait(6);
    }
    square(0, 0, 0, 0);
    melt_away(first, 4, first == 3);
}

// ---- le compagnon se sert de ses outils
static void lend(Obj *o, u8 dir) { obj_look(o, NONE8); guest = o; o->face = aim = dir; }
static void give_back(u8 dir) { obj_look(guest, NONE8); guest->face = dir; guest = NULL; tick(); }

static void guest_claw(void)                    // 01:D8B5
{
    lend(&obj[g.area == 0x16 ? 0 : 1], RIGHT);
    obj_look(guest, RIGHT);
    claw_out(96, SFX_CLANK); claw_in();
    give_back(RIGHT);
}
static void guest_axe(u16 i)                    // 01:D6D6 : l'arbre au-dessus de lui
{
    lend(&obj[i], UP);
    swing_axe(TRUE);
    give_back(UP);
}
static void guest_bomb(u16 i, u8 dir)           // 01:D995 : une grenade à quatre cases
{
    lend(&obj[i], dir);
    obj_look(guest, dir);
    sfx(SFX_SHOT);
    for (u16 k = 4; k <= 64; k += 4) { square(96 + 56, DX[dir] * (s16) k, DY[dir] * (s16) k, 0); tick(); }     // tout droit
    s16 x = DX[dir] << 6, y = DY[dir] << 6;
    sfx(SFX_BIG_BOMB);
    for (u16 k = 32; k <= 40; k += 4) { square(96 + k, x, y, 0); wait(8); }
    for (u16 k = 0; k < 8; k++) { square(96 + 44, x, y, k); wait(2); }
    square(0, 0, 0, 0);
    give_back(dir);
}
static void guest_cuts(void)                    // appelé par swing au milieu du geste
{
    s16 x = guest->x, y = guest->y - 1;
    sfx(0x22);
    cells[mulu(wrap(y, map->h), map->w) + wrap(x, map->w)]++;         // l'action suivante du script le redessine
}

// ---- 01:CCE8 : une nacelle descend le héros, son contrepoids monte ; puis elle remonte à vide
static void lift_down(u16 i, u16 n)
{
    Obj *o = &obj[i], *w = &obj[i + 4];
    if (i + 4 >= n_obj) return;
    sfx(0x37);
    for (u16 c = 0; c < n; c++)
    {
        s16 v = c ? 2 : 1;
        if (c == n - 1) sfx(0x38);
        leave_to(hx, hy + 1);
        for (u16 k = 0; k < 16; k += v) { py += v; if (c < n - 1) { o->py += v; w->py -= v; } tick(); }
        hy++;
        wrap_hero();
    }
    for (u16 k = 0; k < (n - 1) << 3; k++) { o->py -= 2; w->py += 2; tick(); }
    set_layer();
}

// ---- 01:B8E5 à B95D : un cristal retrouve sa lumière. i : son numéro ; le personnage suivant est son ombre
static void shade(s16 less, s16 more)           // de 0 à 31 crans retirés à chaque couleur, puis ajoutés : les mêmes pour toutes, sinon la teinte dérive
{
    less = (less * 7 + 15) / 31; more = (more * 7 + 15) / 31;
    for (u16 i = 0; i < 48; i++)
    {
        u16 to = 0;
        if ((area->cast[i >> 4] >> (i & 15)) & 1) { dusk[i] = pal_now[i]; continue; }       // les personnages, eux, restent éclairés
        for (u16 b = 1; b < 12; b += 4)
        {
            s16 v = ((pal_now[i] >> b) & 7) - less;
            v = (v < 0 ? 0 : v) + more;
            to |= (v > 7 ? 7 : v) << b;
        }
        dusk[i] = to;
    }
    PAL_setColors(0, dusk, 48, DMA_QUEUE);
}
static void crystal(u16 i)
{
    if (i + 1 >= n_obj) return;
    Obj *o = &obj[i];
    dark = TRUE;                                // les couleurs animées attendent
    music(0);
    for (u16 k = 1; k <= 10; k++) { shade(k, 0); wait(16); }
    music(0x1A);
    mould(o, GROW, 0);
    o->pace = obj[i + 1].pace = 0;
    tick();
    appear(i);
    for (u16 k = 1; k <= 16; k++) { mould(o, GROW, k); wait(16); }
    appear(i + 1);
    for (u16 k = 0; k < 12; k++) { o->py--; wait(8); }
    flash_to(18, dusk); wait(20);
    for (u16 k = 0; k < 8; k++) { flash_to(4, dusk); wait(4); }
    for (u16 k = 0; k < 12; k++) { o->py++; wait(8); }
    for (u16 k = 1; k <= 16; k++) { shade(10, k); wait(17); }
    flash_to(8, dusk);
    for (u16 k = 1; k <= 6; k++) { shade(10, 16 - k); wait(17); }
    for (u16 k = 0; k < 48; k++) dusk[k] = pal_now[k];
    PAL_setColors(0, dusk, 48, DMA_QUEUE);
    dark = FALSE;
    music(area->music);
}

// 01:DC3B : quatre étoiles se rejoignent sur la statue devenue blanche (objets 1 et 2)
static void blink(u16 n) { while (n--) { obj[1].open ^= 1; obj[2].open ^= 1; tick(); } }      // blanche une image sur deux
static void statue(void)
{
    static const s8 WAY[4][2] = { { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };
    static const s8 ROUND[4][2] = { { 0, -1 }, { 1, 0 }, { -1, 0 }, { 0, 1 } };
    if (n_obj < 7) return;
    for (u16 i = 3; i < 7; i++) { appear(i); obj[i].pace = 0; }
    two_flashes();
    for (u16 i = 1; i < 3; i++)                 // sa seconde image devient la silhouette
    {
        obj[i].pace = obj[i].open = 0;
        obj_tile[obj[i].gfx] += 4;
        mould(&obj[i], TINT, 0);
        obj_tile[obj[i].gfx] -= 4;
    }
    blink(12);
    for (u16 k = 0; k < 76; k++) { for (u16 i = 0; i < 4; i++) { obj[3 + i].px += WAY[i][0] * 2; obj[3 + i].py += WAY[i][1] * 2; } blink(1); }
    s16 cx = (obj[3].px + obj[4].px) >> 1, cy = (obj[3].py + obj[5].py) >> 1;
    for (u16 k = 0; k < 33; k++)
    {
        s16 r = 8 - (k >> 2);
        for (u16 i = 0; i < 4; i++) { obj[3 + i].px = cx + ROUND[i][0] * r * 2; obj[3 + i].py = cy + ROUND[i][1] * r * 2; }
        blink(1);
        for (u16 i = 0; i < 4; i++) { obj[3 + i].px = cx - WAY[i][0] * r; obj[3 + i].py = cy - WAY[i][1] * r; }
        blink(1);
    }
    for (u16 i = 3; i < 7; i++) obj[i].on = 0;
    obj[1].open = obj[2].open = 0;
    for (u16 k = 1; k <= 15; k++)               // des éclairs de plus en plus clairs
    {
        u16 v = ((16 + k) * 7 / 31) * 0x222;
        for (u16 i = 0; i < 48; i++) dusk[i] = v;
        sky = dusk; flash(4); sky = PALE_SKY;
        wait(2);
    }
}

// 01:DA7D : le vieil homme (objets 0 et 1) apparaît, puis le cristal qu'il est (objet 7) se dessine derrière lui
static void old_man(void)
{
    if (n_obj < 8) return;
    two_flashes();
    mould(&obj[0], GROW, 0); mould(&obj[1], GROW, 0);
    obj[0].pace = obj[1].pace = obj[7].pace = 0;
    tick();
    appear(0); appear(1);
    for (u16 k = 1; k <= 16; k++) { mould(&obj[0], GROW, k); mould(&obj[1], GROW, k); wait(5); }
    wait(60);
    two_flashes();
    mould(&obj[7], GROW, 0);
    tick();
    appear(7);
    for (u16 k = 1; k <= 16; k++)
    {
        mould(&obj[7], GROW, k);
        for (u16 i = 0; i < 9; i++) { obj[0].on = obj[1].on = !(clock & 3); obj[7].on = !obj[0].on; tick(); }
    }
    obj[0].on = obj[1].on = 1;
    obj[7].on = 0;
}

static void plant_revives(void)                 // 01:B84A
{
    Obj *o = &obj[4];
    if (n_obj < 5) return;
    o->pace = 0;
    for (u16 i = 0; i < 5; i++) { mould(o, TINT, 16); wait(4); mould(o, TINT, 0); wait(4); }
    for (u16 k = 1; k <= 31; k++) { mould(o, TINT, k >> 1); wait(4); }
    mould(o, TINT, 16);
}

static void boulder(void)                       // 01:D91B : il roule de dix cases
{
    if (n_obj < 10) return;
    sfx(0x0B);
    for (u16 i = 0; i < 160; i++) { for (u16 k = 6; k < 10; k++) obj[k].py++; tick(); }
    for (u16 k = 6; k < 10; k++) obj[k].y += 10;
}

// La mosaïque de la SNES sur le second plan : des carrés de m pixels, à 8 près (m < 8 : le dessin normal)
static void coarse(u16 m)
{
    static u16 dot[16][16];
    const u16 *t = meta_b + ((u16) (area->arg & 0x7F) << 2);
    if (area->back != 1) return;
    VDP_setAutoInc(2);
    if (m < 8) { for (s16 r = 0; r < 32; r++) for (s16 c = 0; c < 32; c++) put_block(VDP_BG_B, c, r, area->arg, meta_b, 0); return; }
    for (u16 y = 0; y < 16; y++) for (u16 x = 0; x < 16; x++)
    {
        u16 w = t[((y >> 3) << 1) + (x >> 3)], u = w & TILE_ATTR_HFLIP_MASK ? 7 - (x & 7) : x & 7, v = w & TILE_ATTR_VFLIP_MASK ? 7 - (y & 7) : y & 7;
        u16 c = (map->tiles[(((w & 0x7FF) - TILE_BG) << 3) + v] >> ((7 - u) << 2)) & 15;
        dot[y][x] = c ? (w & 0xE000) | (TILE_SOLID + c) : 0;
    }
    u8 at[64];
    for (u16 i = 0, k = 0; i < 64; i++) { while (k + m <= i << 3) k += m; at[i] = k & 15; }
    vu16 *data = (vu16 *) VDP_DATA_PORT;
    for (u16 y = 0; y < 64; y++)
    {
        vram_at(VDP_BG_B + (y << 7));
        for (u16 x = 0; x < 64; x++) *data = dot[at[y]][at[x]];
    }
}
static void lava_shakes(void)                   // 01:DA22 : des éclairs, et la lave du second plan de plus en plus grossière
{
    sfx(0x0E);
    quake();
    for (u16 i = 0; i < 8; i++) { flash(6); wait(4); if (i >= 3) coarse((i << 1) + 1); }
    flash(16);
    for (u16 m = 15; m > 5; m -= 2) { wait(12); coarse(m - 2); }
    wait(24);
}

// ---- sur la carte du monde : la vue s'y rend un moment, sans le héros (01:F686, F70A et F7CE)
static struct { u8 area, x, y, face; } home;
static void see_world(s16 x, s16 y)
{
    home.area = g.area; home.x = hx; home.y = hy; home.face = facing;
    hush = unseen = TRUE;
    load_area(0, x, y, DOWN);
}
static void come_back(void)
{
    wait(48);
    trek.n = lava = 0;
    unseen = FALSE;
    load_area(home.area, home.x, home.y, home.face);
    hush = FALSE;
}
static void trek_on(u8 first, u8 n, u8 kind) { trek.first = first; trek.n = n; trek.kind = kind; trek.x = trek.y = trek.step = 0; }

static void rocks_fall(void)                    // le rocher dévale la montagne
{
    see_world(node_data[NODE].x, node_data[NODE].y);
    set_flag(0x36, FALSE);
    trek_on(0, 4, 1);
    for (u16 i = 0; i < 56; i++) { trek.y += 2; trek.step++; sfx(0x0B); thump(2); }
    come_back();
}
static void tree_walks(void)                    // l'arbre géant s'en va vers l'ouest
{
    see_world(42, 37);                          // le point 0x39, hors de la liste des lieux
    set_flag(0x7B, FALSE);
    trek_on(6, 4, 2);
    for (u16 i = 64; i; i--)
    {
        trek.x--; trek.step++;
        if (i & 3) trek.y++; else sfx(0x3D);
        thump(4);
    }
    come_back();
}
static void volcano(void)                       // la lave déborde, morceau par morceau
{
    static const u16 HEAT[14] = { 0x00A, 0x02A, 0x04C, 0x06C, 0x08C, 0x0AC, 0x0CE, 0x0EE, 0x0CE, 0x0AC, 0x08C, 0x06C, 0x04C, 0x02A };
    NODE = 0x2A;
    see_world(node_data[NODE].x, node_data[NODE].y);
    PAL_setColor(32 + lava_ink[0], 0x04E); PAL_setColor(32 + lava_ink[2], 0xEEE);
    for (u16 i = 0; i < 9 * 32 + 48; i++) { if (!(i & 31) && lava < 9) lava++; if (!(i & 7)) PAL_setColor(32 + lava_ink[1], HEAT[(i >> 3) % 14]); tick(); }
    set_flag(0x03, TRUE);
    come_back();
}
static void ship_sails(void)                    // 01:F646 : déjà sur la carte
{
    if (g.area) see_world(node_data[NODE].x, node_data[NODE].y);
    trek_on(14, 1, 3);
    shown[14] = TRUE;
    for (u16 i = 0; i < 16; i++) { trek.x++; tick(); trek.y++; tick(); trek.x++; tick(); trek.y++; tick(); trek.x++; tick(); }
    trek.n = 0;
    shown[14] = FALSE; shown[15] = TRUE;
    set_flag(0x4A, FALSE); set_flag(0x56, TRUE); set_flag(0x54, TRUE);
}
static void footsteps(void)                     // 01:F936 : l'arbre géant approche
{
    for (u16 i = 0; i < 9; i++) { sfx(0x3D); thump(4); wait(48); }
}

// Une action de script ou de case : type dans l'octet haut, valeur dans l'octet bas
void do_action(u16 w)
{
    halt();
    u8 t = w >> 8, v = w;
    if (t >= 0x40 && t < 0x50)                  // un personnage (01:BB69)
    {
        Obj *o = &obj[v & 15];
        u8 n = v >> 4, d = t & 3;
        if (o >= obj + n_obj) return;
        obj_look(o, NONE8);
        switch (t)
        {
            case 0x40: case 0x41: case 0x42: case 0x43: obj_step(o, d, d, n); break;
            case 0x44:
                if (n < 8) o->face = n & 3;
                if (n < 4) { wait(4); break; }
                if (n == 8) { for (u16 i = 0; i < 9; i++) { o->face = i & 3; wait(3); } obj_look(o, 4); break; }       // il s'écroule
                if (n > 12) break;
                obj_look(o, n < 8 ? n - 4 : n == 9 ? 5 : n == 12 ? 8 : n - 4);
                if (n == 9) shrug(o); else wait(45);
                obj_look(o, NONE8);
                break;
            case 0x45:
                emotion(o, n);
                break;
            case 0x46:
                if (n < 3) o->speed = n;
                if (n == 3 || n == 5) appear(v & 15);          // à sa place d'origine
                if (n == 4 || n == 6) { o->on = 0; if (o->type == OBJ_BATTLE) g.beaten[g.area] |= 1UL << (v & 15); }
                if (n == 7) obj_look(o, 8);     // les bras levés, jusqu'au geste suivant
                if (n == 8) o->on = 1;          // revient, après avoir été caché (01:BF01, BF1D)
                if (n == 9) o->on = 0;
                if (n == 11) { bubble(o, 3, 0x38, TRUE, 20); sfx(0x10); bubble(o, 3, 0x3A, TRUE, 45); }      // une idée ! (01:BF3B)
                break;
            case 0x4B: case 0x4C: case 0x4D: case 0x4E: obj_step(o, t - 0x4B, o->face, n); break;
            default: obj_step(o, (t - 0x47) & 3, o->face, n);        // sans se retourner
        }
        return;
    }
    if (t >= 0x50 && t < 0x60)                  // le héros (01:C003)
    {
        u8 n = v >> 4;
        if (t != 0x56) pose = NONE8;
        switch (t)
        {
            case 0x50: case 0x51: case 0x52: case 0x53: hero_step(t & 3, away ? facing : t & 3, n, 1); break;
            case 0x54:
                if (n < 8) facing = n & 3;
                if (n == 14) hero_leap(v & 3);
                if (n < 4 || n > 11) { wait(4); break; }
                pose = n < 8 ? 0x0C + facing : n == 8 ? 0x1C : n == 9 ? 0x21 : 0x1D + (n & 1);      // bras tendu, à terre, bras écartés, perplexe, salut
                if (n == 8) { tick(); break; }
                if (n == 9) shrug(NULL); else wait(45);
                pose = NONE8;
                break;
            case 0x55:
                emotion(NULL, n);
                break;
            case 0x56:                          // 01:C2B8
                if (n == 9) { away = TRUE; stay_x = px; stay_y = py; }
                if (n == 10) away = FALSE;
                if (n == 12) { bubble(NULL, 3, 0x38, TRUE, 20); sfx(0x10); bubble(NULL, 3, 0x3A, TRUE, 45); }      // une idée !
                break;
            case 0x57: case 0x58: case 0x59: case 0x5A: hero_step(t - 0x57, facing, n, 1); break;      // sans se retourner
            default: hero_step(t - 0x5B, t - 0x5B, n, 2);
        }
        return;
    }
    switch (t)
    {
        case 0x00: case 0x04: teleport(&tele_a[v]); break;
        case 0x01: teleport(&tele_b[v]); break;
        case 0x02: case 0x05: push_spot(t == 5); teleport(&tele_c[v]); break;
        case 0x03:
            if (!g.depth) { to_world(0); break; }
            g.depth--;
            load_area(g.stack[g.depth].area, g.stack[g.depth].x, g.stack[g.depth].y, DOWN);
            break;
        case 0x06: teleport(&tele_d[v]); break;
        case 0x08:
            run_tile(v);
            if (v == 0x19) message("THE END");    // après le Dark King et la tournée d'adieu
            break;
        case 0x0D: bomb(1); break_it(0xB800, A_BOMBED, hx + DX[facing], hy + DY[facing]); break;
        case 0x0E:
            if (v & 15)                         // 06:B8C1 : trois arbres particuliers
            {
                const u8 *p = Z(0xB8C1) + 3 * (v & 15);
                if (flag(p[0])) break;
                changes(p[1]); changes(p[2]); bit_set(A_FLAGS, p[0], TRUE); redraw(TRUE);
                break;
            }
            break;
        case 0x0F: if (has(0x23, 3)) swing_axe(TRUE); else swing_sword(); break_it(0xB8CD, A_CUT, hx + DX[facing], hy + DY[facing]); break;
        case 0x16: case 0x17: case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: special_exit(t - 0x16); break;
        case 0x20:
            if (v == 0 || v == 0x0B) quake();
            else if (v == 2) flash(10);
            else if (v >= 3 && v <= 5) { dark = TRUE; PAL_fadeOutAll(16, FALSE); }
            else if (v >= 6 && v <= 8) { PAL_fadeInAll(pal_now, 16, FALSE); dark = FALSE; }
            break;
        case 0x21:
            if (v == 1) boss_dies();
            else if (v == 2) { refresh_objects(FALSE); tick(); }
            else if (v == 3)                    // 01:B612 : tous les monstres de la zone
            {
                for (u16 k = 0; k <= 16; k++)
                {
                    u32 done = 0;               // plusieurs monstres se partagent la même image
                    for (u16 i = 0; i < n_obj; i++)
                        if (obj[i].on && obj[i].type == OBJ_BATTLE && obj[i].gfx != NONE)
                        {
                            obj[i].pace = 0;
                            if (!((done >> obj[i].gfx) & 1)) mould(&obj[i], MELT, k);
                            done |= 1UL << obj[i].gfx;
                        }
                    tick();
                }
                for (u16 i = 0; i < n_obj; i++) if (obj[i].type == OBJ_BATTLE) obj[i].on = 0;
            }
            else if (v == 5) guest_claw();
            else if (v == 0x10) melt_away(g.area == 0x6B ? 3 : 0, 4, g.area == 0x6B);
            else if (v >= 8 && v < 12) fly_away(v & 3);
            break;
        case 0x22: changes(v); redraw(FALSE); break;
        case 0x23: swap_blocks(v); redraw(FALSE); break;
        case 0x25:                              // effets d'écran ; ceux-ci changent aussi l'histoire
            if (v == 0x01 && area->mode == 4)   // la tour de gauche s'enfonce dans les nuages
            {
                VDP_clearPlane(BG_B, TRUE);
                camera(TRUE);
                for (u16 i = 0; i < 128; i++) { flow_y--; tick(); tick(); }
                sunk = TRUE; flow_y = 0;
                VDP_clearPlane(BG_B, TRUE);
                camera(TRUE);
            }
            if (v == 0x2B && n_obj > 1) { glide(UP, 12); glide(RIGHT, 4); obj[0].face = DOWN; }      // 01:B9C1, BA71 : le vieil homme et son nuage
            if (v == 0x2C && n_obj > 1) { glide(RIGHT, 3); glide(UP, 2); }
            if (v == 0x13)                      // 01:D82D : Tristam fait sauter la porte, une bombe à bout de bras
            {
                obj_look(&obj[0], 8);
                blast(0, obj[0].px - px, obj[0].py - py - 16);
                bit_set(A_BOMBED, 1, TRUE);
                changes(0x16);
                redraw(TRUE);
            }
            switch (v)
            {
                case 0x07: old_man(); break;
                case 0x08: guest_axe(3); break;
                case 0x0E: guest_axe(0); break;
                case 0x12: plant_revives(); break;
                case 0x14: music(0); wait(20); break;
                case 0x15: guest_bomb(0, RIGHT); break;
                case 0x18: guest_bomb(3, LEFT); break;
                case 0x19: statue(); break;
                case 0x1B: footsteps(); break;
                case 0x1C: tree_walks(); break;
                case 0x1D: crystal(12); break;
                case 0x1E: crystal(6); break;
                case 0x1F: crystal(5); break;
                case 0x20: crystal(4); break;
                case 0x21: lava_shakes(); break;
                case 0x22: lift_down(0, 7); break;
                case 0x23: lift_down(1, 7); break;
                case 0x24: lift_down(2, 5); break;
                case 0x25: lift_down(3, 7); break;
                case 0x26: boulder(); break;
                case 0x27: rocks_fall(); break;
                case 0x28: volcano(); break;
                case 0x2A: ship_sails(); break;
            }
            if (v == 0x2D || v == 0x2E) sail(v == 0x2D);
            break;
        case 0x26: music(v & 31); break;
        case 0x27: sfx(v); break;
        case 0x29:
            NODE = v;
            if (!g.area) { facing = DOWN; hx = node_data[NODE].x; hy = node_data[NODE].y; px = hx << 4; py = hy << 4; node_label(); }
            break;
        case 0x2A: changes(v); redraw(TRUE); break;
        case 0x2B: swap_blocks(v); redraw(TRUE); break;
        case 0x2C: if (v < n_obj) obj[v].open = 1; tick(); break;
    }
}

// ---------------------------------------------------------------- jouer

static s16 object_at(s16 x, s16 y)
{
    x = wrap(x, map->w); y = wrap(y, map->h);
    for (u16 i = 0; i < n_obj; i++)
    {
        const Obj *o = &obj[i];
        if (o->on && o->solid && o->x == x && o->y == y && (!o->layer || !layer || o->layer == 7 || o->layer == layer)) return i;
    }
    return -1;
}

// Le héros vient d'arriver sur une case : porte, escalier, scène ?
static void arrive(void)
{
    wrap_hero();
    u8 p = prop_at(hx, hy, 1), t = p & 31;
    set_layer();
    if (!(p & 0x80) || (p & 0x60)) return;
    if (t == 3 || t >= 0x16) { do_action(t << 8); return; }
    const ExitData *e = exit_data + area->exit;
    for (u16 i = 0; i < area->nexit; i++, e++)
        if (e->x == hx && e->y == hy) { do_action(t << 8 | e->value); return; }
    do_action(t << 8);
}

static bool level_ok(u8 p)
{
    u8 t = p & 7;
    if (t == 7) return FALSE;
    return !t || !layer || t == layer || (layer == 1 && (p & 8));
}

static bool climber(void) { return (*mem(A_WEAPONS) & 0x03) || (*mem(A_WEAPONS + 1) & 0x80); }        // une griffe : 26, 27 ou 28

static bool can_enter(s16 x, s16 y)
{
    if (g.walls) return TRUE;
    u8 q = prop_at(x, y, 1);
    s16 o = object_at(x, y);
    if (o >= 0 && obj[o].top && obj[o].push) return level_ok((prop_at(x, y, 0) & 0xF8) | obj[o].layer);
    if (o >= 0 || !level_ok(prop_at(x, y, 0))) return FALSE;
    if (!(q & 0x80) && (q & 4) && (q & 3) && !climber()) return FALSE;
    return TRUE;
}

// Décor d'un combat (01:8B90) : celui de la zone, le suivant pour un monstre qui ne barre pas la route, ou un autre selon l'histoire
static u8 scenery(const Obj *o)
{
    if (area->fight >= 20) return area->fight + (flag(area->turn) ? 8 : 0);
    return area->fight + (o->solid ? 0 : 1);
}

static void fight(u16 i)
{
    if (battle(obj[i].value, scenery(&obj[i]))) { obj[i].on = 0; g.beaten[g.area] |= 1UL << i; }
    draw_area();
}

// Griffe du dragon (01:ECD5) : tire le héros jusqu'à un crochet, même en pleine chute
static bool claw(void)
{
    s16 x = hx, y = hy;
    u8 from = layer;
    for (u16 k = 1; k < 8; k++)             // 01:ECD5
    {
        x += DX[facing]; y += DY[facing];
        u8 a = prop_at(x, y, 0), t = a & 7, q = prop_at(x, y, 1);
        if (((cell_at(x, y) ^ cell_at(hx, hy)) & 0x80) || (!(q & 0x80) && (q & 4)) || (a & 0x70) == 0x30) break;
        s16 i = object_at(x, y);
        if (i >= 0 && obj[i].top && !obj[i].push)
        {
            if (k < 2) break;
            claw_out(k << 4, SFX_CATCH);
            u8 look = pose;
            for (u16 j = 1; j < k; j++)
            {
                leave_to(hx + DX[facing], hy + DY[facing]);
                for (u16 i = 0; i < 4; i++) { px += DX[facing] << 2; py += DY[facing] << 2; rope -= 4; claw_tip(2); pose = look; tick(); }
                hx += DX[facing]; hy += DY[facing];
                wrap_hero();
            }
            rope = 0; square(0, 0, 0, 0); pose = NONE8; step_anim = 0; sfx_stop();
            arrive();
            return TRUE;
        }
        if (i >= 0) { if (!obj[i].top) break; t = obj[i].layer; }
        if (!t || t == 7) break;
        if (!from) from = t;
        if (from < t) break;
    }
    return FALSE;
}

// Outil sur la case d'en face : hache, épée, bombe, grappin. Prend de lui-même l'arme qu'il faut.

static bool tool(void)
{
    if (under || (prop_at(hx, hy, 0) & 0x70) == 0x30) return FALSE;     // ni sous un pont, ni sur une échelle
    s16 x = hx + DX[facing], y = hy + DY[facing];
    u8 q = prop_at(x, y, 1);
    if ((q & 0x80) && (q & 0x40) && has(0x23, 3))
    {
        // 01:953A : un coup de hache remplace le bloc par le suivant, la souche ; l'arbre repousse à la prochaine visite
        s16 mx = wrap(x, map->w), my = wrap(y, map->h);
        swing_axe(TRUE);
        cells[mulu(my, map->w) + mx]++;
        redraw(TRUE);
        do_action(0x0E00 | (q & 31));
        return TRUE;
    }
    if ((q & 0x80) && (q & 0x20) && !(q & 0x40) && has(0x20, 3)) { do_action(0x0F00 | (q & 31)); return TRUE; }
    if (!(q & 0x80) && (q & 8) && BOMBS && breakable(0xB800, x, y) >= 0 &&
        (((q & 0x20) && has(0x29, 1)) || ((q & 0x10) && has(0x2A, 2)))) { BOMBS--; do_action(0x0D00); return TRUE; }
    if (has(0x2B, 1) && BOMBS)                  // 01:EE42 : la grenade porte à quatre cases, par-dessus le vide et l'eau
    {
        u8 from = layer;
        s16 lx = -1, ly = 0;
        for (u16 k = 1; k < 5; k++, x += DX[facing], y += DY[facing])
        {
            u8 t = prop_at(x, y, 0) & 7;
            q = prop_at(x, y, 1);
            s16 i = object_at(x, y);
            if ((i >= 0 && !(obj[i].top && obj[i].push)) || ((cell_at(x, y) ^ cell_at(hx, hy)) & 0x80)) break;
            if (t == 7) { if (!(q & 0x80) && (q & 8) && (q & 0x30)) lx = x, ly = y; break; }
            if (!from) from = t;
            if (t && from < t) break;
            lx = -1;
            if (!(q & 0x80) && (q & 8) && (q & 0x30) && (!t || t == from)) lx = x, ly = y;
            if (!t) break;
        }
        if (lx >= 0 && breakable(0xB800, lx, ly) >= 0) { BOMBS--; bomb((lx - hx) * DX[facing] + (ly - hy) * DY[facing]); break_it(0xB800, A_BOMBED, lx, ly); return TRUE; }
    }
    return has(0x28, 1) && claw();
}

// Rien à faire ici : l'arme choisie s'essaie dans le vide, comme sur SNES
static void flourish(void)
{
    if (under || (prop_at(hx, hy, 0) & 0x70) == 0x30) return;
    if (WEAPON >= 0x20 && WEAPON < 0x23) swing_sword();
    else if (WEAPON < 0x26) swing_axe(FALSE);
    else if (WEAPON < 0x29) { claw_out(WEAPON == 0x28 ? 48 : 12, SFX_CLANK); claw_in(); }
    else if (WEAPON < 0x2C) { if (BOMBS) { BOMBS--; bomb(1); redraw(TRUE); } else sfx(SFX_BAD); }
}

static void action(void)
{
    label[0].w = 0;
    s16 i = object_at(hx + DX[facing], hy + DY[facing]);
    if (i < 0) { if (!tool()) flourish(); return; }
    Obj *o = &obj[i];
    if (o->type == OBJ_BATTLE) { fight(i); return; }
    halt();
    if (o->type == OBJ_CHEST) { open_chest(o); return; }
    if (o->type == OBJ_SPOT) { if (!tool()) flourish(); return; }
    if (o->person) o->face = (facing + 2) & 3;
    run_talk(o->value);
}

static u8 jump_level(s16 x, s16 y)
{
    u8 a = prop_at(x, y, 0), b = prop_at(x, y, 1);
    if (((cell_at(x, y) ^ cell_at(hx, hy)) & 0x80) || (a & 0x70) == 0x30 || (a & 0x70) == 0x20 || (!(b & 0x80) && (b & 4)) || b == 0x84 || b == 0x85) return 7;
    return a & 7;
}

static void jump(void)                          // 01:EF46 : une ou deux cases, par-dessus un trou ou un objet
{
    s16 x1 = hx + DX[facing], y1 = hy + DY[facing], x2 = x1 + DX[facing], y2 = y1 + DY[facing];
    u8 here = prop_at(hx, hy, 0) & 0x70;
    if (under || here == 0x30 || here == 0x20) return;
    u8 a = jump_level(x1, y1), b = jump_level(x2, y2), n = 0;
    s16 o1 = object_at(x1, y1), o2 = object_at(x2, y2);
    if (o1 >= 0 && obj[o1].type == OBJ_BATTLE) { fight(o1); return; }
    bool full1 = o1 >= 0, full2 = o2 >= 0;
    if (full1 && obj[o1].push)                  // pilier : on saute sur le dessus, pas par-dessus depuis le bas
    {
        if (obj[o1].top) { full1 = FALSE; if (a != 7 || !(prop_at(x1, y1, 1) & 4)) a = obj[o1].layer; }
        else if (top_at(x1, y1 - 1) >= 0) a = 7;
    }
    if (full2 && obj[o2].top && obj[o2].push) { full2 = FALSE; b = obj[o2].layer; }
    if (!a || (a < 7 && (!layer || layer == a)))
    {
        if (!full2 && b != 7 && (!b || b == layer || (!layer && (!a || a == b)))) n = 2;
        else n = full1 ? 0 : 1;
    }
    else if (a < 7 && layer > a && !full2 && (!b || b == layer)) n = 2;
    label[0].w = 0;
    sfx(SFX_JUMP);
    leap(n);
    if (n) { hx += DX[facing] * n; hy += DY[facing] * n; arrive(); }
}

static s16 pad_direction(void)
{
    if (joy & BUTTON_UP) return UP;
    if (joy & BUTTON_DOWN) return DOWN;
    if (joy & BUTTON_LEFT) return LEFT;
    if (joy & BUTTON_RIGHT) return RIGHT;
    return -1;
}

static void push(Obj *o)                        // pierres et statues
{
    s16 x = o->x + DX[facing], y = o->y + DY[facing];
    if (!layer || (prop_at(x, y, 0) & 7) != layer || object_at(x, y) >= 0 || ((cell_at(x, y) ^ cell_at(hx, hy)) & 0x80))            // 01:EB70
    {
        shove = TRUE; step_anim++; tick(); shove = FALSE;       // il pousse en vain
        return;
    }
    s16 n = top_at(o->x, o->y - 1);             // un pilier : le dessus suit
    Obj *up = n >= 0 && &obj[n] != o ? &obj[n] : NULL;
    shove = TRUE; step_anim = 0;
    for (u16 i = 0; i < 16; i++) { o->px += DX[facing]; o->py += DY[facing]; if (up) { up->px += DX[facing]; up->py += DY[facing]; } px += DX[facing]; py += DY[facing]; step_anim++; tick(); }
    shove = FALSE;
    o->x = x; o->y = y;
    wrap_object(o);
    if (up) { up->x += DX[facing]; up->y += DY[facing]; wrap_object(up); }
    hx += DX[facing]; hy += DY[facing];
    arrive();
}

// 01:935D : la porte s'ouvre, le bloc suivant du décor, avant qu'il n'y entre
static void open_door(s16 x, s16 y)
{
    u8 q = prop_at(x, y, 1);
    if (q != 0x84 && q != 0x85) return;
    step_anim = 0;
    sfx(SFX_DOOR);
    cells[mulu(wrap(y, map->h), map->w) + wrap(x, map->w)]++;
    tick();
    put_cell(x, y);
    wait(4);
}

static void step_to(s16 d, u16 speed)           // une case ; speed : 1 marche, 2 ou 4 emporté
{
    label[0].w = 0;
    open_door(hx + DX[d], hy + DY[d]);
    leave_to(hx + DX[d], hy + DY[d]);
    climbing = is_wall(hx + DX[d], hy + DY[d]);
    for (u16 k = 0; k < 16; k += speed) { px += DX[d] * (s16) speed; py += DY[d] * (s16) speed; step_anim++; tick(); }
    hx += DX[d]; hy += DY[d];
    arrive();
}

// Cases qui emportent le héros (01:E9C8, tables 01:F400) : passerelles à sens unique, vide où l'on tombe
static u8 drift(void)
{
    u8 p = prop_at(hx, hy, 0), q = prop_at(hx, hy, 1);
    if (under || (q & 0x80)) return 0;
    q = ((q << 1) | (p >> 7)) & 15;
    return q < 7 ? q : 0;
}

// L et R de l'original : l'arme suivante
static void next_weapon(void)
{
    u8 w = WEAPON < 0x20 || WEAPON > 0x2B ? 0x20 : WEAPON;
    for (u16 i = 0; i < 12; i++)
    {
        w = w == 0x2B ? 0x20 : w + 1;
        if (bit(A_WEAPONS, w - 0x20)) break;
    }
    if (!bit(A_WEAPONS, w - 0x20) || w == WEAPON) { sfx(SFX_BAD); return; }
    WEAPON = w;
    hero_stats();
    sfx(SFX_OK);
    bar(FALSE);
}

static void walk(void)
{
    static const u8 TO[7] = { 0, UP, DOWN, LEFT, RIGHT, UP, DOWN }, SPEED[7] = { 1, 1, 1, 1, 1, 2, 2 };
    static bool moved;                          // sur ces cases, un pas voulu sur deux
    u8 n = drift();
    s16 d = pad_direction();
    if (!n) latch = 0;
    else
    {
        u8 to = TO[n];
        u16 hit = latch | joy_new;
        latch = 0;
        if ((hit & (BUTTON_A | BUTTON_C)) && tool()) { joy_new = 0; return; }        // bombe ou grappin en tombant
        // Bone Dungeon (0x13 à 0x16) : on peut remonter le sable en insistant, sinon on y resterait enfermé
        bool with = d == to, own = d >= 0 && !with && (!moved || (g.area >= 0x13 && g.area <= 0x16));
        if (!own)
        {
            moved = FALSE;
            if (with) facing = d;
            s16 foe = object_at(hx + DX[to], hy + DY[to]);
            if (foe >= 0 && obj[foe].type == OBJ_BATTLE) { fight(foe); return; }
            if (can_enter(hx + DX[to], hy + DY[to])) { step_to(to, SPEED[n] << with); return; }
            if (d < 0 || with) { step_anim = 0; tick(); return; }
        }
        moved = TRUE;
        joy_new &= ~(BUTTON_A | BUTTON_B | BUTTON_C);           // pas de saut ici
    }
    if (joy_new & BUTTON_A) { action(); return; }
    if (joy_new & BUTTON_C) { next_weapon(); tick(); return; }
    if (joy_new & BUTTON_B) { jump(); return; }
    if (d < 0) { step_anim = 0; tick(); return; }
    facing = d;
    s16 x = hx + DX[d], y = hy + DY[d], i = object_at(x, y);
    if (i >= 0 && obj[i].type == OBJ_BATTLE && !g.walls) { fight(i); return; }
    if (i >= 0 && obj[i].push && !obj[i].top && !g.walls) { push(&obj[i]); return; }
    if (can_enter(x, y)) step_to(d, 1);
    else tick();
}

static void battlefield(void)
{
    u8 *left = &M(0xFD3 + NODE);
    if (!*left) return;
    u8 b = field_back[NODE - 1];                // décor, et drapeau qui le change (01:F437)
    bool won = battle(NODE - 1, (b >> 3) + ((b & 7) && flag(b & 7) ? 8 : 0));
    draw_area();
    if (won && !--*left)
    {
        find_places();
        u16 r = node_data[NODE].go, v = r & 0x3FFF;
        char s[32], t[8];
        if ((r >> 14) == 1) { verb = 3; give(r, 0); }
        else
        {
            v *= 3;
            strcpy(s, "Battlefield cleared: "); uintToStr(v, t, 1); strcat(s, t); strcat(s, (r >> 15) ? " XP!" : " GP!");
            message(s);
            if (r >> 15) add_xp((u32) (r & 0x7FFF) * 3); else add_gp(v);
        }
    }
    node_label();
}

// Le quai et le bateau (0x57) ne se rejoignent qu'une fois la fin de l'histoire lancée ; ouvert dès que le bateau
// flotte (0x1A), sinon on reste enfermé en y remontant trop tôt
static bool road_open(u8 f) { return flag(f) || (f == 0x57 && NODE != 53 && NODE != 56 && flag(0x1A)); }

static bool road(u16 d) { const NodeData *n = &node_data[NODE]; return n->to[d] && (g.walls || (n->flag[d] && road_open(n->flag[d]))); }

static void walk_world(void)
{
    const NodeData *n = &node_data[NODE];
    if ((joy_new & (BUTTON_A | BUTTON_C)) && n->open)
    {
        if (NODE <= 0x14) battlefield();
        else { do_action(n->go >> 8 == 8 ? 0x0800 | (n->go & 255) : n->go); if (!g.area) node_label(); }
        return;
    }
    s16 d = pad_direction();
    // chaque chemin s'ouvre avec un drapeau de l'histoire
    if (d < 0 || !road(d)) { tick(); return; }
    const u8 *p = step_data + n->steps[d];
    u8 to = n->to[d];
    label[0].w = 0;
    while (*p) { hero_step((*p >> 5) & 3, (*p >> 5) & 3, *p & 31, WORLD_SPEED); p++; }
    NODE = to;
    facing = DOWN;                              // à l'arrivée, il se tourne vers nous
    px = (hx = node_data[to].x) << 4; py = (hy = node_data[to].y) << 4;
    // tant que le volcan n'a pas débordé, la terre gronde autour de Fireburg (01:F497)
    if (((to >= 0x0C && to < 0x12) || (to >= 0x26 && to < 0x2B)) && !flag(3)) { sfx(0x0B); quake(); }
    node_label();
}

static void title(void)
{
    const char *l[2] = { "New game", "Continue" };
    for (;;)
    {
        title_scene();
        bool saved = save_exists();
        u16 k = 0;
        PAL_setColor(0, 0);
        PAL_setColors(48, party_pal, 16, CPU);
        setRandomSeed(clock);
        if (saved)
        {
            box_open(28);
            VDP_clearTileMapRect(WINDOW, 0, 0, 40, 28);
            ui_frame(12, 11, 16, 6);
            k = choose_in(l, 2, 1, 16, 13, 0, 1, 1);
            box_close();
            if (k == NONE) continue;
        }
        if (k == 1 && load_game()) { load_area(g.area, g.x, g.y, g.facing); layer = g.layer; if (!g.area) node_label(); return; }
        new_game();
        ask_name();
        NODE = 0x15;                            // d'abord la colline vue de loin, sur la carte du monde
        hush = TRUE;
        load_area(0, node_data[NODE].x, node_data[NODE].y, DOWN);
        hush = FALSE;
        for (u16 i = 0; i < 24; i++) tick();
        run_script(0xF811);                     // l'introduction du jeu
        return;
    }
}

#ifdef TEST_HOOK
vu16 test_cmd, test_arg;
#endif

int main(bool hard)
{
    if (!hard) SYS_hardReset();                 // le bouton RESET garde la mémoire : on repart de zéro (la sauvegarde ne bouge pas)
    VDP_setScreenWidth320();
    VDP_setPlaneSize(64, 64, TRUE);
    VDP_setScrollingMode(HSCROLL_PLANE, VSCROLL_PLANE);
    VDP_setTextPalette(PAL3);
    VDP_setTextPriority(1);
    box_font();
    ui_load();
    sound_init();
    title();
    for (;;)
    {
        if (joy_new & BUTTON_START)
        {
            g.x = hx; g.y = hy; g.facing = facing; g.layer = layer;
            FACING = facing;
            u8 before = g.area;
            joy_new = 0;
            main_menu();
            plain = TRUE;
            if (g.area == before) { draw_area(); if (!g.area) node_label(); }
            joy_new = 0;
            plain = FALSE;
        }
        FACING = facing;
#ifdef TEST_HOOK                                // banc d'essai : lancer une scène, un dialogue ou un combat à la demande
        {
            extern vu16 test_cmd, test_arg;
            u16 c = test_cmd;
            if (c)
            {
                if (c == 1) run_talk(test_arg);
                if (c == 2) run_tile(test_arg);
                if (c == 3) { if (test_arg) load_area(test_arg, area_data[test_arg].sx, area_data[test_arg].sy, area_data[test_arg].sf); else to_world(0); }
                if (c == 4) { battle(test_arg & 255, test_arg >> 8 ? (test_arg >> 8) - 1 : 6); draw_area(); }
                if (c == 5) { hx = test_arg >> 8; hy = test_arg & 255; px = hx << 4; py = hy << 4; region = cell_at(hx, hy) & 0x80; layer = 0; set_layer(); draw_area(); }
                if (c == 6) give(test_arg, 0);
                if (c == 7) join(test_arg);
                if (c == 8) do_action(test_arg);
                if (c == 9) { music(0); music(test_arg); }
                if (c == 10) sfx(test_arg);
                test_cmd = 0;
                continue;
            }
        }
#endif
        u16 before = clock;
        stroll = TRUE;
        bar(FALSE);
        if (joy & (BUTTON_UP | BUTTON_DOWN | BUTTON_LEFT | BUTTON_RIGHT)) pose = NONE8;       // il se relève
        if (g.area) walk(); else walk_world();
        if (clock == before) tick();            // toujours relire la manette : sinon un appui sans effet se répète sans fin
        if (talked) { joy_new = 0; talked = FALSE; }        // l'appui qui ferme un dialogue ne doit pas le rouvrir
    }
    return 0;
}
