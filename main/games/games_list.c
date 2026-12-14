#include "games_list.h"

#include "pong.h"
#include "space_invaders.h"
#include "asteroids.h"
#include "breakout.h"
#include "scramble.h"
#include "snake.h"
#include "lunar_lander.h"
#include "night_driver.h"
#include "pacman.h"
#include "paratrooper.h"
#include "frogger.h"
#include "tetris.h"
#include "commando.h"
#include "manhattan.h"

const game_entry_t games_list[NUM_GAMES] = {
    { "MANHATTAN",        game_manhattan_run },
    { "COMMANDO",         game_commando_run },
    { "PONG",           game_pong_run },
    { "SPACE INVADERS", game_space_invaders_run },
    { "ASTEROIDS",      game_asteroids_run },
    { "BREAKOUT",       game_breakout_run },
    { "SCRAMBLE",       game_scramble_run },
    { "SNAKE",          game_snake_run },
    { "LUNAR LANDER",   game_lunar_lander_run },
    { "NIGHT DRIVER",   game_night_driver_run },
    { "PAC-MAN",        game_pacman_run },
    { "PARATROOPER",    game_paratrooper_run },
    { "FROGGER",        game_frogger_run },
    { "TETRIS",         game_tetris_run },
    
    
};

// Mismo orden que games_list[]
const int games_hs_id[NUM_GAMES] = {
    MH_GAME_ID,   CMD_GAME_ID,  PONG_GAME_ID, SI_GAME_ID,
    AS_GAME_ID,   BRK_GAME_ID,  SCR_GAME_ID,  SN_GAME_ID,
    LL_GAME_ID,   ND_GAME_ID,   PM_GAME_ID,   PT_GAME_ID,
    FR_GAME_ID,   TT_GAME_ID,
};
