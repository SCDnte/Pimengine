#ifndef OBJECTS_H
#define OBJECTS_H

#include "game.h"

typedef struct{
	float psin;
	float pcos;
	int pause;
	int notebooks;
	int mistakes;
	float jump_z;
	int player_lock;
	float stamina;
	int tired;
	/* titulo / game over / ultima puerta */
	int title_screen;
	int game_over;
	int game_over_timer;
	float last_door_x;
	float last_door_y;
	int has_last_door;
	int door_fresh_timer;
	int door_trail;

	/* NUEVO: inventario de 3 slots. 0=vacio, 1=mojaddo, 2=tablero, 3=moneda */
	int inventory[3];
	int inventory_sel;   /* slot seleccionado 0..2 */
}Global;
extern Global g;
extern gfx_texture tex_baldi;
extern gfx_texture tex_mojaddo;
extern gfx_texture tex_tablero[8];
extern gfx_texture tex_coin;
extern const object_def obj_player;
extern const object_def obj_baldi;
extern const object_def obj_baldispawner;
extern const object_def obj_baldifriendly;
extern const object_def obj_notebook;
extern const object_def obj_tree;
extern const object_def obj_rotating;
extern const object_def obj_playtime;
extern const object_def obj_aa;
extern const object_def obj_waypoint;
extern const object_def obj_locker_up;
extern const object_def obj_locker_down;
extern const object_def obj_locker_left;
extern const object_def obj_locker_right;
/* maquinas expendedoras, con la misma orientacion que los lockers (borde de la celda donde se apoyan) */
extern const object_def obj_mojaddo_up;
extern const object_def obj_mojaddo_down;
extern const object_def obj_mojaddo_left;
extern const object_def obj_mojaddo_right;
extern const object_def obj_tablero_up;
extern const object_def obj_tablero_down;
extern const object_def obj_tablero_left;
extern const object_def obj_tablero_right;
extern const object_def obj_tablero_thrown;
extern const object_def obj_moneda;

/* NUEVO: sweep -- enemigo rapido que activa periodicamente, empuja todo,
   abre puertas, y vuelve por pathfinding a su punto de spawn. */
extern const object_def obj_sweep;

#endif
