// Les menus (START) : mêmes rubriques, cadres et icônes que l'original (scripts 03:AAF2 et suivants), sur un écran plus large.
#include "game.h"

typedef struct { u8 item, x, y, n; } Cell;      // une icône ; n : quantité affichée dessous, NONE8 sinon
static Cell cell[24];
static u16 n_cell;

static void wait_key(void) { do frame(); while (!joy_new); }
static void add(u8 item, u8 x, u8 y, u8 n) { Cell *c = &cell[n_cell++]; c->item = item; c->x = x; c->y = y; c->n = n; }
static void heading(const char *s) { ui_black(FALSE); ui_frame(0, 0, 40, 3); box_text(s, 2, 1); }
// Comme dans l'original, ce qui montre des icônes est noir, le reste a la couleur des fenêtres
static void dark_frame(u16 x, u16 y, u16 w, u16 h) { ui_black(TRUE); ui_frame(x, y, w, h); }

static void small(u16 n, u16 x, u16 y) { char s[6]; uintToStr(n, s, 1); box_text(s, x + (n < 10), y); }

// Choix parmi des icônes : la plus proche dans la direction demandée ; le nom s'affiche en haut
static u16 pick(u16 k)
{
    for (u16 i = 0; i < n_cell; i++) { ui_icon(cell[i].item, cell[i].x, cell[i].y); if (cell[i].n != NONE8) small(cell[i].n, cell[i].x, cell[i].y + 2); }
    if (!n_cell) { ui_black(FALSE); box_text("Nothing yet.", 2, 1); wait_key(); return NONE; }
    if (k >= n_cell) k = 0;
    for (;;)
    {
        const Cell *c = &cell[k];
        ui_black(FALSE);
        box_text("                  ", 2, 1);
        box_text(item_name[c->item], 2, 1);
        ui_black(TRUE);
        box_text(">", c->x - 1, c->y);
        wait_key();
        box_text(" ", c->x - 1, c->y);
        ui_black(FALSE);
        if (joy_new & (BUTTON_B | BUTTON_START)) return NONE;
        if (joy_new & (BUTTON_A | BUTTON_C)) { sfx(SFX_OK); return k; }
        if (!(joy_new & (BUTTON_UP | BUTTON_DOWN | BUTTON_LEFT | BUTTON_RIGHT))) continue;
        bool vertical = (joy_new & (BUTTON_UP | BUTTON_DOWN)) != 0;
        s16 way = (joy_new & (BUTTON_UP | BUTTON_LEFT)) ? -1 : 1;
        u16 best = 999, to = k;
        for (u16 i = 0; i < n_cell; i++)
        {
            s16 dx = cell[i].x - c->x, dy = cell[i].y - c->y, along = (vertical ? dy : dx) * way, side = vertical ? dx : dy;
            if (side < 0) side = -side;
            if (along > 0 && (vertical || side < 3) && (u16) (along + side * 3) < best) { best = along + side * 3; to = i; }
        }
        if (to != k) sfx(SFX_MOVE);
        k = to;
    }
}

// Niveau, jauge de vie et magies d'un personnage
static void panel(const char *name, const u8 *c, u16 x, u16 y)
{
    ui_frame(x, y, 20, 10);
    box_text(name, x + 2, y + 1);
    ui_tile(UI_LEV, 3, x + 12, y + 1); box_num(c[C_LEVEL], x + 16, y + 1, 2);
    box_text("HP", x + 2, y + 3); ui_gauge(word_at(c + C_HP), word_at(c + C_MAXHP), x + 5, y + 3, 13);
    box_num(word_at(c + C_HP), x + 9, y + 4, 4); box_text("/", x + 13, y + 4); box_num(word_at(c + C_MAXHP), x + 14, y + 4, 4);
    for (u16 i = 0; i < 3; i++)
    {
        ui_tile(UI_WHITE + 4 * i, 4, x + 2, y + 6 + i);
        box_num(c[C_MP + i], x + 9, y + 6 + i, 2); box_text("/", x + 11, y + 6 + i); box_num(c[C_MAXMP + i], x + 12, y + 6 + i, 2);
    }
    status_word(c[C_STATUS], x != 0, x + 2, y + 9);
}

