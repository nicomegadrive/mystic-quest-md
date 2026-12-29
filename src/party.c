// Héros, compagnon, objets, niveaux et sauvegarde.
// Équipement et niveaux d'après FFMQRando (battlesim/Entity.cs) ; compagnons lus dans la ROM (0C:D100).
#include "game.h"

#define MAGIC 0x4D514D32                    // « MQM2 »

Game g;

// 2F à 3F : attaque, vitesse, magie, défense, défense magique, esquive
static const u8 ARMOR[17][6] = {
    { 5, 0, 0, 4, 4, 5 }, { 5, 0, 0, 9, 9, 9 }, { 5, 0, 0, 15, 14, 15 },                        // casques
    { 0, 0, 0, 6, 6, 4 }, { 0, 0, 0, 12, 10, 10 }, { 0, 0, 0, 15, 12, 11 },                     // armures
    { 0 }, { 0 }, { 0 }, { 0 },
    { 0, 5, 0, 5, 4, 6 }, { 0, 5, 0, 10, 11, 12 }, { 0, 5, 0, 14, 15, 14 }, { 0 },              // boucliers
    { 0, 0, 5, 1, 2, 1 }, { 0, 0, 5, 3, 4, 3 }, { 0, 0, 5, 6, 7, 6 },                           // bijoux
};
static const u8 SETS[4][2] = { { 0, 3 }, { 3, 3 }, { 10, 3 }, { 14, 3 } };
static const char *const MATES[9] = { "", "Kaeli", "Tristam", "Phoebe", "Reuben", "Kaeli", "Tristam", "Phoebe", "Reuben" };

const char *mate_name(void) { return MATES[PARTNER <= 8 ? PARTNER : 0]; }

u32 gp(void) { u8 *p = &M(0xE84); return word_at(p) | ((u32) p[2] << 16); }
void add_gp(s32 n)
{
    s32 v = gp() + n;
    if (v < 0) v = 0;
    if (v > 9999999) v = 9999999;
    put_word(&M(0xE84), v);
    M(0xE86) = v >> 16;
}

// Caractéristiques du héros selon son niveau et le meilleur équipement possédé
void hero_stats(void)
{
    u8 *h = HERO, l = h[C_LEVEL], sum[6] = { 0 };
    for (u16 s = 0; s < 4; s++)
        for (s16 k = SETS[s][1] - 1; k >= 0; k--)
            if (bit(A_ARMORS, SETS[s][0] + k)) { for (u16 i = 0; i < 6; i++) sum[i] += ARMOR[SETS[s][0] + k][i]; break; }
    h[C_CORE] = 4 + 3 * l; h[C_CORE + 1] = 4 + 2 * l; h[C_CORE + 2] = 6 + 2 * l; h[C_CORE + 3] = 9 + l;
    h[C_ATT] = h[C_CORE] + sum[0];
    h[C_DEF] = h[C_CORE + 1] + sum[3];
    h[C_SPD] = h[C_CORE + 2] + sum[1] + ((WEAPON == 0x21 || WEAPON == 0x22) ? 5 : 0);
    h[C_MAG] = h[C_CORE + 3] + sum[2] + ((WEAPON >= 0x26 && WEAPON <= 0x28) ? 5 : 0);
    h[C_MDEF] = sum[4];
    h[C_ACC] = 75;
    h[C_EVA] = sum[5];
    put_word(h + C_MAXHP, 40 * l);
    h[C_MAXMP] = l + 2; h[C_MAXMP + 1] = l / 2 + 1; h[C_MAXMP + 2] = l / 4;
}

void heal_party(void)
{
    for (u16 k = 0; k < 2; k++)
    {
        u8 *c = k ? MATE : HERO;
        put_word(c + C_HP, word_at(c + C_MAXHP));
        memcpy(c + C_MP, c + C_MAXMP, 3);
        if (!k || HAS_MATE) c[C_STATUS] = 0;
    }
}

bool magic_full(const u8 *c) { return c[C_MP] == c[C_MAXMP] && c[C_MP + 1] == c[C_MAXMP + 1] && c[C_MP + 2] == c[C_MAXMP + 2]; }

bool cure(u8 *c, u16 percent)
{
    u16 hp = word_at(c + C_HP), max = word_at(c + C_MAXHP);
    if (!hp || hp >= max) return FALSE;
    u32 n = hp + (u32) max * percent / 100;
    put_word(c + C_HP, n > max ? max : n);
    return TRUE;
}

void new_game(void)
{
    memset(&g, 0, sizeof g);
    g.magic = MAGIC;
    memcpy(HERO, start_bin, 0x50);
    memcpy(&M(0xE84), &start_bin[0x2CC + 4], 68);
    WEAPON = 0x20;
    M(0x1090) = 0xFF;
    for (u16 i = 0; i < 20; i++) M(0xFD4 + i) = 10;         // combats restants dans chaque champ de bataille
    hero_stats();
    heal_party();
}

void join(u8 n)
{
    if (n > 8) return;
    PARTNER = n;
    memcpy(MATE, &start_bin[0x50 * n], 0x50);
    MATE[C_STATUS] = 0;
}

// expérience pour quitter le niveau l (03:AE0E)
u32 next_level(u16 l) { u32 n = l + 1; return n * n * n * 13 + n * n * 61; }

