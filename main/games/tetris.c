/**
 * tetris.c -- portado de ArcadePi, mismo concepto (7 piezas SRS,
 * wall-kicks simplificados, tabla de velocidad por nivel clásica),
 * adaptado a ArcadeColor. Ver los mismos principios de adaptación
 * que en asteroids.c/breakout.c:
 *
 *  - Resolución: 320x240 fija (literales, no TFT_WIDTH/TFT_HEIGHT,
 *    igual que asteroids.c/breakout.c).
 *  - Controles: el original leia variables globales de hardware
 *    (enc1_count, btn1_pressed...) directamente. Aqui se usa
 *    controls.h como en el resto de juegos:
 *      eje X del stick = mover columna, BTN_J*_A (flanco) = rotar,
 *      BTN_J*_B (mantenido) = caida suave, click del stick
 *      (J*_SW, flanco) = caida instantanea ("hard drop") -- mismo
 *      papel que el hyperdrive de asteroids.c.
 *  - Botones: se usan INDICES (0..5) de controls_button_*(), tal
 *    cual los documenta controls.h de ESP32: 0=J1_A, 1=J1_B,
 *    2=J2_A, 3=J2_B, 4=J1_SW, 5=J2_SW. controls.h no define estos
 *    nombres, asi que se definen aqui mas abajo.
 *  - Sin pausa (SW) ni "ghost piece": no existen en el resto de
 *    juegos de este proyecto y se ha preferido mantener el mismo
 *    nivel de sencillez en vez de anadir mecanicas nuevas.
 *  - Sin hs_input/TT_ENTER_NAME: highscores_enter() bloqueante, como
 *    en los otros juegos.
 *  - Menu de seleccion rediseñado: ahora es un cursor de 3 opciones
 *    (1 JUGADOR / 2 JUGADORES / MUSICA ON-OFF) navegable con el
 *    encoder, en vez del toggle directo 1P<->2P de antes. La tercera
 *    opcion alterna music_enabled, que solo controla la musica de
 *    partida (sound_start_tetris_music) -- la musica de menu no se ve
 *    afectada. Debajo del titulo se dibuja ademas una fila decorativa
 *    de 7 bloques de color (uno por cada tetrimino), puramente visual.
 *  - Union de J2 a mitad de partida: en modo 1 jugador, pulsar el
 *    switch del encoder de J2 (BTN_IDX_J2_SW, el mismo boton que
 *    usa J2 para su hard drop) activa a J2 sin tocar el progreso de
 *    J1 -- ver activate_player2_midgame(). J1 sigue jugando su
 *    partida en curso; J2 simplemente arranca su tablero desde cero
 *    en el lado que antes mostraba "PULSA PARA JUGAR".
 *  - Render incremental: el tablero de cada jugador se compara
 *    celda a celda contra el ultimo fotograma dibujado (como el
 *    borrado dirigido de bricks en breakout.c) en vez de reescribir
 *    pieza a pieza -- mas simple y evita tener que rastrear a mano
 *    la posicion anterior de la pieza activa.
 *  - Bucle propio: game_tetris_run(mode), igual que
 *    game_asteroids_run(mode).
 *  - Bloques con relieve (draw_block): separación negra de 1 px, borde
 *    claro arriba/izquierda, oscuro abajo/derecha y brillo; también en la
 *    siguiente pieza y la decoración del menú.
 *  - HUD: los borrados de puntuación/nivel ya no pisan los bordes de los
 *    tableros (HUD_CLEAR_X/W).
 *  - 2 jugadores, ataque: al hacer líneas se le añaden ladrillos al rival
 *    (GARBAGE_PER_LINES), en huecos de filas donde ya tiene piezas.
 *  - 2 jugadores, final: en cuanto uno pierde se acaba la partida y sale
 *    "PLAYER 1/2 WINS!" (o "EMPATE!" si pierden a la vez).
 *  - 1 jugador: al perder sale el cuadro "GAME OVER" en su tablero.
 *  - Controles de partida (ambos jugadores): stick hacia abajo = caída
 *    rápida (antes el botón B); B gira al revés que A; el movimiento lateral
 *    necesita MOVE_STEP de recorrido por columna y repite suave al mantener
 *    (MOVE_FIRST_REPEAT_MS / MOVE_REPEAT_MS).
 *  - Selector de nivel de salida (1..5) en el menú: arranca con la velocidad
 *    de START_LEVEL_IDX[nivel-1]; el HUD y el multiplicador de puntos usan
 *    el nivel mostrado (nivel de salida + líneas/10).
 *  - Líneas: al completar 1-3 líneas suena sound_effect_coin() y con 4
 *    sound_effect_powerup(); el jugador que las hace hace una pausa de
 *    LINE_CLEAR_MS (500 ms) con las filas parpadeando en blanco antes de
 *    que se quiten y salga la siguiente pieza.
 *  - Pantalla de selección: el stick cambia de opción con umbral
 *    MENU_STEP, un cambio por movimiento y repetición suave si se
 *    mantiene inclinado (MENU_FIRST_REPEAT_MS / MENU_REPEAT_MS).
 *  - J2 a mitad de partida: su tablero arranca vacío (se salta su entrada en
 *    el tick en que se une, para que el click no dispare su hard drop).
 *
 * PORT A ESP32 -- igual que el resto de juegos ya portados: nada de
 * Pico SDK (pico/stdlib.h, absolute_time_t, sleep_ms, time_us_32),
 * sustituido por esp_timer.h + FreeRTOS:
 *  - Tiempo real: last_tick_time era absolute_time_t -- ahora un
 *    uint32_t en ms via esp_timer_get_time() (now_ms()). El calculo
 *    de elapsed_ms (limites 1..50 ms) no cambia.
 *  - Bucle a ritmo fijo con vTaskDelayUntil() a 60 FPS en vez de
 *    sleep_ms(8). La gravedad ya usa tiempo real (elapsed_ms), asi
 *    que esto solo evita que el bucle corra sin descanso.
 *  - CONTROL -- cambio de eje real: mover columna usaba
 *    controls_get_raw_delta(idx), que en ESP32 es el eje Y del
 *    stick; como el movimiento es horizontal se usa
 *    controls_get_raw_delta_x(idx). Lo mismo para el selector de
 *    menu (cursor de 3 opciones) y la deteccion de actividad en
 *    demo. El umbral move_accum (4 = una columna) no cambia: si el
 *    stick se siente demasiado rapido/lento, es el primer numero a
 *    tocar (busca "move_accum >= 4" en handle_player_input()).
 *  - J2 a mitad de partida: antes el switch de encoder de J2; ahora
 *    el click del stick de J2 (indice 5), el mismo que hace su
 *    hard drop.
 *  - Sonido: sound.h SI tiene sound_start/stop_tetris_music() (canales
 *    1+2 en bucle), asi que la musica de partida se mantiene.
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tetris.h"
#include "../renderer.h"
#include "../st7789.h"
#include "../controls.h"
#include "../highscores.h"
#include "../sound.h"

// ---------------------------------------------------------------------------
// Area de juego -- literales fijos, igual que asteroids.c/breakout.c
// ---------------------------------------------------------------------------
#define SCREEN_W 320
#define SCREEN_H 240

#define PLAY_X   4
#define PLAY_Y   3
#define PLAY_W   (SCREEN_W - 2 * PLAY_X)   // 312
#define PLAY_H   (SCREEN_H - 2 * PLAY_Y)   // 234
#define CX       (PLAY_X + PLAY_W / 2)

#define TICKS_S  60   // referencia nominal para contar iteraciones del bucle
                       // (pantallas de pausa/game over/scores), igual que en
                       // asteroids.c/breakout.c -- NO se usa para la caida de
                       // las piezas, que usa tiempo real (ver mas abajo).

// ---------------------------------------------------------------------------
// Botones -- ver nota larga en la cabecera del archivo sobre por que
// estos son INDICES (0..5) y no los PIN_* de controls.h.
// ---------------------------------------------------------------------------
#define BTN_IDX_J1_A     0
#define BTN_IDX_J1_B     1
#define BTN_IDX_J2_A     2
#define BTN_IDX_J2_B     3
#define BTN_IDX_J1_SW    4
#define BTN_IDX_J2_SW    5

// Ritmo objetivo del bucle principal (vTaskDelayUntil en
// game_tetris_run). La gravedad usa tiempo real, no depende de esto.
#define TARGET_FPS 60

// Tiempo real en ms desde el arranque (sustituye a absolute_time_t).
static inline uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

// ---------------------------------------------------------------------------
// Tablero -- 10x20 visibles + 2 filas ocultas arriba para que las
// piezas puedan aparecer sin recortarse (convencion estandar).
//
// Layout nuevo: los DOS tableros (J1 y J2) se ven siempre, uno a cada
// lado de la pantalla, y ocupan casi todo el alto (240 px). El hueco
// que queda en medio se usa como columna de HUD: titulo "TETRIS" y,
// debajo, el marcador de cada jugador (etiqueta, puntuacion, nivel y
// recuadro con la siguiente pieza). En 1 jugador, el area de J2 (a la
// derecha) muestra "PULSA PARA JUGAR" en vez de un tablero vacio.
// ---------------------------------------------------------------------------
#define BOARD_COLS      10
#define VISIBLE_ROWS    20
#define HIDDEN_ROWS      2
#define BOARD_ROWS      (VISIBLE_ROWS + HIDDEN_ROWS)
#define CELL_SIZE        10                                // era 8: tablero mas grande
#define BOARD_W         (BOARD_COLS   * CELL_SIZE)         // 100
#define BOARD_H         (VISIBLE_ROWS * CELL_SIZE)         // 200
#define BOARD_MARGIN     6                                  // hueco a los bordes izq/dcha
#define BOARD_Y          18                                 // 18..218 de 240 -> pegado arriba/abajo

// Columna central entre J1 (izquierda) y J2 (derecha).
#define CENTER_X        (BOARD_MARGIN + BOARD_W)                    // 106
#define CENTER_W        (SCREEN_W - 2 * (BOARD_MARGIN + BOARD_W))   // 108
#define CENTER_CX       (CENTER_X + CENTER_W / 2)                   // 160 (== centro pantalla)

#define COLOR_P0  COLOR_CYAN
#define COLOR_P1  COLOR_YELLOW

// ---------------------------------------------------------------------------
// HUD de la columna central. Los tamanos de fila son aproximados para
// una fuente tipo 5x7 -- si en la pantalla real no queda pixel-perfect,
// basta con retocar estas constantes (todo lo demas se recalcula solo).
// ---------------------------------------------------------------------------
#define TITLE_Y            BOARD_Y                // "TETRIS", escala 2

#define HUD_TAG_H           14   // "J1"/"J2", escala 2
#define HUD_SCORE_H         14   // puntuacion, escala 2
#define HUD_LEVEL_H          9   // "NIV n" / "FIN", escala 1
#define HUD_NEXTLBL_H        9   // "SIGUIENTE", escala 1
#define HUD_ROW_GAP           2
#define HUD_NEXT_BOX         32   // recuadro con la siguiente pieza
#define NEXT_BOX_PAD          2
#define NEXT_SUBCELL        ((HUD_NEXT_BOX - 2 * NEXT_BOX_PAD) / 4)   // 7

#define HUD_BLOCK_H  (HUD_TAG_H + HUD_ROW_GAP + HUD_SCORE_H + HUD_ROW_GAP + \
                       HUD_LEVEL_H + HUD_ROW_GAP + HUD_NEXTLBL_H + HUD_ROW_GAP + \
                       HUD_NEXT_BOX)                                  // 86

#define HUD1_Y   (TITLE_Y + 18)                // marcador de J1
#define HUD2_Y   (HUD1_Y + HUD_BLOCK_H + 4)    // marcador de J2, debajo del de J1

#define HUD_TAG_OFF         0
#define HUD_SCORE_OFF      (HUD_TAG_OFF     + HUD_TAG_H     + HUD_ROW_GAP)
#define HUD_LEVEL_OFF      (HUD_SCORE_OFF   + HUD_SCORE_H   + HUD_ROW_GAP)
#define HUD_NEXTLBL_OFF    (HUD_LEVEL_OFF   + HUD_LEVEL_H   + HUD_ROW_GAP)
#define HUD_BOX_OFF        (HUD_NEXTLBL_OFF + HUD_NEXTLBL_H + HUD_ROW_GAP)

#define BOTTOM_MSG_Y       (BOARD_Y + BOARD_H + 6)   // debajo de los tableros

// Zona LIBRE de la columna central: CENTER_X coincide con la columna del borde
// derecho del tablero de J1 (y CENTER_X+CENTER_W-1 con el borde izquierdo del
// de J2). Los borrados del HUD empezaban en CENTER_X con ancho CENTER_W y se
// comían 1 px de borde en cada actualización de puntuación o nivel; ahora
// se quedan dentro de HUD_CLEAR_X..+HUD_CLEAR_W, con 2 px de margen.
#define HUD_CLEAR_X        (CENTER_X + 2)
#define HUD_CLEAR_W        (CENTER_W - 4)

// ---------------------------------------------------------------------------
// Piezas Tetrimino (SRS), wall kicks simplificados -- igual que el original
// ---------------------------------------------------------------------------
#define NUM_PIECES  7

static const uint8_t PIECE_DATA[NUM_PIECES][4][4] = {
    // 0: I
    { {0,0xF,0,0}, {0x2,0x2,0x2,0x2}, {0,0,0xF,0}, {0x4,0x4,0x4,0x4} },
    // 1: O
    { {0x6,0x6,0,0}, {0x6,0x6,0,0}, {0x6,0x6,0,0}, {0x6,0x6,0,0} },
    // 2: T
    { {0x0,0xE,0x4,0}, {0x4,0x6,0x4,0}, {0x4,0xE,0x0,0}, {0x4,0xC,0x4,0} },
    // 3: S
    { {0,0x6,0xC,0}, {0x4,0x6,0x2,0}, {0,0x6,0xC,0}, {0x4,0x6,0x2,0} },
    // 4: Z
    { {0,0xC,0x6,0}, {0x2,0x6,0x4,0}, {0,0xC,0x6,0}, {0x2,0x6,0x4,0} },
    // 5: J
    { {0x8,0xE,0,0}, {0x6,0x4,0x4,0}, {0x0,0xE,0x2,0}, {0x4,0x4,0xC,0} },
    // 6: L
    { {0x2,0xE,0,0}, {0x4,0x4,0x6,0}, {0x0,0xE,0x8,0}, {0xC,0x4,0x4,0} },
};

// Un color solido distinto por pieza -- I,O,T,S,Z,J,L (orden clasico)
static const uint16_t PIECE_COLORS[NUM_PIECES] = {
    COLOR_CYAN, COLOR_YELLOW, COLOR_MAGENTA, COLOR_GREEN,
    COLOR_RED, COLOR_BLUE, COLOR_WHITE
};

// Variantes clara/oscura de cada color para el bisel de los bloques. Se
// calculan una vez (init_piece_tints) a partir de PIECE_COLORS.
static uint16_t PIECE_HI[NUM_PIECES];
static uint16_t PIECE_LO[NUM_PIECES];

static uint16_t tint_light(uint16_t c) {
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    r += (31 - r) * 6 / 10;  g += (63 - g) * 6 / 10;  b += (31 - b) * 6 / 10;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static uint16_t tint_dark(uint16_t c) {
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    r = r * 5 / 10;  g = g * 5 / 10;  b = b * 5 / 10;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void init_piece_tints(void) {
    for (int i = 0; i < NUM_PIECES; i++) {
        PIECE_HI[i] = tint_light(PIECE_COLORS[i]);
        PIECE_LO[i] = tint_dark(PIECE_COLORS[i]);
    }
}

/*
 * Un bloque con relieve en una celda de size x size px: 1 px de separación
 * negra a la derecha y abajo (para que las piezas no se vean como una masa
 * sólida), borde superior/izquierdo claro, inferior/derecho oscuro y, en
 * celdas de 10 px o más, un brillo de 2x2 en la esquina. Pinta TODA la celda,
 * así que sirve también para sustituir lo que hubiera antes.
 */