static void panels(void)
{
    panel(hero_name(), HERO, 0, 18);
    if (HAS_MATE) panel(mate_name(), MATE, 20, 18); else ui_frame(20, 18, 20, 10);
}

// Arme, casque, armure, bouclier et bijou portés
static void gear(const u8 *c, u8 weapon, u16 x, u16 y)
{
    static const u8 SETS[4][2] = { { 0, 3 }, { 3, 7 }, { 10, 4 }, { 14, 3 } };
    u16 a = (c - HERO) + 0x1035;
    if (weapon < 0x2F) ui_icon(weapon, x, y);
    for (u16 s = 0; s < 4; s++)
        for (s16 k = SETS[s][1] - 1; k >= 0; k--)
            if (bit(a, SETS[s][0] + k)) { ui_icon(0x2F + SETS[s][0] + k, x + 3 + 3 * s, y); break; }
}

// Potion, Heal, Cure, Life : sur qui ?
static u8 *who(void)
{
    const char *l[2] = { hero_name(), mate_name() };
    if (!HAS_MATE) return HERO;
    ui_black(FALSE);
    ui_frame(22, 6, 16, 6);
    box_text("On whom?", 24, 7);
    u16 k = choose(l, 2, 26, 9);
    return k == NONE ? NULL : k ? MATE : HERO;
}

static void use(u8 id)
{
    u8 *c = who();
    if (!c) return;
    bool done = FALSE, spell = id >= 0x14;
    if (!spell || HERO[C_MP]) switch (id)
    {
        case 0x10: done = cure(c, 50); break;
        case 0x15: done = cure(c, 50 + HERO[C_MAG] * 3 / 2 > 100 ? 100 : 50 + HERO[C_MAG] * 3 / 2); break;
        case 0x11: case 0x16: if (c[C_STATUS]) { c[C_STATUS] = 0; done = TRUE; } break;
        case 0x12: if (!magic_full(c)) { memcpy(c + C_MP, c + C_MAXMP, 3); done = TRUE; } break;
    }
    if (done) { if (spell) HERO[C_MP]--; else take_item(id); sfx(SFX_CURE); }
    else { sfx(SFX_BAD); heading("No effect."); wait_key(); }
}

static void items(void)
{
    for (u16 k = 0;;)
    {
        heading(""); panels(); dark_frame(0, 3, 20, 15); dark_frame(20, 3, 20, 15);
        n_cell = 0;
        for (u16 i = 0; i < 16; i++) if (bit(A_ITEMS, i)) add(i, 3 + (i & 3) * 4, 5 + (i >> 2) * 3, NONE8);
        for (u16 i = 0; i < 4; i++) if (M(0xE9E + 2 * i) < 0x14 && M(0xE9F + 2 * i)) add(M(0xE9E + 2 * i), 23 + (i & 3) * 4, 5, M(0xE9F + 2 * i));
        box_text("Bombs", 23, 14); box_num(BOMBS, 34, 14, 2);
        k = pick(k);
        if (k == NONE) return;
        if (cell[k].item >= 0x10 && cell[k].item < 0x13) use(cell[k].item);
    }
}

static void spells(void)
{
    for (u16 k = 0;;)
    {
        heading(""); panels(); dark_frame(0, 3, 20, 15); dark_frame(20, 3, 20, 15);
        n_cell = 0;
        box_text(hero_name(), 2, 4);
        if (HAS_MATE) box_text(mate_name(), 22, 4);
        for (u16 i = 0; i < 12; i++)
        {
            u16 x = 3 + (i & 3) * 4, y = 7 + (i >> 2) * 4;
            if (!(i & 3)) { ui_tile(UI_WHITE + i, 4, 2, y - 1); ui_tile(UI_WHITE + i, 4, 22, y - 1); }
            if (bit(A_SPELLS, i)) add(0x14 + i, x, y, NONE8);
            if (HAS_MATE && (MATE[C_SPELLS + (i >> 3)] & (0x80 >> (i & 7)))) ui_icon(0x14 + i, x + 20, y);
        }
        k = pick(k);
        if (k == NONE) return;
        if (cell[k].item == 0x15 || cell[k].item == 0x16) use(cell[k].item);
    }
}

