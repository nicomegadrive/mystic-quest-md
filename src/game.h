// Ce que partagent les parties du jeu
#ifndef GAME_H
#define GAME_H
#include "world.h"

#define SCREEN_W    320
#define SCREEN_H    224
#define FIELD_H     192                 // au-dessus de la barre d'état
#define STACK       8

typedef struct { u8 on, x, y, face, layer, solid, person, type, gfx, flag, value, open, push, top, pace, roam, left, speed, look; s16 px, py; } Obj;     // left : pixels qui restent à un promeneur
typedef struct { u8 area, x, y; } Spot;

// Mémoire du jeu d'origine : les scripts lisent et écrivent aux adresses de la SNES
typedef struct {
    u32 magic;
    u8 zero[0x180];             // 0000-017F
    u8 main[0x280];             // 0E80-10FF : drapeaux, objets, héros (1000), compagnon (1080)
    u8 misc[0x20];              // 1500-151F
    u32 beaten[AREAS];          // monstres battus depuis le passage sur la carte du monde
    Spot stack[STACK];
    u8 depth, area, x, y, facing, layer, walls;
} Game;
extern Game g;

#define M(a)        (g.main[(a) - 0xE80])
#define NODE        M(0xE88)
#define FACING      M(0xE8B)
#define PARTNER     M(0xE92)            // compagnon : 1 à 8
#define WEAPON      M(0x1031)
#define BOMBS       M(0x1030)
#define SHOTS       M(0x10B0)
#define HERO        (&M(0x1000))
#define MATE        (&M(0x1080))
#define HAS_MATE    (M(0x1090) != 0xFF)
#define WINDOW_COLOR 0xE9C             // couleur SNES des fenêtres
#define A_FLAGS     0xEA8
#define A_ITEMS     0xEA6
#define A_BOXES     0xEC8
#define A_BOMBED    0xF48
#define A_CUT       0xF68
#define A_WEAPONS   0x1032
#define A_ARMORS    0x1035
#define A_SPELLS    0x1038
// dans une fiche de personnage (1000 ou 1080)
enum { C_LEVEL = 0x10, C_XP, C_HP = 0x14, C_MAXHP = 0x16, C_MP = 0x18, C_MAXMP = 0x1B, C_STATUS = 0x21, C_ATT, C_DEF, C_SPD, C_MAG,
       C_CORE, C_BONUS = 0x2A, C_WEAPON = 0x31, C_SPELLS = 0x38, C_MDEF = 0x3E, C_ACC = 0x40, C_EVA };

// main.c
extern Obj obj[MAX_OBJ];
extern s16 hx, hy, px, py;
extern u16 joy, joy_new;
extern bool scene;                      // le terrain est à l'écran : ses animations tournent
void tick(void);
void frame(void);
void wait(u16 n);
void draw_area(void);
void do_action(u16 w);
void load_area(u8 no, s16 x, s16 y, u8 f);
void to_world(u8 place);
void box_open(u16 rows);
void box_close(void);
void talk_open(u16 k, u8 who, u8 how);      // les deux fenêtres de dialogue, près des personnages
void talk_use(u16 k);
void talk_clear(void);
void talk_close(u16 k);
void talk_end(void);
void iris_close(bool slow);               // le carré noir qui se referme sur le héros
bool talk_on(u16 k);
void box_clear(void);
void box_text(const char *s, u16 x, u16 y);
void box_num(u32 n, u16 x, u16 y, u16 w);               // aligné à droite sur w signes
void ui_frame(u16 x, u16 y, u16 w, u16 h);
void ui_tile(u16 k, u16 n, u16 x, u16 y);               // n morceaux de l'interface à partir du k-ième
void status_word(u8 status, u16 slot, u16 x, u16 y);
void ui_gauge(u32 v, u32 max, u16 x, u16 y, u16 w);
void ui_icon(u8 item, u16 x, u16 y);                    // menus seulement : icon_open a chargé les images
void icon_open(void);
void ui_black(bool on);                                // menus seulement : cadres et textes sur fond noir
u16 ui_color(void);                                     // couleur des fenêtres
void ui_put(u16 attr, u16 x, u16 y);
#define TILE_UI     (TILE_FONT_INDEX - 64)
enum { UI_AUTO = 6, UI_MANUAL = 8, UI_LEV = 11, UI_WHITE = 14, UI_BLACK = 18, UI_WIZARD = 22, UI_GAUGE = 26, UI_END = 35, UI_DOT = 38, UI_CORNER = 39, UI_ICONS = 44 };
void ui_small(u16 slot, u8 item, u16 x, u16 y);
void found(const char *s, u8 icon, u8 qty);
u8 *ammo_of(u8 *c, u8 w);
extern u8 verb;                              // 0 Found, 1 Received, 2 Learned to use, 3 Won, 4 Bought ; revient à 0 après give()
void message(const char *s);
void joined(const char *s);
void ask_name(void);
const char *hero_name(void);
extern bool quiet;                      // en combat, le curseur des choix ne fait pas de bruit
void title_scene(void);                                 // jusqu'à un bouton
u16 choose(const char *const *list, u16 n, u16 x, u16 y);
u16 choose_in(const char *const *list, u16 n, u16 cols, u16 x, u16 y, u16 dx, u16 dy, u16 first);

// script.c
u8 *mem(u16 a);
u16 word_at(const u8 *p);
void put_word(u8 *p, u16 v);
bool bit(u16 a, u16 n);
void bit_set(u16 a, u16 n, bool on);
bool flag(u8 n);
void run_talk(u8 n);
void run_tile(u8 n);
void run_script(u16 pc);
void open_chest(Obj *o);

// sound.c
void sound_init(void);
void music(u8 n);
u8 music_now(void);
void sfx(u8 n);
void sfx_stop(void);
enum { SFX_MOVE = 65, SFX_LETTER = 66, SFX_BAD = 0x2C, SFX_OK = 0x2D, SFX_JUMP = 0x29, SFX_BOMB = 0x06, SFX_BIG_BOMB = 0x08, SFX_DOOR = 0x33,  SFX_ITEM = 0x25, SFX_KEY_ITEM = 0x26, SFX_LEVEL = 0x2A, SFX_BLAST = 0x3E,
       SFX_DEATH = 0x3F, SFX_CURE = 0x14, SFX_SLASH = 0x02, SFX_CHOP = 0x0A, SFX_SHOT = 0x07, SFX_CLAW = 0x04, SFX_CATCH = 0x05, SFX_CLANK = 0x2F, SFX_SPIN = 0x2B, SONG_VICTORY = 4, SONG_JOINED = 0x15, SONG_TITLE = 24 };
#define NONE8 0xFF

// party.c
void new_game(void);
void hero_stats(void);
void give(u8 item, u8 qty);
u8 count_item(u8 item);
bool take_item(u8 item);
void add_gp(s32 n);
u32 gp(void);
void add_xp(u32 n);
void heal_party(void);
bool cure(u8 *c, u16 percent);
void join(u8 n);
const char *mate_name(void);

u32 next_level(u16 l);
bool magic_full(const u8 *c);
bool save_exists(void);
void save_game(void);
bool load_game(void);

// battle.c
bool battle(u8 group, u8 back);  // back : numéro du décor ; vrai : gagné, faux : fui

// menu.c
void main_menu(void);
#endif