static void draw_block(int x, int y, int size, int piece) {
    int s = size - 1;                       // lado del cuerpo (sin la separación)
    uint16_t base = PIECE_COLORS[piece], hi = PIECE_HI[piece], lo = PIECE_LO[piece];

    renderer_fill_rect(x, y, s, s, base);
    renderer_fill_rect(x,       y + s - 1, s, 1, lo);      // borde inferior
    renderer_fill_rect(x + s-1, y,         1, s, lo);      // borde derecho
    renderer_fill_rect(x,       y,         s, 1, hi);      // borde superior (pisa la esquina)
    renderer_fill_rect(x,       y,         1, s, hi);      // borde izquierdo
    if (size >= 10) renderer_fill_rect(x + 2, y + 2, 2, 2, hi);   // brillo
    renderer_fill_rect(x + s, y, 1, size, COLOR_BLACK);     // separación derecha
    renderer_fill_rect(x, y + s, s, 1, COLOR_BLACK);        // separación inferior
}

static const int KICK_X[] = { 0,  1, -1,  2, -2 };
static const int KICK_Y[] = { 0,  0,  0, -1, -1 };
#define NUM_KICKS 5

// Intervalo de caida por nivel, en ms reales (tabla clasica NES,
// convertida de "ticks a 16ms" del original a milisegundos directos)
static const int LEVEL_MS[20] = {
    768, 688, 608, 528, 448, 368, 288, 208, 128,  96,
     80,  80,  80,  64,  64,  64,  48,  48,  48,  32
};
#define SOFT_DROP_MS   50
#define LOCK_DELAY_MS 400