void add_xp(u32 n)
{
    u8 *h = HERO;
    u32 xp = (word_at(h + C_XP) | ((u32) h[C_XP + 2] << 16)) + n;
    if (xp > 9999999) xp = 9999999;
    put_word(h + C_XP, xp); h[C_XP + 2] = xp >> 16;
    if (h[C_LEVEL] < 41 && xp >= next_level(h[C_LEVEL]))      // un niveau par combat au plus, comme sur SNES
    {
        char s[32], t[4];
        h[C_LEVEL]++;
        hero_stats();
        put_word(h + C_HP, word_at(h + C_MAXHP));
        memcpy(h + C_MP, h + C_MAXMP, 3);
        sfx(SFX_LEVEL);
        strcpy(s, hero_name()); strcat(s, " reached level "); uintToStr(h[C_LEVEL], t, 1); strcat(s, t); strcat(s, "!");
        message(s);
    }
}

// ---------------------------------------------------------------- objets

u8 count_item(u8 item)
{
    if (item == 0xDD) return BOMBS;
    if (item == 0xDE) return SHOTS;
    for (u16 i = 0; i < 4; i++) if (M(0xE9E + 2 * i) == item) return M(0xE9F + 2 * i);
    return 0;
}

bool take_item(u8 item)
{
    for (u16 i = 0; i < 4; i++)
        if (M(0xE9E + 2 * i) == item && M(0xE9F + 2 * i))
        {
            if (!--M(0xE9F + 2 * i)) M(0xE9E + 2 * i) = 0xFF;
            return TRUE;
        }
    return FALSE;
}

static u8 more(u8 a, u8 n) { return a + n > 99 ? 99 : a + n; }

u8 verb;

// qty 0 : quantité habituelle
void give(u8 item, u8 qty)
{
    static const char *const VERBS[5] = { "Found ", "Received ", "Learned to use ", "Won ", "Bought " };       // 03:A336
    char s[48];
    if (item < 0x10) bit_set(A_ITEMS, item, TRUE);
    else if (item < 0x14)
    {
        u16 i;
        if (!qty) qty = 3;
        for (i = 0; i < 4; i++) if (M(0xE9E + 2 * i) == item) break;
        if (i == 4) for (i = 0; i < 4; i++) if (M(0xE9E + 2 * i) == 0xFF || !M(0xE9F + 2 * i)) { M(0xE9E + 2 * i) = item; M(0xE9F + 2 * i) = 0; break; }
        if (i < 4) M(0xE9F + 2 * i) = more(M(0xE9F + 2 * i), qty);
    }
    else if (item < 0x20) bit_set(A_SPELLS, item - 0x14, TRUE);
    else if (item < 0x2F) { bit_set(A_WEAPONS, item - 0x20, TRUE); if (item < 0x2C) WEAPON = item;
        if (item == 0x26) { MATE[C_WEAPON] = 0x2D; MATE[C_WEAPON + 1] &= ~0x02; MATE[C_WEAPON + 2] |= 0x04; }      // Phoebe donne ses griffes et prend l'arc
    }
    else if (item < 0x40) bit_set(A_ARMORS, item - 0x2F, TRUE);
    else if (item == 0xDD) { if (!qty) qty = 10; BOMBS = more(BOMBS, qty); }
    else if (item == 0xDE) { if (!qty) qty = 10; SHOTS = more(SHOTS, qty); }
    else return;
    hero_stats();
    sfx(item < 0x10 ? SFX_KEY_ITEM : SFX_ITEM);
    // le compagnon tire des flèches ou des étoiles ; les bombes ont l'image de celles que l'on sait lancer
    u8 icon = item == 0xDE ? MATE[C_WEAPON] : item != 0xDD ? item : bit(A_WEAPONS, 11) ? 0x2B : bit(A_WEAPONS, 10) ? 0x2A : 0x29;
    strcpy(s, VERBS[verb < 5 ? verb : 0]); verb = 0;
    strcat(s, item == 0xDE ? (icon == 0x2D ? "Arrow" : "Ninja Star") : item_name[item]);
    if (qty > 1) strcat(s, "s");
    strcat(s, "!");
    found(s, icon, qty);
}

// ---------------------------------------------------------------- sauvegarde (SRAM, octets impairs)

bool save_exists(void)
{
    SRAM_enableRO();
    bool ok = SRAM_readLong(0) == MAGIC;
    SRAM_disable();
    return ok;
}

static u16 checksum(void) { const u8 *p = (const u8 *) &g; u16 s = 0x1234; for (u16 i = 0; i < sizeof g; i++) s = (s << 1 | s >> 15) ^ p[i]; return s; }

void save_game(void)
{
    const u8 *p = (const u8 *) &g;
    Z80_requestBus(TRUE);                       // le pilote sonore ne doit pas lire la ROM pendant ce temps
    SRAM_enable();
    for (u16 i = 0; i < sizeof g; i++) SRAM_writeByte(i, p[i]);
    SRAM_writeWord(sizeof g, checksum());
    SRAM_disable();
    Z80_releaseBus();
}

bool load_game(void)
{
    u8 *p = (u8 *) &g;
    Z80_requestBus(TRUE);
    SRAM_enableRO();
    for (u16 i = 0; i < sizeof g; i++) p[i] = SRAM_readByte(i);
    u16 c = SRAM_readWord(sizeof g);
    SRAM_disable();
    Z80_releaseBus();
    return g.magic == MAGIC && c == checksum();
}