static void armors(void)
{
    static const u8 ROW[17] = { 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3 };
    heading(""); panels(); dark_frame(0, 3, 40, 15);
    n_cell = 0;
    for (u16 i = 0, x = 0; i < 17; i++)
    {
        x = i && ROW[i] == ROW[i - 1] ? x + 5 : 3;
        if (bit(A_ARMORS, i)) add(0x2F + i, x, 5 + ROW[i] * 3, NONE8);
    }
    for (u16 k = 0; k != NONE;) k = pick(k);
}

static void weapons(void)
{
    for (u16 k = NONE;;)
    {
        heading(""); panels(); dark_frame(0, 3, 40, 15);
        n_cell = 0;
        for (u16 i = 0; i < 12; i++) if (bit(A_WEAPONS, i)) { if (k == NONE && WEAPON == 0x20 + i) k = n_cell; add(0x20 + i, 4 + (i % 3) * 5, 5 + (i / 3) * 3, i >= 9 ? BOMBS : NONE8); }
        box_text("Attack", 24, 6); box_num(HERO[C_ATT], 34, 6, 3);
        box_text("In hand:", 24, 9); ui_icon(WEAPON, 29, 11);
        k = pick(k);
        if (k == NONE) return;
        WEAPON = cell[k].item; hero_stats();
    }
}

static void stats(const char *name, const u8 *c, u16 x)
{
    static const char *const LABEL[4] = { "Attack", "Defense", "Speed", "Magic" };
    ui_frame(x, 3, 20, 10);
    box_text(name, x + 2, 4);
    for (u16 i = 0; i < 4; i++) { box_text(LABEL[i], x + 2, 6 + i); box_num(c[C_ATT + i], x + 14, 6 + i, 3); }
    box_text("Accuracy", x + 2, 10); box_num(c[C_ACC], x + 14, 10, 3);
    box_text("Evade", x + 2, 11); box_num(c[C_EVA], x + 14, 11, 3);
    dark_frame(x, 13, 20, 5);
    gear(c, c == HERO ? WEAPON : c[C_WEAPON], x + 2, 14);
    ui_black(FALSE);
}

static void status(void)
{
    u32 xp = word_at(HERO + C_XP) | ((u32) HERO[C_XP + 2] << 16), next = next_level(HERO[C_LEVEL]);
    heading("Experience"); box_num(xp, 13, 1, 7); box_text("Next level", 22, 1); box_num(xp < next ? next - xp : 0, 32, 1, 6);
    stats(hero_name(), HERO, 0);
    if (HAS_MATE) stats(mate_name(), MATE, 20); else ui_frame(20, 3, 20, 15);
    panels();
    wait_key();
}

// Pour les essais : aller dans n'importe quelle zone
static bool areas(void)
{
    static u8 at;
    char s[8];
    at = g.area;
    for (;;)
    {
        u8 first = at < 11 ? 0 : at > AREAS - 12 ? AREAS - 22 : at - 11;
        box_clear();
        box_text("AREAS   A: go   B: back   L/R: x10", 2, 1);
        for (u16 i = 0; i < 22; i++)
        {
            u8 a = first + i;
            if (a == at) box_text(">", 2, 3 + i);
            uintToStr(a, s, 3);
            box_text(s, 4, 3 + i);
            box_text(area_data[a].name < place_names ? place_name[area_data[a].name] : "", 9, 3 + i);
        }
        wait_key();
        if ((joy_new & BUTTON_UP) && at) at--;
        if ((joy_new & BUTTON_DOWN) && at < AREAS - 1) at++;
        if (joy_new & BUTTON_LEFT) at = at < 10 ? 0 : at - 10;
        if (joy_new & BUTTON_RIGHT) at = at > AREAS - 11 ? AREAS - 1 : at + 10;
        if (joy_new & (BUTTON_B | BUTTON_START)) return FALSE;
        if (joy_new & (BUTTON_A | BUTTON_C))
        {
            box_close();
            g.depth = 0;
            if (at) load_area(at, area_data[at].sx, area_data[at].sy, area_data[at].sf);
            else to_world(0);
            return TRUE;
        }
    }
}