// Nivel de salida elegible en el menú (1..5) -> índice en LEVEL_MS con el que
// empieza la partida. Cada nivel de salida arranca más rápido: 768, 608, 448,
// 288 y 128 ms por fila. Cambia estos números para suavizar o endurecer.
#define START_LEVELS 5
static const int START_LEVEL_IDX[START_LEVELS] = { 0, 2, 4, 6, 8 };

// Entrada del stick en partida (por jugador):
//  - Movimiento lateral: hace falta acumular MOVE_STEP de movimiento para
//    mover UNA columna (antes 4 y sin límite de ritmo: con el stick inclinado
//    se movía varias columnas por tick). Si se mantiene inclinado, repite: la
//    primera repetición a los MOVE_FIRST_REPEAT_MS y las siguientes cada
//    MOVE_REPEAT_MS. Soltar el stick MOVE_IDLE_RELEASE_MS rearma el siguiente
//    movimiento al instante, así que los toques sueltos siguen siendo ágiles.
//  - Bajar la pieza rápido: stick hacia abajo (eje Y, valor positivo = abajo,
//    cambia STICK_DOWN_SIGN a -1 si en tu stick es al revés). Cuenta cuando el
//    movimiento hacia abajo supera DOWN_MIN_DELTA y al de los lados, y se
//    mantiene DOWN_HOLD_MS tras el último movimiento para no parpadear.
#define MOVE_STEP              6
#define MOVE_FIRST_REPEAT_MS   200
#define MOVE_REPEAT_MS         90
#define MOVE_IDLE_RELEASE_MS   50
#define DOWN_MIN_DELTA         1
#define DOWN_HOLD_MS           120
#define STICK_DOWN_SIGN        1

// Pausa al completar líneas: durante LINE_CLEAR_MS el jugador que las ha
// hecho no recibe entrada ni gravedad y las filas completas parpadean en
// blanco (LINE_FLASH_MS por fase); después se quitan y sale la siguiente
// pieza. Solo se detiene ESE jugador: en 2 jugadores el otro sigue jugando.
#define LINE_CLEAR_MS  500
#define LINE_FLASH_MS  100
#define FLASH_CELL       8   // valor "visual" especial: celda en fase blanca del parpadeo
#define GARBAGE_CELL     9   // ladrillo enviado por el rival (se guarda en board[][])

// 2 jugadores: ladrillos que recibe el rival según las líneas hechas de una vez.
// Para ataques más duros, p.ej.: { 0, 1, 3, 5, 8 }
static const int GARBAGE_PER_LINES[5] = { 0, 1, 2, 3, 4 };

#define BRICK_COLOR   0xB2C4   // naranja teja (RGB565)
#define BRICK_MORTAR  0xC618   // gris claro (juntas)

#define WIN_MSG_MS      2500   // tiempo mostrando el ganador antes de pedir iniciales
#define WINNER_NONE     (-1)
#define WINNER_DRAW       2

// ---------------------------------------------------------------------------
// Estado por jugador
// ---------------------------------------------------------------------------
typedef struct {
    int8_t   board[BOARD_ROWS][BOARD_COLS];  // 0=vacio, si no 1..7 = pieza+1
    int      piece, rotation, px, py;
    int      next_piece;
    uint32_t score;
    int      lines, level;   // level = índice de velocidad en LEVEL_MS
    int      start_sel;      // nivel de salida elegido en el menú (1..5)
    int      shown_level;    // nivel que se muestra en el HUD y multiplica la puntuación
    bool     active;       // false = este jugador ya perdio (tablero lleno)
    bool     fast_drop;    // stick hacia abajo mantenido (o la IA en demo)
    bool     locking;      // la pieza esta tocando algo debajo, contando el retardo de bloqueo
    int      fall_accum_ms, lock_accum_ms;
    int      move_accum;   // acumulador del eje X crudo (MOVE_STEP = una columna)
    int      move_cooldown_ms, move_idle_ms;
    bool     move_repeating;
    int      down_hold_ms; // tiempo que le queda a la caída rápida tras el último "abajo"
    int      clearing_ms;  // > 0: pausa de línea completada (la pieza ya está fijada, las filas aún no se han quitado)
    uint32_t clear_mask;   // filas del tablero (bit = fila) que se están limpiando

    // Rastro de render: ultimo tablero (con pieza incluida) dibujado,
    // para redibujar solo las celdas que han cambiado.
    int8_t   visual_prev[VISIBLE_ROWS][BOARD_COLS];
} PlayerState;

static PlayerState pl[2];
static int  board_x[2];
static int  num_players;
static bool demo;
static int  demo_ai_timer[2];

typedef enum { TT_SELECT, TT_PLAYING, TT_GAME_OVER, TT_SCORES } TtSt;
static TtSt state;

static int  blink;
static int  menu_enc_acc;
static int  menu_cooldown_ms;      // tiempo que falta para aceptar otro cambio de opción
static int  menu_idle_ms;          // tiempo con el stick en reposo
static bool menu_repeating;        // ya se ha hecho un cambio manteniendo el stick

// Sensibilidad del stick en la pantalla de selección:
//  - MENU_STEP: movimiento acumulado necesario para cambiar de opción (en la
//    versión anterior era 2 y SIN límite de ritmo: con el stick inclinado
//    cambiaba de opción prácticamente en cada frame y el cursor daba vueltas
//    sin control). Mismo orden de magnitud que el umbral de una columna en
//    partida (move_accum >= 4).
//  - Si se mantiene el stick inclinado, repite: el primer repetido tras
//    MENU_FIRST_REPEAT_MS y los siguientes cada MENU_REPEAT_MS.
//  - Soltar el stick MENU_IDLE_RELEASE_MS rearma el siguiente movimiento al
//    instante, así que pulsaciones sueltas seguidas siguen siendo ágiles.
#define MENU_ITEMS             4
#define MENU_STEP              4
#define MENU_FIRST_REPEAT_MS   450
#define MENU_REPEAT_MS         300
#define MENU_IDLE_RELEASE_MS   90
static int  menu_sel = 0;          // 0=1 JUGADOR, 1=2 JUGADORES, 2=NIVEL 1..5, 3=MUSICA ON/OFF
static int  start_level = 1;       // nivel de salida elegido (1..5)
static bool music_enabled = true;  // solo afecta a la musica DURANTE la partida
static int  pause_ticks;
static int  demo_ticks;
static bool g_done;
static bool board_static_drawn;
static uint32_t last_tick_time_ms;

// Rastro de los mensajes de texto (mismo patron que asteroids.c)
static int      prev_score_hud[2] = { -1, -1 };
static int      prev_level_hud[2] = { -1, -1 };
static int      prev_next_hud[2]  = { -1, -1 };
static bool     prev_active_hud[2] = { true, true };
static bool     over_drawn[2] = { false, false };   // cartel GAME OVER ya dibujado en el tablero de cada jugador
static char     prev_bottom_msg[40] = "";
static int      winner = WINNER_NONE;   // 0 = J1, 1 = J2, WINNER_DRAW = empate
static bool     winner_drawn = false;

//static int rnd(int n) { return n > 0 ? rand() % n : 0; }

static int centered_x(const char *text, int scale) {
    int w = (int)st7789_text_width(text, (uint8_t)scale);
    int x = (TFT_WIDTH - w) / 2;
    return (x < 0) ? 0 : x;
}

// ---------------------------------------------------------------------------
// Helpers de pieza
// ---------------------------------------------------------------------------
static bool piece_cell(int piece, int rot, int row, int col) {
    if (row < 0 || row > 3 || col < 0 || col > 3) return false;
    return (PIECE_DATA[piece][rot][row] >> (3 - col)) & 1;
}

static bool piece_fits(const PlayerState *p, int piece, int rot, int px, int py) {
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            if (!piece_cell(piece, rot, r, c)) continue;
            int br = py + r, bc = px + c;
            if (bc < 0 || bc >= BOARD_COLS) return false;
            if (br >= BOARD_ROWS) return false;
            if (br < 0) continue;
            if (p->board[br][bc]) return false;
        }
    }
    return true;
}

