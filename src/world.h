// Données converties depuis la ROM SNES (voir tools/convert.py)
#ifndef WORLD_H
#define WORLD_H
#include <genesis.h>

#define AREAS       108
#define NODES       57
#define TILE_BG     16          // comme dans tools/convert.py
#define MAX_OBJ     24          // idem
#define FOES        81
#define ATTACKS     0x9C        // numéros 0x40 à 0xDB
#define BACKS       36
#define EFFECTS     0x45
#define NONE        0xFF

typedef struct { u16 w, h, ntiles, loop; const u8 *cells; const u32 *tiles; const u16 *meta, *meta_b; const u8 *prop; } MapData;     // meta_b : les blocs du second plan, parfois à demi éclairés
extern const u32 *const pose_gfx[][9];
typedef struct { const u32 *frame[8]; u16 n, pal, pose; } GfxData;                 // haut, droite, bas, gauche : 2 images chacun
typedef struct { u8 x, y, type, gfx, facing, layer, solid, person, push, top, flag, value, pace, roam, speed; } ObjData;    // top : on passe dessus, ou le grappin s'y accroche
typedef struct { u8 x, y, value; } ExitData;                            // cases à événement
typedef struct { u8 area, x, y, facing, place; } TeleData;
typedef struct { u8 area, flag, map; const u32 *wet; u16 wet_pal, pal[64]; } AltData;            // autres couleurs une fois un drapeau levé
typedef struct {
    u8 map, name, floor; u16 gfx, ngfx, obj, nobj, exit, nexit;
    u8 music, back, arg, bx, by, mode, sx, sy, sf, fight, turn;           // fight, turn : décor des combats, drapeau qui le change
    u16 live; u8 nlive; u16 glow; u8 nglow;                             // tuiles et couleurs animées
    u8 flow; s8 flowx, flowy;                                           // défilement du second plan
    const u32 *wet; u16 wet_pal;                                        // jambes du héros vues à travers l'eau ou le sable (huit images de deux tuiles), et leur palette
    u16 cast[3];                                                        // couleurs ajoutées pour les personnages dans les palettes du décor, un bit chacune
    u8 ink[2][8];                                                       // couleurs des gestes du héros et des outils
    u16 pal[64];
} AreaData;
typedef struct { u8 x, y, to[4]; u16 steps[4]; u8 flag[4], open; u16 go; const char *name; } NodeData;
typedef struct {
    const u16 *map; const u32 *tiles; u16 ntiles, w, h, maps, pal[16];  // map : l'image normale, puis de plus en plus blessée (ou transformée)
    const char *name; u16 hp; u8 att, def, spd, mag, mdef, meva, acc, eva;
    u16 resist; u8 weak, level, xp, gp, script[9], trait;
} FoeData;
typedef struct { u8 power, kind, hits, element, ailment, all, sound, fx, acc; } AttackData;

typedef struct { u8 form, lut[3][16]; u16 pal[16]; } MixData;           // plusieurs espèces de monstres, une palette
typedef struct { u16 tile; u8 period, n; const u32 *frames; } LiveData; // tuile animée : n images à la suite
typedef struct { u8 at, period, n; const u16 *colors; } GlowData;       // couleur animée
typedef struct { u16 script, pal[8]; } FxData;                          // effet de combat
typedef struct { const u32 *tiles; u16 ntiles, pal[16], cells[68]; } BackData;  // 16 blocs de 2x2 en haut, 1 pour le sol
typedef struct { u8 x, y, flag, block, flip, pal; } PlaceData;               // lieux dessinés sur la carte du monde

// écran titre : images entières, puis sprites pas à pas
typedef struct { u16 time, ntiles; u8 x, y, w, h; const u32 *tiles; const u16 *cells; } TitleMovie;
typedef struct { u16 time, dim; const u16 *sprites; } TitleStep;             // dim : décor à demi éclairé ; sprites : nombre, puis x, y, image
typedef struct { const u32 *tiles; const u16 *cells; u16 ntiles; } TitleStill;
typedef struct {
    u16 movies, steps, flash, hit, start, press, pal[64];
    TitleStill still[2];                                                    // le logo ; « Press any button »
    const u32 *tiles; u16 ntiles; const u32 *dark; u16 ndark;               // sprites ; cristaux éteints
} TitleData;

extern const TitleMovie title_movie[];
extern const TitleStep title_step[];
extern const TitleData title_data;
extern const u16 title_cells[];
extern const u8 title_white[];
extern const MapData map_data[];
extern const u8 *const cloud_data[4];                                       // nuages de la carte du monde, après 0 à 3 cristaux
extern const GfxData gfx_data[];
extern const ObjData obj_data[];
extern const ExitData exit_data[];
extern const AreaData area_data[];
extern const AltData alt_data[];
extern const TeleData tele_a[], tele_b[], tele_c[], tele_d[];
extern const NodeData node_data[];
extern const u8 name_grid[], step_data[], place_names, op_size[], op5_size[];
extern const char *const place_name[], *const item_name[], char_map[];
extern const FoeData foe_data[];
extern const AttackData attack_data[];
extern const u8 form_data[][4], group_data[][3];
extern const MixData mix_data[];
extern const LiveData live_data[];
extern const GlowData glow_data[];
extern const FxData fx_data[];
extern const u8 fx_script[], *const act_data;
extern const u16 tool_tiles, fx_image[][4];
extern const u32 *const tool_gfx, *const digit_gfx, *const state_gfx, *const fx_gfx;
extern const BackData back_data[];
extern const u8 field_back[], glyph_code[], icon_line[];
extern const u16 icon_pal[], ui_tiles, place_blocks, places;
extern const u8 lava_ink[4];                                                 // couleurs empruntées par la lave du volcan : orange, celle qui change, blanc, contour
extern const u32 *const ui_gfx, *const glyph_gfx, *const icon_gfx, *const place_gfx;
extern const PlaceData place_data[];
extern const u32 *const party_gfx[35];
extern const u16 party_pal[];
extern const u32 sfx_pos[];
extern const u16 sfx_len[];
extern const u8 script_bin[], zones_bin[], start_bin[];                 // banque 3 ; 06:B800-BFFF ; 0C:D0B0-D3EF

enum { SONGS = 27, SFX = 67 };
enum { OBJ_TALK, OBJ_BATTLE, OBJ_CHEST, OBJ_SPOT };
enum { UP, RIGHT, DOWN, LEFT };
#endif