// Couleur des fenêtres, comme l'original, et deux aides pour les essais ; vrai si on a changé de zone
static bool customize(void)
{
    static const char *const NAME[5] = { "Red", "Green", "Blue", "Areas (test)", "Walk through walls (test)" };
    for (u16 k = 0;;)
    {
        u16 c = word_at(&M(WINDOW_COLOR));
        if (!c) c = 0x5140;
        heading("Window color");
        ui_frame(0, 3, 40, 15);
        for (u16 i = 0; i < 5; i++)
        {
            box_text(NAME[i], 4, 5 + 2 * i);
            if (i < 3) { u16 v = (c >> (5 * i)) & 31; ui_gauge(v >> 2, 7, 14, 5 + 2 * i, 14); box_num(v >> 2, 30, 5 + 2 * i, 1); }
        }
        box_text(g.walls ? "ON" : "OFF", 32, 13);
        box_text(">", 3, 5 + 2 * k);
        PAL_setColor(62, ui_color());
        wait_key();
        if (joy_new & BUTTON_UP) k = k ? k - 1 : 4;
        if (joy_new & BUTTON_DOWN) k = k < 4 ? k + 1 : 0;
        if (joy_new & (BUTTON_B | BUTTON_START)) return FALSE;
        if (k < 3 && (joy_new & (BUTTON_LEFT | BUTTON_RIGHT)))
        {
            u16 v = ((c >> (5 * k)) & 31) >> 2;
            if ((joy_new & BUTTON_RIGHT) && v < 7) v++;
            if ((joy_new & BUTTON_LEFT) && v) v--;
            c = (c & ~(31 << (5 * k))) | ((v << 2) << (5 * k));
            put_word(&M(WINDOW_COLOR), c ? c : 0x8000);         // 0 veut dire « jamais choisie »
        }
        if (joy_new & (BUTTON_A | BUTTON_C))
        {
            if (k == 3) { if (areas()) return TRUE; }
            if (k == 4) g.walls ^= 1;
        }
    }
}

void main_menu(void)
{
    scene = FALSE;
    static const char *const LIST[7] = { "ITEM", "SPELL", "ARMOR", "WEAPONS", "STATUS", "CUSTOMIZE", "SAVE" };
    VDP_setEnable(FALSE);
    VDP_clearSprites(); VDP_updateSprites(1, DMA);
    VDP_clearPlane(BG_B, TRUE);
    PAL_setColors(48, party_pal, 16, CPU);
    PAL_setColor(62, ui_color());
    icon_open();
    box_open(28);
    VDP_setEnable(TRUE);
    for (u16 k = 0;;)
    {
        heading(area_data[g.area].name < place_names && g.area ? place_name[area_data[g.area].name] : "World map");
        box_text("GP", 27, 1); box_num(gp(), 30, 1, 7);
        ui_frame(20, 3, 20, 15); dark_frame(0, 3, 20, 15);
        box_text(hero_name(), 2, 5); gear(HERO, WEAPON, 2, 7);
        if (HAS_MATE) { box_text(mate_name(), 2, 12); gear(MATE, MATE[C_WEAPON], 2, 14); }
        ui_black(FALSE);
        panels();
        k = choose_in(LIST, 7, 1, 25, 4, 0, 2, k);
        if (k == NONE) break;
        if (k == 0) items();
        if (k == 1) spells();
        if (k == 2) armors();
        if (k == 3) weapons();
        if (k == 4) status();
        if (k == 5 && customize()) return;
        if (k == 6) { save_game(); sfx(SFX_CURE); heading("Saved."); wait_key(); break; }
    }
    ui_black(FALSE);
    box_close();
}