static int random_piece(void) { return rand() % NUM_PIECES; }

static void spawn_piece(PlayerState *p) {
    p->piece      = p->next_piece;
    p->next_piece = random_piece();
    p->rotation   = 0;
    p->px         = 3;
    p->py         = 0;    // fila 0 = primera fila oculta
    p->fall_accum_ms = 0;
    p->lock_accum_ms = 0;
    p->locking       = false;
    p->fast_drop     = false;
}

static int score_for_lines(int lines, int level) {
    static const int base[] = { 0, 100, 300, 500, 800 };
    if (lines > 4) lines = 4;
    return base[lines] * (level + 1);
}

static void update_level(PlayerState *p) {
    int gained = p->lines / 10;
    p->level = START_LEVEL_IDX[p->start_sel - 1] + gained;
    if (p->level > 19) p->level = 19;
    p->shown_level = p->start_sel + gained;
}

// Fija la pieza activa en el tablero (sin quitar líneas).
static void lock_piece_cells(PlayerState *p) {
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            if (!piece_cell(p->piece, p->rotation, r, c)) continue;
            int br = p->py + r, bc = p->px + c;
            if (br < 0 || br >= BOARD_ROWS) continue;
            p->board[br][bc] = (int8_t)(p->piece + 1);
        }
}

// Máscara de filas completas (bit r = fila r del tablero).
static uint32_t full_rows_mask(const PlayerState *p) {
    uint32_t mask = 0;
    for (int r = 0; r < BOARD_ROWS; r++) {
        bool full = true;
        for (int c = 0; c < BOARD_COLS; c++) if (!p->board[r][c]) { full = false; break; }
        if (full) mask |= (1u << r);
    }
    return mask;
}

// Quita del tablero todas las filas completas. Devuelve cuántas.
static int clear_full_lines(PlayerState *p) {
    int lines = 0;
    for (int r = BOARD_ROWS - 1; r >= 0; r--) {
        bool full = true;
        for (int c = 0; c < BOARD_COLS; c++) if (!p->board[r][c]) { full = false; break; }
        if (full) {
            lines++;
            for (int rr = r; rr > 0; rr--)
                memcpy(p->board[rr], p->board[rr-1], BOARD_COLS);
            memset(p->board[0], 0, BOARD_COLS);
            r++;
        }
    }
    return lines;
}

// ¿Ocupa la pieza que está cayendo esta celda del tablero?
static bool active_piece_at(const PlayerState *p, int row, int col) {
    if (p->clearing_ms > 0) return false;
    return piece_cell(p->piece, p->rotation, row - p->py, col - p->px);
}

/*
 * Pone UN ladrillo al azar en un hueco de una fila donde el jugador ya tenga
 * algo colocado (con el tablero vacío, en la fila de abajo). Reglas:
 *  - nunca completa una fila (sería regalarle una línea);
 *  - nunca cae encima de la pieza que está moviendo;
 *  - se prefieren huecos sin nada encima, para que no le tape agujeros.
 */
static void add_garbage_brick(PlayerState *p) {
    int open[BOARD_ROWS * BOARD_COLS], buried[BOARD_ROWS * BOARD_COLS];
    int n_open = 0, n_buried = 0;
    bool covered[BOARD_COLS] = { false };   // hay algún bloque más arriba en la columna
    bool empty_board = true;

    for (int r = 0; r < BOARD_ROWS; r++)
        for (int c = 0; c < BOARD_COLS; c++)
            if (p->board[r][c]) empty_board = false;

    for (int r = HIDDEN_ROWS; r < BOARD_ROWS; r++) {
        int used = 0;
        for (int c = 0; c < BOARD_COLS; c++) if (p->board[r][c]) used++;

        bool eligible = empty_board ? (r == BOARD_ROWS - 1)
                                    : (used > 0 && used < BOARD_COLS - 1);
        if (eligible) {
            for (int c = 0; c < BOARD_COLS; c++) {
                if (p->board[r][c] || active_piece_at(p, r, c)) continue;
                if (covered[c]) buried[n_buried++] = r * BOARD_COLS + c;
                else            open[n_open++]     = r * BOARD_COLS + c;
            }
        }
        for (int c = 0; c < BOARD_COLS; c++) if (p->board[r][c]) covered[c] = true;
    }

    int cell;
    if (n_open)        cell = open[rand() % n_open];
    else if (n_buried) cell = buried[rand() % n_buried];
    else return;
    p->board[cell / BOARD_COLS][cell % BOARD_COLS] = GARBAGE_CELL;
}

// En 2 jugadores, ataca al rival de "attacker" según las líneas que ha hecho.
static void send_garbage(const PlayerState *attacker, int lines) {
    if (num_players != 2) return;
    PlayerState *rival = &pl[attacker == &pl[0] ? 1 : 0];
    if (!rival->active) return;
    if (lines > 4) lines = 4;
    for (int i = 0; i < GARBAGE_PER_LINES[lines]; i++) add_garbage_brick(rival);
}

// Saca la siguiente pieza; si no cabe, este jugador ha perdido.
static void spawn_or_die(PlayerState *p) {
    spawn_piece(p);
    if (!piece_fits(p, p->piece, p->rotation, p->px, p->py)) {
        p->active = false;
    }
}

static void lock_and_spawn(PlayerState *p) {
    lock_piece_cells(p);
    uint32_t mask = full_rows_mask(p);
    if (mask) {
        int lines = __builtin_popcount(mask);
        p->lines += lines;
        p->score += (uint32_t)score_for_lines(lines, p->shown_level - 1);   // multiplicador = nivel mostrado
        update_level(p);
        // Efecto: 4 líneas ("tetris") = powerup; 1-3 líneas = coin.
        if (lines >= 4) sound_effect_powerup();
        else            sound_effect_coin();
        send_garbage(p, lines);
        // Pausa: las filas se quitan y sale la siguiente pieza al acabar
        // (finish_line_clear, llamado desde player_gravity_tick).
        p->clearing_ms = LINE_CLEAR_MS;
        p->clear_mask  = mask;
        p->locking     = false;
        p->fast_drop   = false;
        p->fall_accum_ms = p->lock_accum_ms = 0;
        return;
    }
    sound_effect_jump();
    spawn_or_die(p);
}

static void finish_line_clear(PlayerState *p) {
    clear_full_lines(p);
    p->clearing_ms = 0;
    p->clear_mask  = 0;
    spawn_or_die(p);
}

static bool try_move(PlayerState *p, int dx) {
    if (!piece_fits(p, p->piece, p->rotation, p->px + dx, p->py)) return false;
    p->px += dx;
    sound_effect_bounce();
    return true;
}

// dir = +1 sentido de las agujas del reloj (botón A), +3 (= -1) al revés (botón B).
static void try_rotate(PlayerState *p, int dir) {
    int nr = (p->rotation + dir) & 3;
    for (int k = 0; k < NUM_KICKS; k++) {
        if (piece_fits(p, p->piece, nr, p->px + KICK_X[k], p->py + KICK_Y[k])) {
            p->rotation = nr;
            p->px += KICK_X[k];
            p->py += KICK_Y[k];
            sound_effect_bounce();
            return;
        }
    }
}

static void hard_drop(PlayerState *p) {
    while (piece_fits(p, p->piece, p->rotation, p->px, p->py + 1)) p->py++;
    sound_effect_shoot();
    lock_and_spawn(p);
}

