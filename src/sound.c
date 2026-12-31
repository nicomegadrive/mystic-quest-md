// Musique et bruitages (pilote XGM2 de SGDK). La voix PCM 3 est réservée aux bruitages.
#include "game.h"

extern const u8 music_bin[], sfx_bin[];
static u8 track = NONE8;

void sound_init(void) { XGM2_load(music_bin); }

u8 music_now(void) { return track; }

void music(u8 n)                                // 0 : silence ; le même morceau n'est pas relancé
{
    if (n == track || n >= SONGS) return;
    track = n;
    if (n) XGM2_playTrack(n); else XGM2_stop();
}

void sfx(u8 n)
{
    if (n >= SFX || !sfx_len[n]) return;
    XGM2_playPCMEx(sfx_bin + sfx_pos[n], sfx_len[n], SOUND_PCM_CH3, 6, FALSE, FALSE);
}

void sfx_stop(void) { XGM2_stopPCM(SOUND_PCM_CH3); }           // coupe le bruitage en cours (commande 80 de l'original)
