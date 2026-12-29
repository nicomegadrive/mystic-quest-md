// Interprète les scripts d'origine du jeu (banque 3 de la ROM SNES) : dialogues, drapeaux, objets, scènes.
// Commandes d'après 00:9E0E et 00:9E6E (ffmq-info) et ScriptsInterpreter.cs (FFMQRando).
// Les sous-programmes communs (fenêtres, choix, boutiques) sont remplacés par du code Mega Drive : voir native().
#include "game.h"

#define LINE        35
#define BUFFER      800

static u32 acc;                 // l'accumulateur des scripts ([9E])
static u16 bits;                // table visée par les tests de bits
static char buf[BUFFER];        // texte en attente ; \f sépare les pages
static u16 len;
static u8 depth, sys[32];

static const char *const NAMES[5] = { "", "Kaeli", "Tristam", "Phoebe", "Reuben" };

u8 *mem(u16 a)
{
    static u8 none[4];
    if (a < 0x180) return &g.zero[a];
    if (a >= 0xE80 && a < 0x1100) return &g.main[a - 0xE80];
    if (a >= 0x1500 && a < 0x1520) return &g.misc[a - 0x1500];
    none[0] = none[1] = none[2] = none[3] = 0;
    return none;
}

u16 word_at(const u8 *p) { return p[0] | (p[1] << 8); }
void put_word(u8 *p, u16 v) { p[0] = v; p[1] = v >> 8; }
bool bit(u16 a, u16 n) { return (*mem(a + (n >> 3)) & (0x80 >> (n & 7))) != 0; }
void bit_set(u16 a, u16 n, bool on)
{
    u8 *p = mem(a + (n >> 3)), m = 0x80 >> (n & 7);
    if (on) *p |= m; else *p &= ~m;
}
bool flag(u8 n) { return bit(A_FLAGS, n); }

// ---------------------------------------------------------------- texte

static void emit(char c) { if (len < BUFFER - 1) buf[len++] = c; }
static void emit_str(const char *s) { while (*s) emit(*s++); }
static void page_break(void) { if (len && buf[len - 1] != '\f') emit('\f'); }