// ---------------------------------------------------------------------------
// IA de demo -- misma heuristica que el original (minimiza altura
// maxima + huecos probando cada columna/rotacion), adaptada a
// piece_fits() de este archivo.
// ---------------------------------------------------------------------------
static void ai_tick(PlayerState *p, int idx) {
    if (!p->active || p->clearing_ms > 0) return;
    demo_ai_timer[idx]++;
    if (demo_ai_timer[idx] < 6) return;
    demo_ai_timer[idx] = 0;

    int best_rot = p->rotation, best_col = p->px, best_score = 32767;
    for (int rot = 0; rot < 4; rot++) {
        for (int col = -1; col < BOARD_COLS; col++) {
            if (!piece_fits(p, p->piece, rot, col, p->py)) continue;
            int drop_row = p->py;
            while (piece_fits(p, p->piece, rot, col, drop_row + 1)) drop_row++;
            int8_t tmp[BOARD_ROWS][BOARD_COLS];
            memcpy(tmp, p->board, sizeof(tmp));
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++) {
                    if (!piece_cell(p->piece, rot, r, c)) continue;
                    int br = drop_row + r, bc = col + c;
                    if (br >= 0 && br < BOARD_ROWS && bc >= 0 && bc < BOARD_COLS) tmp[br][bc] = 1;
                }
            int max_h = 0, holes = 0;
            for (int c = 0; c < BOARD_COLS; c++) {
                int top = BOARD_ROWS;
                for (int r = 0; r < BOARD_ROWS; r++) if (tmp[r][c]) { top = r; break; }
                int h = BOARD_ROWS - top;
                if (h > max_h) max_h = h;
                for (int r = top + 1; r < BOARD_ROWS; r++) if (!tmp[r][c]) holes++;
            }
            int sc = max_h * 4 + holes * 8;
            if (sc < best_score) { best_score = sc; best_rot = rot; best_col = col; }
        }
    }
    if (p->px < best_col)      { if (piece_fits(p, p->piece, p->rotation, p->px + 1, p->py)) p->px++; }
    else if (p->px > best_col) { if (piece_fits(p, p->piece, p->rotation, p->px - 1, p->py)) p->px--; }
    if (p->rotation != best_rot) {
        int nr = (p->rotation + 1) & 3;
        if (piece_fits(p, p->piece, nr, p->px, p->py)) p->rotation = nr;
    }
    if (p->px == best_col && p->rotation == best_rot) p->fast_drop = true;
}

// ---------------------------------------------------------------------------
// Entrada humana
// ---------------------------------------------------------------------------
static void handle_player_input(PlayerState *p, int idx, int elapsed_ms) {
    if (!p->active) return;

    int btn_a  = idx == 0 ? BTN_IDX_J1_A    : BTN_IDX_J2_A;
    int btn_b  = idx == 0 ? BTN_IDX_J1_B    : BTN_IDX_J2_B;
    int enc_sw = idx == 0 ? BTN_IDX_J1_SW : BTN_IDX_J2_SW;

    // En la pausa de línea completada se descarta la entrada (se lee igualmente
    // para que no se acumule y se aplique de golpe al acabar la pausa).
    if (p->clearing_ms > 0) {
        (void)controls_get_raw_delta_x(idx);
        (void)controls_get_raw_delta(idx);
        (void)controls_button_pressed(btn_a);
        (void)controls_button_pressed(btn_b);
        (void)controls_button_pressed(enc_sw);
        p->move_accum = 0;
        p->move_cooldown_ms = p->move_idle_ms = 0;
        p->move_repeating = false;
        p->down_hold_ms = 0;
        p->fast_drop  = false;
        return;
    }

    int dx = controls_get_raw_delta_x(idx);
    int dy = STICK_DOWN_SIGN * controls_get_raw_delta(idx);   // > 0 = stick hacia abajo

    // --- Caída rápida: stick hacia abajo (domina sobre el movimiento lateral) ---
    bool down = (dy >= DOWN_MIN_DELTA) && (dy >= (dx < 0 ? -dx : dx));
    if (down) {
        p->down_hold_ms = DOWN_HOLD_MS;
        dx = 0;                      // un "abajo" con algo de deriva lateral no mueve la pieza
    } else if (p->down_hold_ms > 0) {
        p->down_hold_ms -= elapsed_ms;
    }
    p->fast_drop = p->down_hold_ms > 0;

    // --- Movimiento lateral: un paso por movimiento, con repetición suave ---
    if (p->move_cooldown_ms > 0) p->move_cooldown_ms -= elapsed_ms;
    if (dx == 0) {
        p->move_idle_ms += elapsed_ms;
        if (p->move_idle_ms >= MOVE_IDLE_RELEASE_MS) {
            p->move_cooldown_ms = 0;
            p->move_repeating   = false;
            p->move_accum       = 0;
        }
    } else {
        p->move_idle_ms = 0;
        if (p->move_accum != 0 && ((dx > 0) != (p->move_accum > 0))) p->move_accum = 0;
        if (p->move_cooldown_ms <= 0) {
            p->move_accum += dx;
            int dir = 0;
            if (p->move_accum >= MOVE_STEP)       dir = +1;
            else if (p->move_accum <= -MOVE_STEP) dir = -1;
            if (dir) {
                try_move(p, dir);
                p->move_accum = 0;
                p->move_cooldown_ms = p->move_repeating ? MOVE_REPEAT_MS : MOVE_FIRST_REPEAT_MS;
                p->move_repeating = true;
            }
        }
    }

    // --- Botones: A gira en un sentido, B en el contrario ---
    if (controls_button_pressed(btn_a)) try_rotate(p, +1);
    if (controls_button_pressed(btn_b)) try_rotate(p, 3);
    if (controls_button_pressed(enc_sw)) hard_drop(p);
}

// ---------------------------------------------------------------------------
// Gravedad + retardo de bloqueo -- tiempo real (ms), no ticks, para
// que la velocidad no dependa de cuanto tarde el SPI en dibujar ese
// fotograma (mismo motivo que g_dt_scale en asteroids.c, aplicado
// aqui de forma mas simple porque no hay posiciones continuas).
// ---------------------------------------------------------------------------
static void player_gravity_tick(PlayerState *p, int elapsed_ms) {
    if (!p->active) return;

    if (p->clearing_ms > 0) {
        p->clearing_ms -= elapsed_ms;
        if (p->clearing_ms <= 0) finish_line_clear(p);
        return;
    }

    bool can_fall = piece_fits(p, p->piece, p->rotation, p->px, p->py + 1);
    if (can_fall) {
        p->locking = false;
        p->lock_accum_ms = 0;
        int interval = p->fast_drop ? SOFT_DROP_MS : LEVEL_MS[p->level];
        p->fall_accum_ms += elapsed_ms;
        if (p->fall_accum_ms >= interval) {
            p->fall_accum_ms -= interval;
            p->py++;
        }
    } else {
        p->fall_accum_ms = 0;
        p->locking = true;
        p->lock_accum_ms += elapsed_ms;
        if (p->lock_accum_ms >= LOCK_DELAY_MS) {
            lock_and_spawn(p);
        }
    }
}

// ---------------------------------------------------------------------------
// Render
// ---------------------------------------------------------------------------
// Texto centrado dentro de un rectangulo arbitrario (no necesariamente
// el centro de la pantalla) -- se usa para el aviso de J2 en 1 jugador,
// que cae dentro del area del tablero derecho, no en la columna central.
static void draw_text_centered_in(int rx, int rw, int y, const char *text, uint16_t color, int scale) {
    int w = (int)st7789_text_width(text, (uint8_t)scale);
    int x = rx + (rw - w) / 2;
    if (x < rx) x = rx;
    renderer_draw_text(x, y, text, color, COLOR_BLACK, scale);
}

// Aviso estatico "PULSA PARA JUGAR" que ocupa el area de J2 cuando la
// partida es de 1 jugador (en vez de dejar el tablero vacio).
static void draw_p2_placeholder(void) {
    int bx = board_x[1];
    int cy = BOARD_Y + BOARD_H / 2;
    draw_text_centered_in(bx, BOARD_W, cy - 26, "PULSA",  COLOR_WHITE, 2);
    draw_text_centered_in(bx, BOARD_W, cy - 4,  "PARA",   COLOR_WHITE, 2);
    draw_text_centered_in(bx, BOARD_W, cy + 18, "JUGAR",  COLOR_WHITE, 2);
}

