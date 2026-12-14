/**
 * night_driver.c -- port de Night Driver (Atari, 1976 / versión ArcadePi)
 * al motor de ArcadeColor (ESP32 + ST7789 320x240), siguiendo el mismo
 * patrón que scramble.c: bucle propio dentro de game_night_driver_run(),
 * controls_update()/controls_get_raw_delta()/controls_button_*, sonido
 * vía sound_effect_*(), y highscores.h con highscores_enter() bloqueante
 * (sin estado propio para pedir iniciales).
 *
 * ---------------------------------------------------------------------
 * ESCALADO 768x576 -> 320x240
 * ---------------------------------------------------------------------
 * El nightdriver.c original (ArcadePi) se diseñó para un lienzo de
 * 768x576. 320/768 == 240/576 == 5/12 exactamente, así que la relación
 * de aspecto 4:3 se conserva y toda magnitud en píxeles del original
 * se reescala por el MISMO factor 5/12 -- geometría de carretera,
 * salpicadero, límites de giro del volante y amplitud de las curvas.
 * Así se conserva el equilibrio de diseño original entre "cuánto gira
 * el volante" y "cuánto curva la carretera" (ver STEER_GAIN/STEER_LIMIT
 * más abajo). Las duraciones en ticks (rectas, curvas, cuenta atrás)
 * NO se reescalan: son de por sí independientes del tamaño de pantalla,
 * y la diferencia TICKS_S 62->60 es insignificante para el "feel".
 *
 * ---------------------------------------------------------------------
 * SUPOSICIONES (avísame si alguna no encaja con el resto del proyecto)
 * ---------------------------------------------------------------------
 * 1) Volante = eje X del stick de J1, leído con
 *    controls_get_raw_delta_x(0). (En la version Pico era el encoder 1
 *    con controls_get_raw_delta(0); en ESP32 ese indice sin _x es el
 *    eje Y, asi que dejarlo tal cual habria hecho que el volante
 *    girase inclinando el stick arriba/abajo.) BTN_IDX_J1_A =
 *    acelerador, BTN_IDX_J1_B = freno (mantenidos, con
 *    controls_button_down -- no son pulsaciones de un solo golpe).
 * 2) Click del stick de J2 (indice 5, antes BTN_ENC2_SW, libre porque
 *    este juego es de 1 jugador) = "salir al menú" en cualquier
 *    momento, igual que el SW1 dedicado del ArcadePi original.
 * 3) Sonido: no existe sound_set_music(MUSIC_NIGHTDRIVER) ni
 *    sound_set_engine_rpm() en el motor nuevo, así que no hay zumbido
 *    de motor continuo -- uso sound_effect_explosion() en choque/fin
 *    de tiempo, sound_effect_success() en bonus de etapa, y la música
 *    de menú (sound_start_menu_music/stop) solo en la pantalla de
 *    título, igual que scramble.c.
 * 4) HUD: el original tenía 4 cuadrantes con SCORE/SPEED/KM/TIME a
 *    768px de ancho. A 320px no entran cómodos los "0000/9999 KM" de
 *    barra de progreso Y el resto, así que sustituyo la columna KM por
 *    "STAGE n" + "% hasta la siguiente etapa" -- mismo dato (progreso
 *    hacia el bonus), más compacto.
 *
 * ---------------------------------------------------------------------
 * AJUSTE DE DIFICULTAD (2ª pasada, tras probarlo: "muy fácil, poco
 * arcade")
 * ---------------------------------------------------------------------
 * El primer pase escalaba TODAS las magnitudes en píxeles por el mismo
 * 5/12, incluido el margen entre el ancho de la carretera y el ancho
 * del coche -- y ese margen creció desproporcionadamente respecto a lo
 * que realmente hace falta desviarse con el volante para notarlo, así
 * que salirse de la carretera era casi imposible. Cambios:
 *   - ROAD_HW_NEAR y CAR_HALF_WIDTH ya NO se derivan del original por
 *     escala; se fijan directamente para que haga falta bastante menos
 *     desviación para chocar.
 *   - Probabilidad/amplitud de curva más altas desde el stage 1, y la
 *     curva "se asienta" más rápido (menos ticks de suavizado), para
 *     que haga falta corregir con el volante de forma más continua.
 *   - Aceleración y frenada más secas (menos ticks hasta velocidad
 *     máxima / hasta parar).
 *   - Choque más "caro": más ticks de penalización de tiempo, más
 *     partículas, y un flash rojo en el borde de la pantalla durante
 *     los primeros frames tras el impacto.
 * Sigue siendo un primer ajuste a ojo -- si en la placa real sigue sin
 * sentirse bien, lo más fácil de tocar primero es ROAD_HW_NEAR (ancho
 * de carretera) y el divisor "/5" de road_curve_vel (velocidad de
 * asentamiento de la curva).
 *
 * ---------------------------------------------------------------------
 * 3ª pasada (feedback: capó invertido, debía moverse todo junto, deriva
 * parado, carretera más corta que antes)
 * ---------------------------------------------------------------------
 *   - draw_dashboard() ya no inclina solo el borde superior del capó:
 *     capó + volante + espejos se trasladan juntos como un único bloque
 *     (variable "lean", aplicada de una vez a "dx" al principio de la
 *     función). El signo de "lean" y el de rot_step (giro del aro del
 *     volante) van ahora en el mismo sentido -- si en la placa real ves
 *     que el coche se inclina al lado contrario de como gira realmente
 *     el volante físico, es un único signo global que invertir (basta
 *     con cambiar el signo de STEER_GAIN o el de "enc" al leerlo).
 *   - update_curve_and_posts() ya no aplica steer_vel a los postes si
 *     road_speed==0: antes la carretera "derivaba" aunque estuvieras
 *     parado, porque el giro del volante se restaba a los postes
 *     igualmente. El volante sigue pudiendo girar visualmente en el
 *     salpicadero estando parado (es cosmético), pero ya no mueve nada.
 *   - DASH_H (alto reservado para el salpicadero) baja de ~49 a 26px, y
 *     BASE_Y/ROAD_RANGE pasan a derivarse de DASH_H en vez de al revés
 *     -- la carretera vuelve a dibujarse bastante más abajo (ROAD_RANGE
 *     131->154px) a costa de un salpicadero más fino.
 *
 * ---------------------------------------------------------------------
 * 4ª pasada (feedback: la carretera se veía tapada por el recuadro del
 * salpicadero, el coche debía rotar en perspectiva no solo trasladarse,
 * y más velocidad punta)
 * ---------------------------------------------------------------------
 *   - draw_road() recorta ahora el cuadrado de cada poste para que no
 *     invada la franja del salpicadero (ni la línea de horizonte por
 *     arriba): los postes más cercanos (los más grandes) asomaban un
 *     par de píxeles dentro de esa franja y draw_dashboard() los
 *     tapaba con su fondo negro al dibujarse después en el mismo frame.
 *   - draw_dashboard() separa dos efectos: "lean" (todo el bloque --
 *     volante, espejos, centro del capó -- se traslada junto) y "skew"
 *     (el morro del capó se sesga entre su borde hacia el horizonte y
 *     su borde pegado al salpicadero, dando sensación de giro/rotación
 *     en perspectiva, no solo desplazamiento).
 *   - SPEED_MAX sube de PX2FP(5) a PX2FP(8). SPEED_ACCEL/BRAKE/DRAG
 *     pasan a expresarse como SPEED_MAX/ticks en vez de constantes fijas,
 *     así que el TIEMPO hasta velocidad máxima (~1.5s) y hasta frenar
 *     (~1.1s) no cambia aunque cambie SPEED_MAX -- solo cambia lo rápido
 *     que se ve pasar la carretera.
 *
 * ---------------------------------------------------------------------
 * 5ª pasada (arrancaba en curva -- ya arreglado en init_posts; y ahora:
 * curvas más cortas y variadas, para exigir corrección continua)
 * ---------------------------------------------------------------------
 *   - next_curve_segment() ya no alterna en una secuencia fija (recta/
 *     chicane según fase par, izda/dcha según fase impar): esa secuencia
 *     era predecible en cuanto le pillabas el patrón. Ahora cada tramo
 *     se sortea de forma independiente (tipo Y signo al azar), así que
 *     puede haber dos curvas seguidas al mismo lado, una recta cortita,
 *     etc. Se eliminó curve_phase (ya no hace falta).
 *   - Los tramos duran bastante menos ticks (STRAIGHT/CURVE/CHICANE
 *     *_MIN/MAX, todos reducidos a ~1/3 de lo que eran) para que el
 *     volante haga falta de forma prácticamente continua.
 *
 * ---------------------------------------------------------------------
 * 6ª pasada: sonido de motor + derrape
 * ---------------------------------------------------------------------
 * Se añadieron a sound.h/sound.c (no existían): sound_engine_set_speed()
 * (canal 2, tono continuo que sube con road_speed -- comparte canal con
 * la sirena y la música de menú, gana quien se active el último) y
 * sound_skid_start()/stop() (canal 1, ruido continuo cuando
 * road_speed>60% de SPEED_MAX Y |steer_angle|>60% de STEER_LIMIT a la
 * vez). Se llaman una vez por tick desde ND_PLAYING, y se paran
 * (sound_engine_stop()/sound_skid_stop()) en el resto de estados y al
 * salir del juego. Si el derrape salta demasiado a menudo o casi nunca,
 * los umbrales "3/5" de ambas condiciones son lo primero a tocar.
 *
 * ---------------------------------------------------------------------
 * 7ª pasada: reset del volante al empezar/tras chocar + banner de meta
 * ---------------------------------------------------------------------
 *   - controls_get_raw_delta() acumula movimiento desde la última
 *     lectura; en título/choque/game over/marcador nadie lo leía, así
 *     que lo girado en esos momentos se aplicaba de golpe al volver a
 *     ND_PLAYING (aunque steer_angle ya se pusiera a 0 a mano). Ahora
 *     nd_tick() lo vacía cada tick mientras state != ND_PLAYING.
 *   - Banner de "META" a cuadros: finish_post es un Post más (mismo
 *     y_fp/cx_fp que posts[], actualizado igual en
 *     update_curve_and_posts(), así que seguirá la curva de la
 *     carretera) pero se dibuja como una franja de lado a lado en vez
 *     de dos marcas en los bordes, y no "envuelve" al llegar abajo --
 *     desaparece sola. Se dispara al subir de stage (mismo momento que
 *     stage_bonus_flash) y va acompañado de un rótulo "META" grande en
 *     pantalla mientras dura el flash (~3s).
 *
 * ---------------------------------------------------------------------
 * 8ª pasada: pantalla de título rediseñada
 * ---------------------------------------------------------------------
 *   - ND_TITLE ya no es solo texto: draw_title_road() dibuja una
 *     carreterita en perspectiva (horizonte + bordes convergentes +
 *     marcas de carril que se agrandan) bajo el título, con el mismo
 *     espíritu visual que draw_road() pero totalmente estática -- no
 *     toca posts[]/horizon_cx_fp, así que no hace falta haber llamado
 *     a game_init()/init_posts() para pintarla.
 *
 * ---------------------------------------------------------------------
 * 9ª pasada: perspectiva y conducción realistas (sustituye a lo dicho
 * arriba sobre carretera, curvas y volante)
 * ---------------------------------------------------------------------
 *   - Proyección por profundidad z (z=1 junto al capó): los postes se
 *     juntan en el horizonte y se aceleran al acercarse.
 *   - El coche tiene posición lateral (car_x). Al girar, lo que se mueve
 *     a los lados es la carretera cercana, mucho más que el horizonte.
 *   - Las curvas se ven venir desde lejos y empujan hacia fuera: hay que
 *     girar y mantener. Cuanto más rápido, más empujan.
 *   - El volante sigue la POSICIÓN del stick y vuelve solo al centro.
 *
 * ---------------------------------------------------------------------
 * 10ª pasada: tráfico al estilo Out Run
 * ---------------------------------------------------------------------
 *   - Coches más lentos que tú, en tres carriles; chocar cuenta como salirse.
 *     Adelantar da puntos. A partir del stage 2 algunos cambian de carril
 *     (con el intermitente puesto) mientras aún están lejos.
 *
 * ---------------------------------------------------------------------
 * PORT A ESP32
 * ---------------------------------------------------------------------
 * Nada de Pico SDK (pico/stdlib.h, sleep_ms): esp_timer.h + FreeRTOS.
 *  - Bucle: sleep_ms(1) -> vTaskDelayUntil() a 60 FPS. OJO: este juego
 *    es por TICKS (sin g_dt_scale como asteroids.c/lunar_lander.c), asi
 *    que su velocidad depende de lo que tarde cada vuelta. Si en la
 *    ESP32 el volcado SPI tarda mas de 16 ms por frame en escenas
 *    cargadas, el juego ira algo mas lento que el ritmo nominal
 *    (TICKS_S=60); no es un fallo, es el techo del hardware.
 *  - Volante: controls_get_raw_delta(0) -> controls_get_raw_delta_x(0)
 *    (ver nota 1). Si el giro se siente demasiado brusco o lento con
 *    el stick analogico, STEER_GAIN es el primer valor a tocar.
 *  - Botones: indices numericos (BTN_IDX_*), definidos mas abajo.
 *  - srand(esp_timer_get_time()) al entrar: el original no sembraba
 *    el generador, asi que las curvas eran identicas en cada arranque.
 *  - Sonido: sound_engine_*()/sound_skid_*() ya existen en el sound.h
 *    de ESP32 con las mismas firmas, no cambia nada.
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "night_driver.h"
#include "../renderer.h"
#include "../controls.h"
#include "../highscores.h"
#include "../sound.h"

// Indices de controls_button_down()/controls_button_pressed(), tal cual
// los documenta controls.h de ESP32 (0=J1_A, 1=J1_B, ..., 5=J2_SW).
// controls.h no define estos nombres.
#define BTN_IDX_J1_A  0
#define BTN_IDX_J1_B  1
#define BTN_IDX_J2_SW 5

// Ritmo objetivo del bucle principal (vTaskDelayUntil). Este juego es
// por ticks (sin g_dt_scale), asi que 60 FPS = TICKS_S nominal.
#define TARGET_FPS 60

// ---------------------------------------------------------------------------
// Pantalla / punto fijo
// ---------------------------------------------------------------------------
#define SCREEN_W 320
#define SCREEN_H 240

#define PLAY_X 4
#define PLAY_Y 3
#define PLAY_W (SCREEN_W - 2*PLAY_X)
#define PLAY_H (SCREEN_H - 2*PLAY_Y)
#define CX (PLAY_X + PLAY_W/2)
#define CY (PLAY_Y + PLAY_H/2)

#define TICKS_S 60   // referencia nominal de ticks/segundo (no rítmica, ver scramble.c)

#define FP 256
#define PX2FP(px)  ((int32_t)(px) << 8)
#define FP2PX(fp)  ((int)((fp) >> 8))

// PXQ(px): convierte un valor en píxeles del DISEÑO ORIGINAL (768x576) a
// FP Q8 ya reescalado a 320x240. Multiplica por 5 ANTES de dividir entre
// 12 (todo en dominio FP, que ya trae ×256) para no perder precisión con
// enteros pequeños -- p.ej. PXQ(2) da 213 (0.83px), no 0.
#define PXQ(px)     (PX2FP(px) * 5 / 12)
// SCALEPX(px): igual pero para una magnitud entera en píxeles (no FP),
// p.ej. anchos de carretera/salpicadero.
#define SCALEPX(px) ((px) * 5 / 12)

static int rnd(int n)              { return n > 0 ? rand() % n : 0; }
static int clampi(int v,int lo,int hi){ return v < lo ? lo : (v > hi ? hi : v); }

static const int16_t SIN32[32] = {
      0,  50,  98, 142, 181, 213, 237, 251,
    256, 251, 237, 213, 181, 142,  98,  50,
      0, -50, -98,-142,-181,-213,-237,-251,
   -256,-251,-237,-213,-181,-142, -98, -50
};
#define SINV(a) SIN32[(a)&31]
#define COSV(a) SIN32[((a)+8)&31]

// ---------------------------------------------------------------------------
// Carretera / salpicadero (ver derivación del escalado en la cabecera)
// ---------------------------------------------------------------------------
#define HORIZ_Y     (PLAY_Y + SCALEPX(130))    // 57  -- horizonte
// DASH_H fija cuánto salpicadero reservamos abajo; BASE_Y y ROAD_RANGE
// se derivan de eso (antes era al revés: BASE_Y venía de escalar el
// original y el salpicadero se quedaba con lo que sobraba -- daba una
// franja de carretera más corta de lo que gustaba).
#define DASH_H      26
#define BASE_Y      ((PLAY_Y + PLAY_H) - DASH_H)   // 211 -- borde del salpicadero
#define ROAD_RANGE  (BASE_Y - HORIZ_Y)               // 154 -- carretera visible

// ---------------------------------------------------------------------------
// Perspectiva: z = 1 es el borde del salpicadero; a mayor z, más lejos.
// Fila en pantalla = HORIZ_Y + ROAD_RANGE / z, y todo ancho se divide por z.
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// DIFICULTAD: 1 = suave, 2 = normal, 3 = duro
// ---------------------------------------------------------------------------
#define DIFICULTAD    2

#if DIFICULTAD == 1
  #define ROAD_W_START  128.0f   // semiancho de carretera en la etapa 1
  #define ROAD_W_MIN    112.0f   // semiancho mínimo al avanzar
  #define CENTRIFUGAL   0.090f   // cuánto empujan las curvas hacia fuera
  #define SPEED_Z       0.19f    // avance en z por tick a velocidad máxima
  #define TRAFFIC_GAP   11.0f     // distancia entre coches (menos = más tráfico)
#elif DIFICULTAD == 2
  #define ROAD_W_START  120.0f
  #define ROAD_W_MIN     100.0f
  #define CENTRIFUGAL   0.105f
  #define SPEED_Z       0.22f
  #define TRAFFIC_GAP   9.0f
#else
  #define ROAD_W_START   108.0f
  #define ROAD_W_MIN     88.0f
  #define CENTRIFUGAL   0.125f
  #define SPEED_Z       0.25f
  #define TRAFFIC_GAP   7.0f
#endif
#define ROAD_W_STEP     5.0f     // lo que se estrecha en cada etapa
#define NUM_POSTS     20       // postes por lado
#define POST_SPACING  0.6f     // separación en profundidad
#define Z_MAX         (1.0f + NUM_POSTS * POST_SPACING)

#define DASH_W  SCALEPX(96)                          // 40
#define DASH_X  (CX - DASH_W/2)
#define DASH_Y  BASE_Y

// Ancho del coche a efectos de colisión -- independiente de DASH_W, se ajusta
// directamente para calibrar el margen de error (ver nota en la cabecera).
#define CAR_HALF_WIDTH 33.0f                     // más alto = menos margen
#define CAR_X_LIMIT    (road_half - CAR_HALF_WIDTH)

// ---------------------------------------------------------------------------
// Velocidad
// ---------------------------------------------------------------------------
// Los divisores están expresados en ticks (tiempo), no en píxeles, para
// que sean independientes de SPEED_MAX: si subes SPEED_MAX, el tiempo
// hasta alcanzarla se mantiene igual (solo cambia lo rápido que se ve
// pasar la carretera, no el "tacto" de acelerar/frenar).
#define SPEED_MAX    PX2FP(8)        // antes PX2FP(5) -- más sensación de velocidad
#define TICKS_TO_MAX       90        // ~1.5s hasta velocidad máxima
#define TICKS_TO_STOP_BRAKE 67       // ~1.1s de máxima a parado frenando
#define TICKS_TO_STOP_DRAG 192       // ~3.2s de máxima a parado sin frenar
#define SPEED_ACCEL  (SPEED_MAX / TICKS_TO_MAX)
#define SPEED_BRAKE  (SPEED_MAX / TICKS_TO_STOP_BRAKE)
#define SPEED_DRAG   (SPEED_MAX / TICKS_TO_STOP_DRAG)

// ---------------------------------------------------------------------------
// Volante y curvas -- ESTOS son los números para ajustar el "tacto"
// ---------------------------------------------------------------------------
#define STEER_SIGN      1       // pon -1 si gira al revés que el stick
#define STEER_DEADZONE  100     // zona muerta del stick (0..1000)
#define STEER_RESPONSE  0.25f   // rapidez con la que el volante sigue al stick
#define STEER_RATE      3.4f    // desplazamiento lateral máximo (px/tick)
#define STEER_LIMIT     PXQ(220)   // solo para dibujar el volante

// Trazado por delante: curvatura muestreada cada TRACK_STEP de profundidad
#define TRACK_STEP      0.5f
#define TRACK_N         28      // cubre hasta más allá de Z_MAX
#define CURVE_EASE      4.0f    // entrada/salida progresiva de cada curva

// ---------------------------------------------------------------------------
// Tráfico
// ---------------------------------------------------------------------------
#define MAX_CARS          5
#define TRAFFIC_W         48.0f   // ancho y alto de un coche en z = 1 (píxeles)
#define TRAFFIC_H         34.0f
#define TRAFFIC_HIT       38.0f   // choque si los centros están más cerca que esto
#define TRAFFIC_HIT_Z     1.25f   // profundidad a la que alcanzas al coche
#define LANE_POS          0.58f   // carriles en -LANE_POS, 0, +LANE_POS (x semiancho)
#define LANE_CHANGE_RATE  0.007f  // velocidad del cambio de carril
#define OVERTAKE_POINTS   10

// ---------------------------------------------------------------------------
// Etapas / cuenta atrás
// ---------------------------------------------------------------------------
#define COUNTDOWN_START (60 * TICKS_S)
#define COUNTDOWN_BONUS (60 * TICKS_S)
#define KM_BASE  1875000UL   // ver derivación en la cabecera (orig. 4 500 000 * 5/12)

// ---------------------------------------------------------------------------
// Partículas de explosión
// ---------------------------------------------------------------------------
#define MAX_PARTS 24
#define PART_LIFE 40

typedef struct {
    int32_t x, y, vx, vy;
    int life, life_max;
    bool active;
} Particle;

static Particle parts[MAX_PARTS];

static void spawn_explosion(int sx, int sy, int n) {
    int spawned = 0;
    for (int i = 0; i < MAX_PARTS && spawned < n; i++) {
        if (parts[i].active) continue;
        parts[i].active  = true;
        parts[i].x = PX2FP(sx);
        parts[i].y = PX2FP(sy);
        parts[i].life = PART_LIFE + rnd(PART_LIFE/2);
        parts[i].life_max = parts[i].life;
        int a = rnd(32);
        int spd = PXQ(1)/2 + rnd(PXQ(3));
        parts[i].vx = spd * COSV(a) / FP;
        parts[i].vy = spd * SINV(a) / FP;
        spawned++;
    }
}

static void update_particles(void) {
    for (int i = 0; i < MAX_PARTS; i++) {
        if (!parts[i].active) continue;
        parts[i].x += parts[i].vx;
        parts[i].y += parts[i].vy;
        parts[i].vx = parts[i].vx * 245 / 256;
        parts[i].vy = parts[i].vy * 245 / 256;
        if (--parts[i].life <= 0) parts[i].active = false;
    }
}

static void draw_particles(void) {
    for (int i = 0; i < MAX_PARTS; i++) {
        if (!parts[i].active) continue;
        int px = FP2PX(parts[i].x);
        int py = FP2PX(parts[i].y);
        int age_pct = parts[i].life * 100 / parts[i].life_max;
        if (age_pct < 30 && (parts[i].life & 1)) continue; // parpadeo al apagarse
        if (px >= PLAY_X && px < PLAY_X+PLAY_W && py >= PLAY_Y && py < PLAY_Y+PLAY_H)
            renderer_fill_rect(px, py, 2, 2, COLOR_YELLOW);
    }
}

// ---------------------------------------------------------------------------
// Estado del juego
// ---------------------------------------------------------------------------
typedef enum {
    ND_TITLE,
    ND_PLAYING,
    ND_CRASH,
    ND_GAME_OVER,
    ND_SCORES
} nd_state_t;

static nd_state_t state;
static bool demo;
static bool g_done;
static int  blink;
static int  demo_ticks;
static int  pause_ticks;

static uint32_t player_score;
static uint32_t play_ticks;
static int32_t  road_speed;
static int32_t  top_speed;

static float   post_z[NUM_POSTS];
static float   road_half;             // semiancho actual (se estrecha por etapa)
static float   car_x;                 // posición lateral respecto al centro de la carretera
static float   steer;                 // volante, -1..1
static int32_t steer_angle;           // lo mismo en la escala que usa draw_dashboard()

static float   track[TRACK_N];        // curvatura por delante (+ = a la derecha)
static float   track_frac;            // avance dentro de la muestra actual
static float   gen_curve, gen_target; // generador de tramos
static int     gen_left;

typedef struct {
    float z;            // profundidad (1 = a tu altura)
    float lane, target; // posición lateral actual y carril al que va (-1..1)
    float speed;        // fracción de SPEED_Z a la que avanza
    uint16_t color;
    bool active;
} TrafficCar;

static TrafficCar cars[MAX_CARS];
static float traffic_wait;    // distancia que falta para el siguiente coche

// Banner de "META" a cuadros
static float finish_z;
static bool  finish_line_active;

static int      stage;
static int32_t  countdown_ticks;
static uint32_t km_acc_fp;
static uint32_t km_stage_target;
static bool     stage_bonus_flash;
static int      stage_bonus_ticks;
static int      crash_flash_ticks;   // frames de flash rojo justo tras el choque

// ---------------------------------------------------------------------------
// Utilidades de dibujo
// ---------------------------------------------------------------------------
static void line(int x0, int y0, int x1, int y1, uint16_t color) {
    int dx = x1 - x0; if (dx < 0) dx = -dx;
    int dy = y1 - y0; if (dy < 0) dy = -dy;
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        if (x0 >= PLAY_X && x0 < PLAY_X+PLAY_W && y0 >= PLAY_Y && y0 < PLAY_Y+PLAY_H)
            renderer_fill_rect(x0, y0, 1, 1, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2*err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 <  dx) { err += dx; y0 += sy; }
    }
}

static int centered_x(const char *text, int scale) {
    int w = (int)st7789_text_width(text, (uint8_t)scale);
    int x = (TFT_WIDTH - w) / 2;
    return (x < 0) ? 0 : x;
}

// ---------------------------------------------------------------------------
// Carretera: trazado, proyección y física
// ---------------------------------------------------------------------------

// Siguiente muestra de curvatura. Casi no hay rectas y muchas curvas enlazan
// en S con la anterior; con el stage son más cerradas y más cortas.
static float next_track_sample(void) {
    if (--gen_left <= 0) {
        int lv = clampi(stage - 1, 0, 7);
        float sign = rnd(2) ? 1.0f : -1.0f;
        int straight_prob = clampi(10 - lv*2, 3, 10);
        int s_prob        = clampi(30 + lv*4, 30, 55);
        int r = rnd(100);

        if (r < straight_prob) {
            gen_target = 0.0f;
            gen_left   = 8 + rnd(10);
        } else if (r < straight_prob + s_prob && gen_target != 0.0f) {
            // Curva en S: latigazo al lado contrario
            float side = gen_target > 0.0f ? -1.0f : 1.0f;
            gen_target = side * (float)(15 + lv + rnd(5));
            gen_left   = 16 + rnd(16 - lv);
        } else {
            gen_target = sign * (float)(12 + lv + rnd(8));
            gen_left   = 16 + rnd(26 - lv*2);
        }
    }
    float d = gen_target - gen_curve;
    if (d >  CURVE_EASE) d =  CURVE_EASE;
    if (d < -CURVE_EASE) d = -CURVE_EASE;
    gen_curve += d;
    return gen_curve;
}

// Recta por delante (salida y después de un choque).
static void reset_track(void) {
    memset(track, 0, sizeof(track));
    track_frac = 0.0f;
    gen_curve  = gen_target = 0.0f;
    gen_left   = 16;
    car_x      = 0.0f;
    steer      = 0.0f;
    steer_angle = 0;
    memset(cars, 0, sizeof(cars));
    traffic_wait = 12.0f;          // un respiro al salir y tras un choque
}

static void init_road(void) {
    road_half = ROAD_W_START;
    reset_track();
    for (int i = 0; i < NUM_POSTS; i++) post_z[i] = 1.0f + i * POST_SPACING;
}

// Desviación lateral del centro de la carretera a una distancia d del coche
// (integra dos veces la curvatura del trazado).
static float road_offset(float d) {
    float x = 0.0f, slope = 0.0f, len = TRACK_STEP - track_frac;
    for (int i = 0; i < TRACK_N && d > 0.0f; i++) {
        float s = d < len ? d : len;
        x     += slope * s + 0.5f * track[i] * s * s;
        slope += track[i] * s;
        d     -= s;
        len    = TRACK_STEP;
    }
    return x;
}

// Centro de la carretera en pantalla a profundidad z.
static int road_center_x(float z) {
    return CX + (int)((road_offset(z - 1.0f) - car_x) / z);
}

static int road_row(float z) { return HORIZ_Y + (int)(ROAD_RANGE / z); }

// Posición del volante (-1..1) según la posición del stick de J1.
static float read_stick(void) {
    int v = STEER_SIGN * (int)controls_debug_axis_normalized(0);   // eje X de J1
    int mag = v < 0 ? -v : v;
    if (mag <= STEER_DEADZONE) return 0.0f;
    float n = (float)(mag - STEER_DEADZONE) / (float)(1000 - STEER_DEADZONE);
    if (n > 1.0f) n = 1.0f;
    n *= 0.5f + 0.5f * n;              // más precisión cerca del centro
    return v < 0 ? -n : n;
}

static void update_traffic(float dz);

static void update_road(float target_steer) {
    float v = (float)road_speed / (float)SPEED_MAX;       // 0..1

    steer += (target_steer - steer) * STEER_RESPONSE;
    steer_angle = (int32_t)(steer * STEER_LIMIT);

    // El volante desplaza el coche y la curva lo empuja hacia fuera.
    car_x += steer * STEER_RATE * v - track[0] * CENTRIFUGAL * v * v;

    float dz = SPEED_Z * v;

    // La carretera se estrecha poco a poco al subir de etapa.
    float w = ROAD_W_START - ROAD_W_STEP * (stage - 1);
    if (w < ROAD_W_MIN) w = ROAD_W_MIN;
    if (road_half > w) road_half -= 0.05f;

    track_frac += dz;
    while (track_frac >= TRACK_STEP) {
        track_frac -= TRACK_STEP;
        memmove(track, track + 1, sizeof(track) - sizeof(track[0]));
        track[TRACK_N - 1] = next_track_sample();
    }

    for (int i = 0; i < NUM_POSTS; i++) {
        post_z[i] -= dz;
        if (post_z[i] < 1.0f) post_z[i] += NUM_POSTS * POST_SPACING;
    }

    update_traffic(dz);

    if (finish_line_active) {
        finish_z -= dz;
        if (finish_z < 1.0f) finish_line_active = false;
    }
}

static void spawn_car(void) {
    static const uint16_t colors[] = {
        COLOR_CYAN, COLOR_MAGENTA, COLOR_GREEN, COLOR_YELLOW, COLOR_RED, COLOR_BLUE
    };
    for (int i = 0; i < MAX_CARS; i++) {
        TrafficCar *c = &cars[i];
        if (c->active) continue;
        int lane = rnd(3) - 1;                               // -1, 0, 1
        c->lane = c->target = lane * LANE_POS;
        if (stage >= 2 && rnd(100) < clampi(10 + stage*8, 0, 50)) {
            int to = (lane == 0) ? (rnd(2) ? 1 : -1) : 0;    // al carril de al lado
            c->target = to * LANE_POS;
        }
        c->z      = Z_MAX;
        c->speed  = 0.50f + rnd(12) / 100.0f;
        c->color  = colors[rnd(6)];
        c->active = true;
        return;
    }
}

// dz = lo que has avanzado tú en este tick.
static void update_traffic(float dz) {
    // Los coches salen según avanzas, nunca dos juntos: siempre hay hueco.
    traffic_wait -= dz;
    if (traffic_wait <= 0.0f) {
        spawn_car();
        float gap = TRAFFIC_GAP - 0.4f * (stage - 1);
        if (gap < TRAFFIC_GAP * 0.65f) gap = TRAFFIC_GAP * 0.65f;
        traffic_wait = gap + rnd(30) / 10.0f;
    }

    for (int i = 0; i < MAX_CARS; i++) {
        TrafficCar *c = &cars[i];
        if (!c->active) continue;

        c->z -= dz - SPEED_Z * c->speed;

        // Solo cambian de carril estando lejos, para que dé tiempo a reaccionar.
        if (c->z > 4.5f) {
            float d = c->target - c->lane;
            if (d >  LANE_CHANGE_RATE) d =  LANE_CHANGE_RATE;
            if (d < -LANE_CHANGE_RATE) d = -LANE_CHANGE_RATE;
            c->lane += d;
        }

        if (c->z < 0.9f) {                 // adelantado
            c->active = false;
            if (!demo) player_score += OVERTAKE_POINTS;
        } else if (c->z > Z_MAX + 0.5f) {  // se te ha escapado
            c->active = false;
        }
    }
}

static bool check_traffic(void) {
    for (int i = 0; i < MAX_CARS; i++) {
        const TrafficCar *c = &cars[i];
        if (!c->active || c->z > TRAFFIC_HIT_Z) continue;
        float d = car_x - c->lane * road_half;
        if (d < TRAFFIC_HIT && d > -TRAFFIC_HIT) return true;
    }
    return false;
}

static bool check_offroad(void) {
    return car_x > CAR_X_LIMIT || car_x < -CAR_X_LIMIT;
}

// Rectángulo recortado a la franja de carretera.
static void road_rect(int x, int y, int w, int h, uint16_t color) {
    if (x < PLAY_X)            { w -= PLAY_X - x; x = PLAY_X; }
    if (y < HORIZ_Y + 1)       { h -= HORIZ_Y + 1 - y; y = HORIZ_Y + 1; }
    if (x + w > PLAY_X+PLAY_W) w = PLAY_X+PLAY_W - x;
    if (y + h > BASE_Y)        h = BASE_Y - y;
    if (w > 0 && h > 0) renderer_fill_rect(x, y, w, h, color);
}

// Un coche visto desde atrás, escalado por la distancia.
static void draw_traffic_car(const TrafficCar *c) {
    int w = (int)(TRAFFIC_W / c->z);  if (w < 5) w = 5;
    int h = (int)(TRAFFIC_H / c->z);  if (h < 3) h = 3;
    int cx = road_center_x(c->z) + (int)(c->lane * road_half / c->z);
    int x = cx - w/2;
    int y = road_row(c->z) - h;

    if (w < 12) {                      // muy lejos: solo una mancha de color
        road_rect(x, y, w, h, c->color);
        return;
    }
    uint16_t lights = (c->color == COLOR_RED) ? COLOR_YELLOW : COLOR_RED;

    road_rect(x,         y + h*3/4, w/5, h - h*3/4, COLOR_WHITE);    // ruedas
    road_rect(x + w-w/5, y + h*3/4, w/5, h - h*3/4, COLOR_WHITE);
    road_rect(x + w/5,   y,         w - 2*(w/5), h*2/5, c->color);   // cabina
    road_rect(x + w/4+1, y + h/10+1, w - 2*(w/4) - 2, h/4, COLOR_BLACK);  // luneta
    road_rect(x,         y + h*2/5, w, h*2/5, c->color);             // carrocería
    road_rect(x + 2,     y + h/2,   w/5, h/6 + 1, lights);           // pilotos
    road_rect(x + w-2-w/5, y + h/2, w/5, h/6 + 1, lights);
    road_rect(x + w*2/5, y + h*5/8, w/5, h/10 + 1, COLOR_WHITE);     // matrícula

    // Intermitente mientras cambia de carril
    float d = c->target - c->lane;
    if (c->z > 4.5f && (d > 0.01f || d < -0.01f) && (blink/8) % 2 == 0)
        road_rect(d > 0 ? x + w : x - 3, y + h/2, 3, 3, COLOR_YELLOW);
}

// Del más lejano al más cercano, para que el de delante tape al de atrás.
static void draw_traffic(void) {
    bool done[MAX_CARS] = { false };
    for (int n = 0; n < MAX_CARS; n++) {
        int far = -1;
        for (int i = 0; i < MAX_CARS; i++)
            if (cars[i].active && !done[i] && (far < 0 || cars[i].z > cars[far].z)) far = i;
        if (far < 0) return;
        done[far] = true;
        draw_traffic_car(&cars[far]);
    }
}

static void draw_road(void) {
    renderer_fill_rect(PLAY_X, HORIZ_Y, PLAY_W, ROAD_RANGE, COLOR_BLACK);
    renderer_fill_rect(PLAY_X, HORIZ_Y, PLAY_W, 1, COLOR_WHITE);

    // Postes: verticales, apoyados en el suelo, más grandes cuanto más cerca.
    for (int i = 0; i < NUM_POSTS; i++) {
        float z = post_z[i];
        int y  = road_row(z);
        int cx = road_center_x(z);
        int hw = (int)(road_half / z);
        int w  = (int)(8.0f / z);   if (w < 2) w = 2;
        int h  = (int)(20.0f / z);  if (h < 2) h = 2;

        road_rect(cx - hw - w, y - h, w, h, COLOR_WHITE);
        road_rect(cx + hw,     y - h, w, h, COLOR_WHITE);
    }

    // Banner de "META" a cuadros, de lado a lado de la carretera
    if (finish_line_active) {
        int y  = road_row(finish_z);
        int cx = road_center_x(finish_z);
        int hw = (int)(road_half / finish_z);
        int h  = 2 + (int)(6.0f / finish_z);
        int sq = 3 + (int)(10.0f / finish_z);
        int idx = 0;
        for (int x = cx - hw; x < cx + hw; x += sq, idx++) {
            int w = (x + sq > cx + hw) ? cx + hw - x : sq;
            road_rect(x, y - h, w, h, (idx & 1) ? COLOR_YELLOW : COLOR_WHITE);
        }
    }

    draw_traffic();
}

// ---------------------------------------------------------------------------
// Salpicadero + volante (vista interior del coche)
// ---------------------------------------------------------------------------
static void draw_dashboard(void) {
    int dy = DASH_Y, dw = DASH_W;

    renderer_fill_rect(PLAY_X, dy, PLAY_W, DASH_H, COLOR_BLACK);

    // Todo el bloque (volante, espejos, centro del capó) se traslada
    // hacia el lado por el que se gira ("lean"), y ADEMÁS el morro del
    // capó se sesga entre su borde lejano y su borde cercano ("skew"),
    // para que dé la sensación de girar/apuntar en perspectiva y no solo
    // de desplazarse en bloque.
    // Poco movimiento: ahora quien se desplaza es la carretera.
    int lean = clampi((int)((int64_t)steer_angle * 5 / STEER_LIMIT), -5, 5);
    int skew = clampi((int)((int64_t)steer_angle * 9 / STEER_LIMIT), -9, 9);
    int dx = DASH_X + lean;
    int bot = dy + DASH_H;

    int top_x = dx + skew;   // borde lejano del capó (hacia el horizonte)
    int bot_x = dx - skew;   // borde cercano (pegado al salpicadero) -- pivota al contrario

    int bot_l = bot_x - dw/3, bot_r = bot_x + dw + dw/3;

    // Capó en perspectiva trapezoidal
    renderer_fill_rect(top_x, dy, dw, 2, COLOR_WHITE);
    line(top_x,      dy, bot_l, bot, COLOR_WHITE);
    line(top_x + dw, dy, bot_r, bot, COLOR_WHITE);
    renderer_fill_rect(bot_l, bot-2, bot_r-bot_l, 2, COLOR_WHITE);
    line(top_x + dw/2, dy+2, bot_x + dw/2, dy + dw/4, COLOR_WHITE);

    // Volante -- aro achatado (elipse) + radios, en el lado izquierdo del capó
    int wx = dx + dw/4;
    int wy = dy + DASH_H/3;
    int wr = clampi(dw/4, 3, 8);

    for (int a = 0; a < 8; a++) {
        int a0 = a*4, a1 = (a+1)*4;
        int x0 = wx + wr*COSV(a0)/FP, y0 = wy + (wr*SINV(a0)/FP)*2/3;
        int x1 = wx + wr*COSV(a1)/FP, y1 = wy + (wr*SINV(a1)/FP)*2/3;
        line(x0, y0, x1, y1, COLOR_WHITE);
    }

    int rot_step = (int)(steer_angle * 6 / STEER_LIMIT);
    rot_step = clampi(rot_step, -6, 6);

    int a_top = (0  - rot_step + 32) & 31, a_bot = (16 - rot_step + 32) & 31;
    int a_rgt = (8  - rot_step + 32) & 31, a_lft = (24 - rot_step + 32) & 31;

    int xt = wx + wr*COSV(a_top)/FP, yt = wy + (wr*SINV(a_top)/FP)*2/3;
    int xb = wx + wr*COSV(a_bot)/FP, yb = wy + (wr*SINV(a_bot)/FP)*2/3;
    int xr = wx + wr*COSV(a_rgt)/FP, yr = wy + (wr*SINV(a_rgt)/FP)*2/3;
    int xl = wx + wr*COSV(a_lft)/FP, yl = wy + (wr*SINV(a_lft)/FP)*2/3;

    line(xt, yt, wx, wy, COLOR_WHITE);
    line(xb, yb, wx, wy, COLOR_WHITE);
    line(xr, yr, wx, wy, COLOR_WHITE);
    line(xl, yl, wx, wy, COLOR_WHITE);
    renderer_fill_rect(wx-1, wy-1, 2, 2, COLOR_WHITE);

    // Retrovisores
    line(dx-1, dy+2, dx-6, dy+4, COLOR_WHITE);
    renderer_fill_rect(dx-10, dy+3, 5, 3, COLOR_WHITE);

    line(dx+dw+1, dy+2, dx+dw+6, dy+4, COLOR_WHITE);
    renderer_fill_rect(dx+dw+5, dy+3, 5, 3, COLOR_WHITE);
}

// ---------------------------------------------------------------------------
// HUD -- ver nota (4) en la cabecera sobre el cambio KM -> STAGE/%
// ---------------------------------------------------------------------------
static void draw_hud(void) {
    char buf[24];

    renderer_fill_rect(PLAY_X, PLAY_Y, PLAY_W, HORIZ_Y - PLAY_Y - 1, COLOR_BLACK);

    int spd_kmh = clampi((int)(road_speed * 250 / SPEED_MAX), 0, 250);
    int top_kmh = clampi((int)(top_speed  * 250 / SPEED_MAX), 0, 250);

    uint32_t km_pct = km_stage_target ? (km_acc_fp * 100) / km_stage_target : 0;
    if (km_pct > 100) km_pct = 100;

    int col_w = PLAY_W / 4;
    int x0 = PLAY_X + 2, x1 = x0+col_w, x2 = x0+col_w*2, x3 = x0+col_w*3;
    int y_lbl = PLAY_Y + 2, y_val = PLAY_Y + 10, y_sub = PLAY_Y + 26;

    renderer_draw_text(x0, y_lbl, "SCORE", COLOR_WHITE, COLOR_BLACK, 1);
    snprintf(buf, sizeof(buf), "%06lu", (unsigned long)player_score);
    renderer_draw_text(x0, y_val, buf, COLOR_WHITE, COLOR_BLACK, 2);

    renderer_draw_text(x1, y_lbl, "SPEED", COLOR_WHITE, COLOR_BLACK, 1);
    snprintf(buf, sizeof(buf), "%3d", spd_kmh);
    renderer_draw_text(x1, y_val, buf, COLOR_WHITE, COLOR_BLACK, 2);
    snprintf(buf, sizeof(buf), "TOP %d", top_kmh);
    renderer_draw_text(x1, y_sub, buf, COLOR_CYAN, COLOR_BLACK, 1);

    if (stage_bonus_flash && (stage_bonus_ticks/8) % 2 == 0) {
        renderer_draw_text(x2, y_lbl, "BONUS", COLOR_YELLOW, COLOR_BLACK, 1);
        renderer_draw_text(x2, y_val, "+60S", COLOR_YELLOW, COLOR_BLACK, 2);
    } else {
        renderer_draw_text(x2, y_lbl, "STAGE", COLOR_WHITE, COLOR_BLACK, 1);
        snprintf(buf, sizeof(buf), "%d", stage);
        renderer_draw_text(x2, y_val, buf, COLOR_WHITE, COLOR_BLACK, 2);
        snprintf(buf, sizeof(buf), "%lu%%", (unsigned long)km_pct);
        renderer_draw_text(x2, y_sub, buf, COLOR_CYAN, COLOR_BLACK, 1);
    }

    int32_t secs_left = countdown_ticks / TICKS_S;
    if (secs_left < 0) secs_left = 0;
    bool time_warn = (secs_left <= 10);
    if (!time_warn || (countdown_ticks/(TICKS_S/2)) % 2 == 0) {
        renderer_draw_text(x3, y_lbl, "TIME", COLOR_WHITE, COLOR_BLACK, 1);
        snprintf(buf, sizeof(buf), "%ds", (int)secs_left);
        renderer_draw_text(x3, y_val, buf, time_warn ? COLOR_RED : COLOR_WHITE, COLOR_BLACK, 2);
    }
}

// ---------------------------------------------------------------------------
// Ciclo de partida
// ---------------------------------------------------------------------------
static void game_init(void) {
    memset(parts, 0, sizeof(parts));
    road_speed        = 0;
    top_speed         = 0;
    play_ticks        = 0;
    player_score      = 0;
    countdown_ticks   = COUNTDOWN_START;
    km_acc_fp         = 0;
    stage             = 1;
    km_stage_target   = KM_BASE;
    stage_bonus_flash = false;
    stage_bonus_ticks = 0;
    finish_line_active = false;
    crash_flash_ticks = 0;
    init_road();
}

// Piloto de la demo: compensa la curva y vuelve al centro.
static float demo_ai(void) {
    road_speed = SPEED_MAX / 2;

    // Aparta el coche del que tenga delante más cerca.
    const TrafficCar *near = NULL;
    for (int i = 0; i < MAX_CARS; i++)
        if (cars[i].active && cars[i].z < 7.0f && (!near || cars[i].z < near->z)) near = &cars[i];

    float goal = 0.0f;
    if (near) {
        if (near->lane > 0.2f)       goal = -0.4f * road_half;
        else if (near->lane < -0.2f) goal =  0.4f * road_half;
        else                         goal = (car_x < 0.0f ? -1.0f : 1.0f) * (CAR_X_LIMIT - 8.0f);
    }
    float t = track[1] * CENTRIFUGAL * 0.5f / STEER_RATE + (goal - car_x) / 30.0f;
    return t > 1.0f ? 1.0f : (t < -1.0f ? -1.0f : t);
}

static void nd_tick(void) {
    blink++;

    // Vacía el delta pendiente del volante en cualquier estado que no
    // sea "conduciendo" (título, aturdido tras un choque, game over,
    // marcador). controls_get_raw_delta() acumula movimiento desde la
    // última vez que se leyó -- si no se lee mientras no controlas el
    // coche, todo lo que gires el volante en el título o durante el
    // choque se queda pendiente y se aplicaba de golpe en el primer
    // tick de vuelta a ND_PLAYING (el volante "saltaba" en vez de
    // arrancar recto, aunque steer_angle ya se pusiera a 0 a mano).
    // En modo demo no hace falta: el chequeo de "any" de abajo ya lee
    // (y por tanto consume) el delta él solo.
    if (!demo && state != ND_PLAYING) {
        (void)controls_get_raw_delta_x(0);
    }

    if (demo) {
        bool any = controls_menu_select()
                || controls_get_raw_delta_x(0) != 0
                || controls_button_down(BTN_IDX_J1_A)
                || controls_button_down(BTN_IDX_J1_B);
        if (any || ++demo_ticks >= TICKS_S*30) { g_done = true; return; }
    }

    switch (state) {

    case ND_TITLE:
        sound_engine_stop();
        sound_skid_stop();
        if (controls_button_pressed(BTN_IDX_J2_SW)) { g_done = true; break; }
        if (controls_menu_select()) {
            game_init();
            sound_stop_menu_music();
            state = ND_PLAYING;
        }
        break;

    case ND_PLAYING: {
        if (!demo && controls_button_pressed(BTN_IDX_J2_SW)) { g_done = true; break; }

        float target_steer;

        if (demo) {
            target_steer = demo_ai();
        } else {
            bool accel = controls_button_down(BTN_IDX_J1_A);
            bool brake = controls_button_down(BTN_IDX_J1_B);
            if (accel) {
                road_speed += SPEED_ACCEL;
                if (road_speed > SPEED_MAX) road_speed = SPEED_MAX;
            } else if (brake) {
                road_speed -= SPEED_BRAKE;
                if (road_speed < 0) road_speed = 0;
            } else {
                road_speed -= SPEED_DRAG;
                if (road_speed < 0) road_speed = 0;
            }

            target_steer = read_stick();
        }

        if (road_speed > top_speed) top_speed = road_speed;
        play_ticks++;
        km_acc_fp += (uint32_t)road_speed;

        // Motor: el tono sube con la velocidad actual.
        sound_engine_set_speed(
            (uint8_t)clampi((int)(road_speed * 255 / SPEED_MAX), 0, 255)
        );

        // Chirrido: cerca del borde, o a fondo de volante yendo rápido.
        {
            bool fast = road_speed > SPEED_MAX * 2/5;
            bool edge = car_x > CAR_X_LIMIT * 0.7f || car_x < -CAR_X_LIMIT * 0.7f;
            bool hard = steer > 0.85f || steer < -0.85f;
            if (fast && (edge || hard)) sound_skid_start();
            else                        sound_skid_stop();
        }

        if (km_acc_fp >= km_stage_target) {
            km_acc_fp        = 0;
            countdown_ticks  += COUNTDOWN_BONUS;
            stage++;
            km_stage_target  = KM_BASE;
            for (int s = 1; s < stage; s++) km_stage_target = km_stage_target*5/4;
            stage_bonus_flash = true;
            stage_bonus_ticks = TICKS_S*3;
            finish_line_active = true;
            finish_z           = Z_MAX;
            sound_effect_success();
        }
        if (stage_bonus_ticks > 0 && --stage_bonus_ticks == 0) stage_bonus_flash = false;

        {
            static int score_cd = 0;
            if (++score_cd >= TICKS_S/4) {
                score_cd = 0;
                player_score += (uint32_t)(1 + road_speed*10/SPEED_MAX);
            }
        }

        update_road(target_steer);
        update_particles();

        if (!demo) {
            countdown_ticks--;
            if (countdown_ticks <= 0) {
                countdown_ticks = 0;
                spawn_explosion(CX, DASH_Y-6, 16);
                road_speed = 0;
                sound_engine_stop();
                sound_skid_stop();
                sound_effect_explosion();
                pause_ticks = TICKS_S*2;
                state = ND_GAME_OVER;
                break;
            }
        }

        if ((road_speed > 0 && check_offroad()) || check_traffic()) {
            spawn_explosion(CX, DASH_Y-6, 28);
            road_speed       = 0;
            countdown_ticks -= 8*TICKS_S;    // antes 5s -- salirse pesa más
            if (countdown_ticks < 0) countdown_ticks = 0;
            sound_engine_set_speed(0);
            sound_skid_stop();
            sound_effect_explosion();
            pause_ticks       = TICKS_S*3/2;
            crash_flash_ticks = 10;
            state = ND_CRASH;
            break;
        }
        break;
    }

    case ND_CRASH:
        update_particles();
        if (crash_flash_ticks > 0) crash_flash_ticks--;
        if (--pause_ticks <= 0) {
            road_speed  = 0;
            reset_track();           // de vuelta al centro, en recta
            state = ND_PLAYING;
        }
        break;

    case ND_GAME_OVER:
        sound_engine_stop();
        sound_skid_stop();
        update_particles();
        if (--pause_ticks <= 0 && controls_menu_select()) {
            if (!demo && highscores_is_top(ND_GAME_ID, player_score)) {
                highscores_enter(ND_GAME_ID, player_score);
            }
            pause_ticks = TICKS_S*5;
            state = ND_SCORES;
        }
        break;

    case ND_SCORES:
        if (--pause_ticks <= 0 || controls_menu_select()) g_done = true;
        break;
    }
}

// ---------------------------------------------------------------------------
// Gráfico decorativo de la pantalla de título: una carretera en
// perspectiva en miniatura, con el mismo espíritu visual que
// draw_road() (bordes que convergen hacia un horizonte + marcas de
// carril que se agrandan hacia el jugador) pero completamente
// estática -- no toca posts[]/horizon_cx_fp ni ningún estado vivo de
// la partida, así que es segura de llamar desde ND_TITLE sin haber
// inicializado nada de eso todavía.
// ---------------------------------------------------------------------------
static void draw_title_road(int top_y, int bottom_y) {
    const int hw_top = 6, hw_bot = 74;   // semiancho carretera arriba/abajo
    int lx_top = CX - hw_top, rx_top = CX + hw_top;
    int lx_bot = CX - hw_bot, rx_bot = CX + hw_bot;

    // Horizonte
    renderer_fill_rect(CX - hw_top - 30, top_y, (hw_top + 30) * 2, 1, COLOR_WHITE);

    // Bordes de la carretera, convergiendo hacia el horizonte
    line(lx_top, top_y, lx_bot, bottom_y, COLOR_WHITE);
    line(rx_top, top_y, rx_bot, bottom_y, COLOR_WHITE);

    // Marcas centrales del carril, agrandandose segun se acercan
    // (mismo patron alterno amarillo/blanco que usa draw_road() con
    // los postes reales)
    const int n = 4;
    for (int i = 0; i < n; i++) {
        int t = (i + 1) * 100 / (n + 1);          // 20,40,60,80% hacia abajo
        int y = top_y + (bottom_y - top_y) * t / 100;
        int w = 2 + (hw_bot - 2) * t / 100;        // se ensancha hacia abajo
        int h = 1 + 3 * t / 100;
        renderer_fill_rect(CX - w / 2, y, w, h, (i & 1) ? COLOR_YELLOW : COLOR_WHITE);
    }
}

static void nd_draw(void) {
    bool bon = (blink/15) % 2 == 0;

    switch (state) {
    case ND_TITLE:
        renderer_clear(COLOR_BLACK);
        renderer_draw_text(centered_x("NIGHT DRIVER",3), PLAY_Y + 6, "NIGHT DRIVER", COLOR_CYAN, COLOR_BLACK, 3);
        draw_title_road(PLAY_Y + 42, PLAY_Y + 108);
        renderer_draw_text(centered_x("PULSA PARA JUGAR",2), PLAY_Y + 120, "PULSA PARA JUGAR", COLOR_WHITE, COLOR_BLACK, 2);
        if (bon)
            renderer_draw_text(centered_x("ADELANTA Y ESQUIVA EL TRAFICO",1), PLAY_Y + 146,
                                "ADELANTA Y ESQUIVA EL TRAFICO", COLOR_YELLOW, COLOR_BLACK, 1);
        renderer_draw_text(centered_x("A:ACELERA  B:FRENA  STICK:VOLANTE",1), PLAY_Y + 162,
                            "A:ACELERA  B:FRENA  STICK:VOLANTE", COLOR_WHITE, COLOR_BLACK, 1);
        renderer_draw_text(centered_x("CLICK STICK 2: SALIR",1), PLAY_Y + 176, "CLICK STICK 2: SALIR", COLOR_WHITE, COLOR_BLACK, 1);
        renderer_flush();
        break;

    case ND_PLAYING:
    case ND_CRASH:
        draw_road();
        draw_particles();
        draw_dashboard();
        draw_hud();
        if (state == ND_CRASH && crash_flash_ticks > 0 && (crash_flash_ticks & 1)) {
            renderer_fill_rect(PLAY_X, PLAY_Y, PLAY_W, 3, COLOR_RED);
            renderer_fill_rect(PLAY_X, PLAY_Y+PLAY_H-3, PLAY_W, 3, COLOR_RED);
            renderer_fill_rect(PLAY_X, PLAY_Y, 3, PLAY_H, COLOR_RED);
            renderer_fill_rect(PLAY_X+PLAY_W-3, PLAY_Y, 3, PLAY_H, COLOR_RED);
        }
        if (state == ND_CRASH && bon)
            renderer_draw_text(centered_x("CRASH",2), HORIZ_Y + ROAD_RANGE/2 - 7,
                                "CRASH", COLOR_RED, COLOR_BLACK, 2);
        if (stage_bonus_flash)
            renderer_draw_text(centered_x("META",3), HORIZ_Y + ROAD_RANGE/3,
                                "META", COLOR_YELLOW, COLOR_BLACK, 3);
        if (demo && bon)
            renderer_draw_text(centered_x("DEMO",1), DASH_Y-10, "DEMO", COLOR_YELLOW, COLOR_BLACK, 1);
        renderer_flush();
        break;

    case ND_GAME_OVER:
        draw_road();
        draw_particles();
        draw_dashboard();
        draw_hud();
        renderer_draw_text(centered_x("GAME OVER",2), CY-10, "GAME OVER", COLOR_YELLOW, COLOR_BLACK, 2);
        if (bon)
            renderer_draw_text(centered_x("PULSA PARA CONTINUAR",1), CY+12,
                                "PULSA PARA CONTINUAR", COLOR_WHITE, COLOR_BLACK, 1);
        renderer_flush();
        break;

    case ND_SCORES:
        renderer_clear(COLOR_BLACK);
        highscores_draw(ND_GAME_ID, "NIGHT DRIVER", 20);
        if (bon)
            renderer_draw_text(centered_x("PULSA PARA CONTINUAR",1), SCREEN_H-14,
                                "PULSA PARA CONTINUAR", COLOR_WHITE, COLOR_BLACK, 1);
        renderer_flush();
        break;
    }
}

// ---------------------------------------------------------------------------
// Entrada pública
// ---------------------------------------------------------------------------
void game_night_driver_run(game_mode_t mode) {
    srand((unsigned)esp_timer_get_time());
    demo        = (mode == GAME_MODE_DEMO);
    blink       = 0;
    demo_ticks  = 0;
    g_done      = false;

    if (demo) {
        game_init();
        road_speed = SPEED_MAX / 2;
        state = ND_PLAYING;
    } else {
        memset(parts, 0, sizeof(parts));
        road_speed  = 0;
        steer_angle = 0;
        state = ND_TITLE;
        sound_start_menu_music();
    }

    // Bucle a ritmo fijo con vTaskDelayUntil() (ver nota PORT A ESP32).
    const TickType_t period_ticks = pdMS_TO_TICKS(1000 / TARGET_FPS);
    TickType_t last_wake = xTaskGetTickCount();

    while (!g_done) {
        controls_update();
        nd_tick();
        nd_draw();
        sound_update();
        vTaskDelayUntil(&last_wake, period_ticks ? period_ticks : 1);
    }

    // Por si se sale del juego (click stick 2) en mitad de una partida, con el
    // motor o el derrape todavía sonando.
    sound_engine_stop();
    sound_skid_stop();

    highscores_flush();
}