// Écrit une page coupée aux mots ; rend la suite si elle ne tient pas en « rows » lignes. used : compter les lignes sans rien écrire ; step : interligne
static const char *lay_out(const char *s, u16 y, u16 rows, u16 step, u16 *used)
{
    char line[LINE + 1];
    u16 r;
    while (*s == ' ' || *s == '\n') s++;
    for (r = 0; r < rows && *s && *s != '\f'; r++)
    {
        u16 n = 0, cut = 0;
        while (s[n] && s[n] != '\n' && s[n] != '\f' && n < LINE) { if (s[n] == ' ') cut = n; n++; }
        if (n == LINE && s[n] && s[n] != ' ' && s[n] != '\n' && s[n] != '\f' && cut) n = cut;
        memcpy(line, s, n);
        line[n] = 0;
        if (!used) box_text(line, 2, y + r * step);
        s += n;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    if (used) *used = r;
    while (*s == ' ' || *s == '\n') s++;
    return (*s && *s != '\f') ? s : NULL;
}

// Les deux fenêtres (03:A831, A895) : qui y parle, et celle où l'on écrit
static u8 who[2], win;
static bool sys_flag(u8 n) { return (sys[n >> 3] >> (n & 7)) & 1; }
static void window(void)
{
    if (talk_on(win)) { talk_use(win); talk_clear(); }
    else talk_open(win, who[win], sys_flag(0x53) ? 2 : sys_flag(0x4F) ? 1 : 0);
}

static void show(char *s)
{
    const char *p = s;
    bool any = FALSE;
    for (const char *q = s; *q; q++) if (*q != ' ' && *q != '\n') any = TRUE;
    if (!any) return;
    while (p)
    {
        u16 used;
        window();
        lay_out(p, 1, 4, 1, &used);
        p = lay_out(p, 1, 4, used < 3 ? 2 : 1, NULL);     // une ou deux lignes : plus d'air entre elles
        u16 t = 0;
        do { box_text((t++ & 16) ? " " : "~", 37, 4); tick(); } while (!(joy_new & (BUTTON_A | BUTTON_B | BUTTON_C)));
        box_text(" ", 37, 4);
    }
}

static void say_all(void)                       // le texte en attente, sans fermer les fenêtres
{
    buf[len] = 0;
    char *p = buf;
    for (u16 i = 0; i < len; i++) if (buf[i] == '\f') { buf[i] = 0; show(p); p = &buf[i + 1]; }
    if (len) show(p);
    len = 0;
}
static void flush(void) { say_all(); talk_end(); }

static void speaker(u8 k, u8 n) { say_all(); talk_close(k); win = k; who[k] = n; }
static void turn_to(u8 k) { if (win == k) page_break(); else { say_all(); win = k; } }
static void close_one(void) { say_all(); talk_close(win); if (talk_on(win ^ 1)) win ^= 1; }

// « question \f choix 1 \n choix 2 » : rend le numéro choisi
static u16 ask(void)
{
    const char *list[4];
    u16 n = 0, i, cut = 0;
    buf[len] = 0;
    for (i = 0; i < len; i++) if (buf[i] == '\f') cut = i + 1;
    char *opt = &buf[cut];
    if (cut)
    {
        char *p = buf;
        buf[cut - 1] = 0;
        for (i = 0; i < cut - 1; i++) if (buf[i] == '\f') { buf[i] = 0; show(p); p = &buf[i + 1]; }
        show(p);
    }
    while (*opt && n < 4)
    {
        while (*opt == ' ' || *opt == '\n') opt++;
        if (!*opt) break;
        list[n++] = opt;
        while (*opt && *opt != '\n') opt++;
        if (*opt) *opt++ = 0;
    }
    len = 0;
    if (!n) return 0;
    window();
    i = choose_in(list, n, 1, 5, 1, 0, n < 3 ? 2 : 1, 0);
    return i == NONE ? n - 1 : i;
}

static void emit_number(u32 n) { char s[12]; uintToStr(n, s, 1); emit_str(s); }

// ---------------------------------------------------------------- objets

// Donne l'objet [015F] ; [0160] : le verbe de la fenêtre
static void give_scripted(void)
{
    flush();
    verb = *mem(0x160);
    give(*mem(0x15F), 0);
}

// Coffre (03:8686) : les 28 premiers dépendent d'un drapeau, les autres d'une table de boîtes déjà ouvertes
void open_chest(Obj *o)
{
    u8 n = o->value, item;
    if (n < 0x1D ? !flag(0xA9 + n) : bit(A_BOXES, n)) { message("Empty!"); return; }
    if (n < 0x1D) bit_set(A_FLAGS, 0xA9 + n, FALSE);
    else bit_set(A_BOXES, n, TRUE);
    item = start_bin[0x340 + n];
    o->open = 1;
    // munitions : pour l'arc ou les étoiles du compagnon s'il en tire, sinon des bombes, sinon cinq potions (mesuré sur la SNES)
    bool bombs = bit(A_WEAPONS, 9) || bit(A_WEAPONS, 10) || bit(A_WEAPONS, 11), shots = HAS_MATE && (MATE[C_WEAPON] == 0x2D || MATE[C_WEAPON] == 0x2E);
    if (item == 0xDE && !shots) item = 0xDD;
    if (item == 0xDD && !bombs) { give(0x10, 5); return; }
    give(item, n >= 0xF2 && n <= 0xF5 ? 25 : 0);       // les quatre coffres du dernier étage sont bien plus garnis
}

// Boutique (03:8B4C) : choisir une quantité ; [0115] : prix. Rend la quantité dans acc
static void shop(void)
{
    u8 item = acc;
    u32 price = word_at(mem(0x115)) | ((u32) *mem(0x117) << 16);
    u8 step = item >= 0xDD ? 10 : 1;
    u16 n = step;
    char s[48], t[12];
    flush();
    for (;;)
    {
        if (!talk_on(0)) talk_open(0, 0, 1);
        talk_use(0); talk_clear();
        uintToStr(n, s, 2); strcat(s, " "); strcat(s, item_name[item]); strcat(s, " : "); uintToStr(price * (n / step), t, 1); strcat(s, t); strcat(s, " GP");
        box_text(s, 2, 1);
        box_text("UP/DOWN: how many  A: buy  B: no", 2, 3);
        do tick(); while (!joy_new);
        if ((joy_new & (BUTTON_UP | BUTTON_RIGHT)) && n + step <= 99 && price * (n / step + 1) <= gp()) n += step;
        if ((joy_new & (BUTTON_DOWN | BUTTON_LEFT)) && n > step) n -= step;
        if (joy_new & BUTTON_B) { talk_end(); acc = 0; return; }
        if (joy_new & (BUTTON_A | BUTTON_C))
        {
            if (price * (n / step) <= gp()) break;
            sfx(SFX_BAD);
            message("Not enough GP.");
        }
    }
    talk_end();
    add_gp(-(s32) (price * (n / step)));
    verb = 4;
    give(item, n);
    acc = n;
}

// ---------------------------------------------------------------- interprète

static void run(u16 pc, u16 end);

// Sous-programmes communs remplacés ; vrai si l'adresse est connue
static bool native(u16 a)
{
    switch (a)
    {
        case 0xA80E: page_break(); return TRUE;                         // bouton, puis page suivante
        case 0x83E7: turn_to(0); return TRUE;                           // première, seconde fenêtre
        case 0x83F7: turn_to(1); return TRUE;
        case 0x84C2: close_one(); return TRUE;
        case 0x8457: flush(); return TRUE;                              // ferme les fenêtres
        case 0x878A: give_scripted(); return TRUE;
        case 0x8162: M(0x1090) = 0xFF; M(0x10A1) = 0xFF; return TRUE;   // le compagnon s'en va
        case 0x8678: message("Empty!"); return TRUE;
        case 0x855B: { char t[24]; flush(); strcpy(t, mate_name()); strcat(t, " joined!"); message(t); return TRUE; }
        case 0x8000: case 0x85EE: case 0x86C2: return TRUE;             // effets d'écran
        case 0x8DAA: case 0x8DAC: acc = ask(); return TRUE;
        case 0x8383: emit_str(item_name[(u8) acc]); return TRUE;
        case 0x81D6: emit_number(acc); return TRUE;
        case 0x8B4C: shop(); return TRUE;
    }
    return FALSE;
}

static void call(u16 a) { if (!native(a) && depth < 24) { depth++; run(a, 0); depth--; } }

static void word_text(u8 n)             // dictionnaire de 03:BA35
{
    u16 p = 0x3A35;
    while (n--) p += 1 + script_bin[p];
    run(p + 0x8001, p + 0x8001 + script_bin[p]);
}

static bool compare(u8 how, u32 v)      // noms de FFMQRando : « v ? acc »
{
    switch (how)
    {
        case 0: return acc > v;
        case 1: return acc >= v;
        case 2: return acc < v;
        case 3: return acc <= v;
        case 4: return acc == v;
        default: return acc != v;
    }
}

static u32 value(const u8 *p, u8 size) { return p[0] | (size > 1 ? (u32) p[1] << 8 : 0) | (size > 2 ? (u32) p[2] << 16 : 0); }
static void store(u16 a, u32 v, u8 size)
{
    if (a == 0x500) music(v & 0xFF);            // les demandes de son passent par ces adresses
    if (a == 0x505) sfx(v);
    while (size--) { *mem(a++) = v; v >>= 8; }
}

static void run(u16 pc, u16 end)
{
    while (!end || pc < end)
    {
        const u8 *p = &script_bin[pc & 0x7FFF];
        u8 c = *p++;
        if (c >= 0x80) { emit(char_map[c & 0x7F]); pc++; continue; }
        if (c >= 0x30) { pc++; word_text(c - 0x30); continue; }
        if (c != 5)
        {
            u16 a = word_at(p);
            pc += 1 + op_size[c];
            switch (c)
            {
                case 0x00: return;
                case 0x01: case 0x02: case 0x06: emit('\n'); break;
                case 0x07: if (p[2] == 3) call(a); break;
                case 0x08: call(a); break;
                case 0x09:                                              // code machine d'origine
                    if (a == 0xDA5C) acc = count_item(acc);
                    if (a == 0x80E9) { Obj *o = &obj[*mem(0x1502) % MAX_OBJ]; *mem(0x1500) = o->x; *mem(0x1501) = o->y; }
                    break;
                case 0x0A: pc = a; break;
                case 0x0B: if (compare(4, p[0])) pc = word_at(p + 1); break;
                case 0x0C: store(a, p[2], 1); break;
                case 0x0D: store(a, word_at(p + 2), 2); break;
                case 0x0E: store(a, value(p + 2, 3), 3); break;
                case 0x0F: acc = *mem(a); break;
                case 0x10: acc = word_at(mem(a)); break;
                case 0x11: store(a, acc, 1); break;
                case 0x12: store(a, acc, 2); break;
                case 0x13: acc += p[0]; break;
                case 0x14: acc &= p[0]; break;
                case 0x17: sys[p[0] >> 3] &= ~(1 << (p[0] & 7)); break;
                case 0x29: sys[p[0] >> 3] |= 1 << (p[0] & 7); break;
                case 0x1A: speaker(0, p[0]); break;                              // fenêtre principale
                case 0x1C: flush(); break;                              // ferme tout
                case 0x1B: speaker(1, p[0]); break;                         // seconde fenêtre
                case 0x1D: emit_str(p[0] && p[0] < 5 ? NAMES[p[0]] : hero_name()); break;
                case 0x1E: emit_str(item_name[p[0]]); break;
                case 0x1F: emit_str(p[0] < place_names ? place_name[p[0]] : ""); break;
                case 0x20: emit_str(p[0] < FOES ? foe_data[p[0]].name : ""); break;
                case 0x23: bit_set(A_FLAGS, p[0], TRUE); break;
                case 0x2B: bit_set(A_FLAGS, p[0], FALSE); break;
                case 0x2D: bits = a; break;
                case 0x2F: bits = A_ITEMS; break;
                case 0x2E: if (flag(p[0])) pc = word_at(p + 1); break;
                case 0x2A:
                    flush();
                    while ((a = word_at(&script_bin[pc & 0x7FFF])) != 0xFFFF) { pc += 2; if (a >= 0x8000) call(a); else do_action(a); }
                    pc += 2;
                    break;
                case 0x2C:
                    if (a >= 0x8000) call(a); else { flush(); do_action(a); }
                    break;
            }
            continue;
        }
        c = *p++;
        u16 a = word_at(p);
        pc += 2 + op5_size[c];
        if (c >= 0x92 && c <= 0xCD)                                     // comparaisons : 5 sortes d'opérandes, saut ou appel
        {
            u8 k = (c - 0x92) / 12, how = (c - 0x92) % 12, size = k == 0 ? 1 : k == 1 || k == 3 ? 2 : 3;
            u32 v = value(k < 3 ? mem(a) : p, size);
            u16 to = word_at(p + (k < 4 ? 2 : 3));
            if (compare(how % 6, v)) { if (how < 6) pc = to; else call(to); }
            continue;
        }
        if (c >= 0x40 && c <= 0x6A)                                     // calculs
        {
            static const u8 FIRST[] = { 0x41, 0x47, 0x4D, 0x51, 0x55, 0x59, 0x5F, 0x65, 0x6B };
            if (c == 0x40) { acc = value(mem(a), 3); continue; }
            u8 k = 0;
            while (c >= FIRST[k + 1]) k++;
            u8 i = c - FIRST[k];
            u32 v;
            if (k >= 2 && k <= 4) v = i == 0 ? p[0] : i == 1 ? a : i == 2 ? *mem(a) : word_at(mem(a));
            else v = i < 3 ? value(p, i + 1) : value(mem(a), i - 2);
            switch (k)
            {
                case 0: acc += v; break;
                case 1: acc -= v; break;
                case 2: acc *= v; break;
                case 3: if (v) acc /= v; break;
                case 4: if (v) acc %= v; break;
                case 5: acc &= v; break;
                case 6: acc |= v; break;
                default: acc ^= v;
            }
            acc &= 0xFFFFFF;
            continue;
        }
        switch (c)
        {
            case 0x01: if (a & 0x8080) { flush(); do tick(); while (!(joy_new & (BUTTON_A | BUTTON_B | BUTTON_C))); } break;
            case 0x02: pc = a; break;
            case 0x04: if (acc < p[0]) pc = word_at(p + 1); break;
            case 0x05: if (acc >= p[0]) pc = word_at(p + 1); break;
            case 0x06: if (acc > p[0]) pc = word_at(p + 1); break;
            case 0x07: if (acc <= p[0]) pc = word_at(p + 1); break;
            case 0x09: if (acc != p[0]) pc = word_at(p + 1); break;
            case 0x0B: if (!flag(p[0])) pc = word_at(p + 1); break;
            case 0x0C: if (bit(bits, p[0])) pc = word_at(p + 1); break;
            case 0x0D: if (!bit(bits, p[0])) pc = word_at(p + 1); break;
            case 0x0E: call(a); break;
            case 0x12: if (flag(p[0])) call(word_at(p + 1)); break;
            case 0x13: if (!flag(p[0])) call(word_at(p + 1)); break;
            case 0x14: if (bit(bits, p[0])) call(word_at(p + 1)); break;
            case 0x15: if (!bit(bits, p[0])) call(word_at(p + 1)); break;
            case 0x18: if (a == 0x1000) emit_str(hero_name()); break;
            case 0x24: { u16 to = word_at(p + 2); for (u8 n = p[4]; n--; a++, to++) *mem(to) = *mem(a); break; }
            case 0x3A: store(a, acc, 3); break;
            case 0x3B: acc = p[0]; break;
            case 0x3C: acc = a; break;
            case 0x3D: acc = value(p, 3); break;
            case 0x7C: if (acc == p[0]) call(word_at(p + 1)); break;
            case 0x7D: if (acc != p[0]) call(word_at(p + 1)); break;
            case 0x7E: acc = (acc + 1) & 0xFFFFFF; break;
            case 0x7F: acc = (acc - 1) & 0xFFFFFF; break;
            case 0xD2: acc = p[0] ? random() % p[0] : 0; break;
            case 0xDB:                                                  // aiguillage
                if (acc < p[0]) pc = word_at(&script_bin[(pc + 2 * (u16) acc) & 0x7FFF]);
                else pc += 2 * p[0];
                break;
            case 0xDF: acc = (u8) acc == 0x10 ? 25 : (u8) acc == 0x12 ? 50 : 10; store(0x115, acc, 3); break;
            case 0xE1: flush(); wait(p[0]); break;
            case 0xE4: flush(); while (!battle(p[0], p[1])) ; draw_area(); break;          // un combat de l'histoire ne se fuit pas
            case 0xE6: join(p[0]); break;
            case 0xE7: case 0xE8: heal_party(); break;
            case 0xED: acc = word_at(mem(a)); break;
            case 0xF1: store(a, p[2], 1); break;
            case 0xFC: if (sys[p[0] >> 3] & (1 << (p[0] & 7))) pc = word_at(p + 1); break;
            case 0xFD: if (!(sys[p[0] >> 3] & (1 << (p[0] & 7)))) pc = word_at(p + 1); break;
            case 0xFE: if (sys[p[0] >> 3] & (1 << (p[0] & 7))) call(word_at(p + 1)); break;
            case 0xFF: if (!(sys[p[0] >> 3] & (1 << (p[0] & 7)))) call(word_at(p + 1)); break;
        }
    }
}

void run_script(u16 pc)
{
    *mem(0xE8B) = FACING;
    bits = A_ITEMS;
    depth++;
    run(pc, 0);
    depth--;
    if (!depth) flush();
}

void run_talk(u8 n) { win = 0; who[0] = n; if (n < 0x7C) run_script(word_at(&script_bin[0x55E5 + 2 * n])); }
void run_tile(u8 n) { win = 0; who[0] = 0; if (n < 0x50) run_script(word_at(&script_bin[0x3B81 + 2 * n])); }