static void draw_field_static(void) {
    renderer_clear(COLOR_BLACK);

    // Los dos tableros se dibujan siempre, jueguen o no los dos.
    for (int p = 0; p < 2; p++) {
        int bx = board_x[p];
        renderer_fill_rect(bx-1,        BOARD_Y-1,        BOARD_W+2, 1, COLOR_WHITE);
        renderer_fill_rect(bx-1,        BOARD_Y+BOARD_H,  BOARD_W+2, 1, COLOR_WHITE);
        renderer_fill_rect(bx-1,        BOARD_Y-1,        1, BOARD_H+2, COLOR_WHITE);
        renderer_fill_rect(bx+BOARD_W,  BOARD_Y-1,        1, BOARD_H+2, COLOR_WHITE);
        memset(pl[p].visual_prev, -1, sizeof(pl[p].visual_prev));
    }

    // Columna central: titulo + separadores.
    renderer_draw_text(centered_x("TETRIS", 2), TITLE_Y, "TETRIS", COLOR_CYAN, COLOR_BLACK, 2);
    renderer_fill_rect(CENTER_X + 4, HUD1_Y - 4, CENTER_W - 8, 1, COLOR_WHITE);
    renderer_fill_rect(CENTER_X + 4, HUD1_Y + HUD_BLOCK_H + 2, CENTER_W - 8, 1, COLOR_WHITE);

    // Etiquetas fijas de cada jugador (no cambian durante la partida).
    renderer_draw_text(centered_x("J1", 2), HUD1_Y + HUD_TAG_OFF, "J1", COLOR_P0, COLOR_BLACK, 2);
    renderer_draw_text(centered_x("SIGUIENTE", 1), HUD1_Y + HUD_NEXTLBL_OFF, "SIGUIENTE", COLOR_WHITE, COLOR_BLACK, 1);

    if (num_players == 2) {
        renderer_draw_text(centered_x("J2", 2), HUD2_Y + HUD_TAG_OFF, "J2", COLOR_P1, COLOR_BLACK, 2);
        renderer_draw_text(centered_x("SIGUIENTE", 1), HUD2_Y + HUD_NEXTLBL_OFF, "SIGUIENTE", COLOR_WHITE, COLOR_BLACK, 1);
    } else {
        draw_p2_placeholder();
    }

    prev_score_hud[0] = prev_score_hud[1] = -1;
    prev_level_hud[0] = prev_level_hud[1] = -1;
    prev_next_hud[0]  = prev_next_hud[1]  = -1;
    prev_active_hud[0] = prev_active_hud[1] = true;
    over_drawn[0] = over_drawn[1] = false;
    winner_drawn = false;
    prev_bottom_msg[0] = '\0';
    board_static_drawn = true;
    renderer_flush();
}

// Imagen "ideal" del tablero visible: celdas fijas + pieza activa, y durante
// la pausa de línea completada las filas completas parpadeando en blanco.
static void build_visual(const PlayerState *p, int8_t visual[VISIBLE_ROWS][BOARD_COLS]) {
    for (int r = 0; r < VISIBLE_ROWS; r++)
        for (int c = 0; c < BOARD_COLS; c++)
            visual[r][c] = p->board[r + HIDDEN_ROWS][c];

    if (p->clearing_ms > 0) {
        int elapsed = LINE_CLEAR_MS - p->clearing_ms;
        bool flash = ((elapsed / LINE_FLASH_MS) % 2) == 0;
        if (flash) {
            for (int r = 0; r < VISIBLE_ROWS; r++) {
                if (!(p->clear_mask & (1u << (r + HIDDEN_ROWS)))) continue;
                for (int c = 0; c < BOARD_COLS; c++) visual[r][c] = FLASH_CELL;
            }
        }
        return;   // la pieza ya está fijada: no se dibuja otra vez encima
    }

    if (p->active) {
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++) {
                if (!piece_cell(p->piece, p->rotation, r, c)) continue;
                int br = p->py + r - HIDDEN_ROWS, bc = p->px + c;
                if (br < 0 || br >= VISIBLE_ROWS || bc < 0 || bc >= BOARD_COLS) continue;
                visual[br][bc] = (int8_t)(p->piece + 1);
            }
    }
}

// Celda en la fase blanca del parpadeo de línea completada.
static void draw_flash_block(int x, int y, int size) {
    renderer_fill_rect(x, y, size - 1, size - 1, COLOR_WHITE);
    renderer_fill_rect(x + size - 1, y, 1, size, COLOR_BLACK);
    renderer_fill_rect(x, y + size - 1, size - 1, 1, COLOR_BLACK);
}

// Ladrillo enviado por el rival: dos hiladas con juntas.
static void draw_brick_block(int x, int y, int size) {
    int s = size - 1;
    renderer_fill_rect(x, y, s, s, BRICK_COLOR);
    renderer_fill_rect(x, y + s / 2, s, 1, BRICK_MORTAR);                       // junta horizontal
    renderer_fill_rect(x + s / 2, y, 1, s / 2, BRICK_MORTAR);                   // junta de arriba
    renderer_fill_rect(x + s / 4, y + s / 2 + 1, 1, s - s / 2 - 1, BRICK_MORTAR); // junta de abajo
    renderer_fill_rect(x + s, y, 1, size, COLOR_BLACK);
    renderer_fill_rect(x, y + s, s, 1, COLOR_BLACK);
}

// Redibuja solo las celdas del tablero (fijas + pieza activa) que han
// cambiado desde el ultimo fotograma -- evita tener que rastrear a
// mano la posicion anterior de la pieza.
static void draw_board_if_changed(PlayerState *p, int idx) {
    int bx = board_x[idx];
    int8_t visual[VISIBLE_ROWS][BOARD_COLS];
    build_visual(p, visual);

    bool changed = false;
    for (int r = 0; r < VISIBLE_ROWS; r++) {
        for (int c = 0; c < BOARD_COLS; c++) {
            if (visual[r][c] == p->visual_prev[r][c]) continue;
            int sx = bx + c * CELL_SIZE, sy = BOARD_Y + r * CELL_SIZE;
            if (visual[r][c] == FLASH_CELL) draw_flash_block(sx, sy, CELL_SIZE);
            else if (visual[r][c] == GARBAGE_CELL) draw_brick_block(sx, sy, CELL_SIZE);
            else if (visual[r][c])          draw_block(sx, sy, CELL_SIZE, visual[r][c] - 1);
            else                            renderer_fill_rect(sx, sy, CELL_SIZE, CELL_SIZE, COLOR_BLACK);
            p->visual_prev[r][c] = visual[r][c];
            changed = true;
        }
    }
    if (changed) renderer_flush();
}

static void draw_next_preview(int piece, int box_x, int box_y) {
    // El recuadro ya se ha borrado a negro: solo se pintan las celdas de la pieza.
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            if (piece_cell(piece, 0, r, c))
                draw_block(box_x + NEXT_BOX_PAD + c*NEXT_SUBCELL,
                           box_y + NEXT_BOX_PAD + r*NEXT_SUBCELL,
                           NEXT_SUBCELL, piece);
}

// HUD de un jugador, dibujado en la columna central (no en su tablero):
// puntuacion, nivel y recuadro con la siguiente pieza.
static void draw_hud_if_changed(int idx) {
    PlayerState *p = &pl[idx];
    int hy = (idx == 0) ? HUD1_Y : HUD2_Y;
    uint16_t color = idx == 0 ? COLOR_P0 : COLOR_P1;
    char buf[16];
    bool changed = false;

    if (p->active != prev_active_hud[idx] || prev_next_hud[idx] != p->next_piece) {
        int box_x = CENTER_CX - HUD_NEXT_BOX/2;
        int box_y = hy + HUD_BOX_OFF;
        renderer_fill_rect(box_x-1, box_y-1,            HUD_NEXT_BOX+2, 1, COLOR_WHITE);
        renderer_fill_rect(box_x-1, box_y+HUD_NEXT_BOX,  HUD_NEXT_BOX+2, 1, COLOR_WHITE);
        renderer_fill_rect(box_x-1, box_y-1,             1, HUD_NEXT_BOX+2, COLOR_WHITE);
        renderer_fill_rect(box_x+HUD_NEXT_BOX, box_y-1,  1, HUD_NEXT_BOX+2, COLOR_WHITE);
        renderer_fill_rect(box_x, box_y, HUD_NEXT_BOX, HUD_NEXT_BOX, COLOR_BLACK);
        if (p->active) draw_next_preview(p->next_piece, box_x, box_y);
        prev_next_hud[idx] = p->next_piece;
        changed = true;
    }
    if ((int)p->score != prev_score_hud[idx] || p->active != prev_active_hud[idx]) {
        renderer_fill_rect(HUD_CLEAR_X, hy + HUD_SCORE_OFF, HUD_CLEAR_W, HUD_SCORE_H, COLOR_BLACK);
        snprintf(buf, sizeof(buf), "%u", (unsigned int)p->score);
        renderer_draw_text(centered_x(buf, 2), hy + HUD_SCORE_OFF, buf, color, COLOR_BLACK, 2);
        prev_score_hud[idx] = (int)p->score;
        changed = true;
    }
    if (p->shown_level != prev_level_hud[idx] || p->active != prev_active_hud[idx]) {
        renderer_fill_rect(HUD_CLEAR_X, hy + HUD_LEVEL_OFF, HUD_CLEAR_W, HUD_LEVEL_H, COLOR_BLACK);
        if (p->active) snprintf(buf, sizeof(buf), "NIV %d", p->shown_level);
        else            snprintf(buf, sizeof(buf), "FIN");
        renderer_draw_text(centered_x(buf, 1), hy + HUD_LEVEL_OFF, buf, COLOR_WHITE, COLOR_BLACK, 1);
        prev_level_hud[idx] = p->shown_level;
        changed = true;
    }
    prev_active_hud[idx] = p->active;
    if (changed) renderer_flush();
}

// Cartel "GAME OVER" dentro del tablero de UN jugador. Se dibuja una sola vez
// cuando ese jugador pierde y se queda mientras el otro sigue jugando.
static void draw_game_over_box(int idx) {
    const int box_w = BOARD_W - 20, box_h = 50;
    int bx = board_x[idx];
    int x = bx + (BOARD_W - box_w) / 2;
    int y = BOARD_Y + BOARD_H / 2 - box_h / 2;
    renderer_fill_rect(x,     y,     box_w,     box_h,     COLOR_YELLOW);
    renderer_fill_rect(x + 1, y + 1, box_w - 2, box_h - 2, COLOR_BLACK);
    draw_text_centered_in(bx, BOARD_W, y + 8,  "GAME", COLOR_YELLOW, 2);
    draw_text_centered_in(bx, BOARD_W, y + 27, "OVER", COLOR_YELLOW, 2);
}

// Cartel del ganador (2 jugadores), centrado sobre toda la pantalla.
static void draw_winner_box(void) {
    const int box_w = 200, box_h = 46;
    int x = (SCREEN_W - box_w) / 2;
    int y = (SCREEN_H - box_h) / 2;
    uint16_t color = (winner == 0) ? COLOR_P0 : (winner == 1) ? COLOR_P1 : COLOR_WHITE;
    char msg[32];

    if (winner == WINNER_DRAW) snprintf(msg, sizeof(msg), "EMPATE!");
    else                       snprintf(msg, sizeof(msg), "PLAYER %d WINS!", winner + 1);

    renderer_fill_rect(x,     y,     box_w,     box_h,     color);
    renderer_fill_rect(x + 2, y + 2, box_w - 4, box_h - 4, COLOR_BLACK);
    renderer_draw_text(centered_x(msg, 2), y + 16, msg, color, COLOR_BLACK, 2);
}

static void update_bottom_message(const char *target, int scale) {
    if (strcmp(target, prev_bottom_msg) == 0) return;
    renderer_fill_rect(0, BOTTOM_MSG_Y - 2, TFT_WIDTH, 16, COLOR_BLACK);
    if (target[0]) {
        renderer_draw_text(centered_x(target, scale), BOTTOM_MSG_Y, target, COLOR_WHITE, COLOR_BLACK, scale);
    }
    strncpy(prev_bottom_msg, target, sizeof(prev_bottom_msg) - 1);
    prev_bottom_msg[sizeof(prev_bottom_msg) - 1] = '\0';
    renderer_flush();
}

static void draw_playing_frame(void) {
    if (!board_static_drawn) draw_field_static();

    for (int p = 0; p < num_players; p++) {
        draw_board_if_changed(&pl[p], p);
        draw_hud_if_changed(p);
        // El cartel va DESPUÉS de pintar el tablero, así no lo pisa el borrado de la pieza.
        if (num_players == 1 && !pl[p].active && !over_drawn[p]) {
            draw_game_over_box(p);
            over_drawn[p] = true;
            renderer_flush();
        }
    }

    if (winner != WINNER_NONE && !winner_drawn) {
        draw_winner_box();
        winner_drawn = true;
        renderer_flush();
    }

    bool bon = (blink / 15) % 2 == 0;
    const char *bottom = "";
    if (state == TT_GAME_OVER && bon) bottom = "PULSA PARA CONTINUAR";
    else if (demo && bon)             bottom = "DEMO - PULSA PARA JUGAR";
    update_bottom_message(bottom, 1);
}

// Fila decorativa de mini-bloques bajo el titulo, uno por cada
// tetrimino (mismos colores que PIECE_COLORS) -- puramente visual.
static void draw_menu_deco(int y) {
    const int block = 12;
    const int gap   = 4;
    int total_w = NUM_PIECES * block + (NUM_PIECES - 1) * gap;
    int x = (SCREEN_W - total_w) / 2;
    for (int i = 0; i < NUM_PIECES; i++) {
        draw_block(x + i * (block + gap), y, block, i);
    }
}

// Una linea del menu de seleccion: resaltada con flechas ">  <" y en
// amarillo si es la opcion actualmente elegida por el cursor.
static void draw_menu_item(const char *text, int y, bool selected) {
    char buf[32];
    if (selected) snprintf(buf, sizeof(buf), "> %s <", text);
    else          snprintf(buf, sizeof(buf), "  %s  ", text);
    uint16_t color = selected ? COLOR_YELLOW : COLOR_WHITE;
    renderer_draw_text(centered_x(buf, 2), y, buf, color, COLOR_BLACK, 2);
}

static void draw_select_screen(void) {
    renderer_clear(COLOR_BLACK);

    renderer_draw_text(centered_x("TETRIS", 3), PLAY_Y + 8, "TETRIS", COLOR_CYAN, COLOR_BLACK, 3);
    draw_menu_deco(PLAY_Y + 38);

    char level_label[24];
    snprintf(level_label, sizeof(level_label), "NIVEL: %d", start_level);
    char music_label[24];
    snprintf(music_label, sizeof(music_label), "MUSICA: %s", music_enabled ? "ON" : "OFF");

    draw_menu_item("1 JUGADOR",    PLAY_Y + 62,  menu_sel == 0);
    draw_menu_item("2 JUGADORES",  PLAY_Y + 86,  menu_sel == 1);
    draw_menu_item(level_label,    PLAY_Y + 110, menu_sel == 2);
    draw_menu_item(music_label,    PLAY_Y + 134, menu_sel == 3);

    static const char *help[] = {
        "STICK ARRIBA/ABAJO ELIGE - PULSA CONFIRMA",
        "JUEGO: STICK IZQ/DER MUEVE, ABAJO BAJA RAPIDO",
        "A GIRA   B GIRA AL REVES   CLIC STICK=CAIDA",
    };
    for (int i = 0; i < 3; i++)
        renderer_draw_text(centered_x(help[i], 1), PLAY_Y + 164 + i * 12, help[i], COLOR_WHITE, COLOR_BLACK, 1);

    prev_bottom_msg[0] = '\0';
    renderer_flush();
}

static void draw_scores_screen(void) {
    renderer_clear(COLOR_BLACK);
    highscores_draw(TT_GAME_ID, "TETRIS", 20);
    renderer_flush();
}

// ---------------------------------------------------------------------------
// Arranque de partida
// ---------------------------------------------------------------------------
static void player_reset(PlayerState *p) {
    memset(p->board, 0, sizeof(p->board));
    memset(p->visual_prev, -1, sizeof(p->visual_prev));
    p->score = 0;
    p->lines = 0;
    p->start_sel = demo ? 1 : start_level;
    p->level = START_LEVEL_IDX[p->start_sel - 1];
    p->shown_level = p->start_sel;
    p->active = true;
    p->fast_drop = false;
    p->locking = false;
    p->fall_accum_ms = p->lock_accum_ms = 0;
    p->move_accum = 0;
    p->move_cooldown_ms = p->move_idle_ms = 0;
    p->move_repeating = false;
    p->down_hold_ms = 0;
    p->clearing_ms = 0;
    p->clear_mask  = 0;
    p->next_piece = random_piece();
    spawn_piece(p);
    over_drawn[p - pl] = false;   // por si J2 se une a mitad de partida: sin cartel heredado
}

static void start_game(void) {
    // Los dos huecos de tablero (J1 izquierda, J2 derecha) son fijos ahora:
    // ambos se ven siempre, se juegue con 1 o 2 jugadores.
    board_x[0] = BOARD_MARGIN;
    board_x[1] = SCREEN_W - BOARD_MARGIN - BOARD_W;
    for (int p = 0; p < 2; p++) {
        if (p < num_players) player_reset(&pl[p]);
        else                 pl[p].active = false;
        demo_ai_timer[p] = 0;
    }
    board_static_drawn = false;
    winner = WINNER_NONE;
    blink = 0;
}

// Union de J2 a mitad de partida: si la partida era de 1 jugador y se
// pulsa el click del stick de J2 (mismo boton que su hard drop),
// J2 se suma sin reiniciar nada de J1 -- su marcador/tablero/nivel
// siguen intactos, solo se activa el segundo jugador y arranca su
// propio tablero desde cero, como si hubiera empezado con el.
static void activate_player2_midgame(void) {
    num_players = 2;
    player_reset(&pl[1]);
    demo_ai_timer[1] = 0;

    // draw_field_static() no dibujo las etiquetas de J2 porque cuando
    // se llamo la partida era de 1 jugador (solo puso el aviso
    // "PULSA PARA JUGAR" en su tablero) -- las anadimos ahora. El
    // propio tablero de J2 (que borra ese aviso) y su HUD (caja de
    // siguiente pieza, puntuacion, nivel) se pintan solos en la
    // siguiente llamada a draw_playing_frame(), que ya recorre hasta
    // num_players-1 y detecta todo como "cambiado" por ser la primera
    // vez que se dibuja ese indice.
    renderer_draw_text(centered_x("J2", 2), HUD2_Y + HUD_TAG_OFF, "J2", COLOR_P1, COLOR_BLACK, 2);
    renderer_draw_text(centered_x("SIGUIENTE", 1), HUD2_Y + HUD_NEXTLBL_OFF, "SIGUIENTE", COLOR_WHITE, COLOR_BLACK, 1);
    renderer_flush();

    sound_effect_select();
}

// Deja el cartel del ganador a la vista antes de seguir. Las pulsaciones de
// este rato se descartan para que no escriban las iniciales sin querer.
static void hold_winner_screen(void) {
    uint32_t start = now_ms();
    while (now_ms() - start < WIN_MSG_MS) {
        controls_update();
        (void)controls_menu_select();
        sound_update();
        vTaskDelay(1);
    }
}

// ---------------------------------------------------------------------------
// Tick principal
// ---------------------------------------------------------------------------
static void tt_tick(void) {
    blink++;

    if (demo) {
        bool any = controls_menu_select() || controls_get_raw_delta_x(0) != 0 || controls_get_raw_delta(0) != 0;
        if (any || ++demo_ticks >= TICKS_S * 40) {
            g_done = true;
            return;
        }
    }

    uint32_t now = now_ms();
    int elapsed_ms = (int)(now - last_tick_time_ms);
    last_tick_time_ms = now;
    if (elapsed_ms < 1)  elapsed_ms = 1;
    if (elapsed_ms > 50) elapsed_ms = 50; // limita saltos tras una pausa larga (highscores_enter())

    switch (state) {

    case TT_SELECT: {
        // Eje Y: positivo = hacia abajo = siguiente opción de la lista.
        int d = controls_get_raw_delta(0);
        if (menu_cooldown_ms > 0) menu_cooldown_ms -= elapsed_ms;

        if (d == 0) {
            // Stick en reposo: tras MENU_IDLE_RELEASE_MS se rearma el movimiento.
            menu_idle_ms += elapsed_ms;
            if (menu_idle_ms >= MENU_IDLE_RELEASE_MS) {
                menu_cooldown_ms = 0;
                menu_repeating   = false;
                menu_enc_acc     = 0;
            }
        } else {
            menu_idle_ms = 0;
            // Cambio de sentido: se descarta lo acumulado en el otro.
            if (menu_enc_acc != 0 && ((d > 0) != (menu_enc_acc > 0))) menu_enc_acc = 0;
            // Durante la espera entre cambios no se acumula nada.
            if (menu_cooldown_ms <= 0) {
                menu_enc_acc += d;
                int dir = 0;
                if (menu_enc_acc >= MENU_STEP)       dir = +1;
                else if (menu_enc_acc <= -MENU_STEP) dir = -1;
                if (dir) {
                    menu_sel = (menu_sel + (dir > 0 ? 1 : MENU_ITEMS - 1)) % MENU_ITEMS;
                    menu_enc_acc = 0;
                    menu_cooldown_ms = menu_repeating ? MENU_REPEAT_MS : MENU_FIRST_REPEAT_MS;
                    menu_repeating = true;
                    sound_effect_move();
                    draw_select_screen();
                }
            }
        }
        if (controls_menu_select()) {
            if (menu_sel == 2) {
                // No inicia partida: pasa al siguiente nivel de salida (1..5, vuelve a 1).
                start_level = start_level % START_LEVELS + 1;
                sound_effect_select();
                draw_select_screen();
            } else if (menu_sel == 3) {
                // No inicia partida: solo alterna la musica in-game y redibuja.
                music_enabled = !music_enabled;
                sound_effect_select();
                draw_select_screen();
            } else {
                num_players = (menu_sel == 0) ? 1 : 2;
                sound_stop_menu_music();
                start_game();
                state = TT_PLAYING;
                if (music_enabled) sound_start_tetris_music();
            }
        }
        break;
    }

    case TT_PLAYING: {
        if (demo) {
            for (int p = 0; p < num_players; p++) ai_tick(&pl[p], p);
        } else {
            // El mismo click que une a J2 es su botón de caída instantánea. Si
            // controls_button_pressed() mantiene el flanco durante todo el
            // tick (no lo consume al leerlo), handle_player_input() lo volvía
            // a ver y hacía un hard_drop inmediato: J2 aparecía con una pieza
            // ya colocada en el fondo. Se salta la entrada de J2 en este tick.
            bool p2_joined_now = false;
            if (num_players == 1 && controls_button_pressed(BTN_IDX_J2_SW)) {
                activate_player2_midgame();
                p2_joined_now = true;
            }
            for (int p = 0; p < num_players; p++) {
                if (p == 1 && p2_joined_now) continue;
                handle_player_input(&pl[p], p, elapsed_ms);
            }
        }
        for (int p = 0; p < num_players; p++) player_gravity_tick(&pl[p], elapsed_ms);

        int alive = 0;
        for (int p = 0; p < num_players; p++) if (pl[p].active) alive++;

        // 1 jugador: acaba cuando pierde. 2 jugadores: acaba al perder cualquiera.
        if (alive < num_players) {
            sound_stop_tetris_music();
            if (num_players == 2) {
                winner = pl[0].active ? 0 : pl[1].active ? 1 : WINNER_DRAW;
                sound_effect_victory();
            } else {
                sound_effect_game_over();
            }
            draw_playing_frame();          // deja los carteles visibles
            if (winner != WINNER_NONE) hold_winner_screen();
            bool entered = false;
            for (int p = 0; p < num_players; p++) {
                if (!demo && highscores_is_top(TT_GAME_ID, pl[p].score)) {
                    highscores_enter(TT_GAME_ID, pl[p].score); // bloqueante
                    entered = true;
                }
            }
            // La pantalla de récords machaca el campo: se redibuja todo
            // (tableros, HUD y carteles) antes de pasar a GAME_OVER.
            if (entered) board_static_drawn = false;
            pause_ticks = 0;
            state = TT_GAME_OVER;
        }

        draw_playing_frame();
        break;
    }

    case TT_GAME_OVER:
        draw_playing_frame();   // mantiene el parpadeo del mensaje inferior
        if (++pause_ticks > TICKS_S) {
            if (controls_menu_select() || pause_ticks > TICKS_S*8) {
                pause_ticks = 0;
                state = TT_SCORES;
                draw_scores_screen();
            }
        }
        break;

    case TT_SCORES:
        if (++pause_ticks > TICKS_S*8) g_done = true;
        if (controls_menu_select()) g_done = true;
        break;
    }
}

// ---------------------------------------------------------------------------
// API publica
// ---------------------------------------------------------------------------
void game_tetris_run(game_mode_t mode) {
    srand((unsigned)esp_timer_get_time());
    init_piece_tints();

    demo = (mode == GAME_MODE_DEMO);
    num_players = (mode == GAME_MODE_2P) ? 2 : 1;
    if (demo) num_players = 1; // igual que asteroids.c: demo siempre 1 jugador visible
    blink = 0;
    demo_ticks = 0;
    menu_enc_acc = 0;
    menu_cooldown_ms = 0; menu_idle_ms = 0; menu_repeating = false;
    g_done = false;
    last_tick_time_ms = now_ms();

    if (demo) {
        start_game();
        state = TT_PLAYING;
        sound_start_tetris_music();
    } else {
        menu_sel = (num_players == 2) ? 1 : 0;
        state = TT_SELECT;
        draw_select_screen();
        sound_start_menu_music();
    }

    // Bucle a ritmo fijo con vTaskDelayUntil() (ver nota de cabecera).
    const TickType_t period_ticks = pdMS_TO_TICKS(1000 / TARGET_FPS);
    TickType_t last_wake = xTaskGetTickCount();

    while (!g_done) {
        controls_update();
        tt_tick();
        sound_update();
        vTaskDelayUntil(&last_wake, period_ticks ? period_ticks : 1);
    }

    // Por si se sale a mitad de partida (p.ej. demo interrumpida por
    // el usuario): no dejar la música de Tetris sonando de fondo al
    // volver al menú. Si ya se había parado (game over normal), esto
    // no hace nada raro -- igual que sound_stop_pacman_intro().
    sound_stop_tetris_music();

    highscores_flush();
}