#ifndef RESIDENT_ART_MAP_H
#define RESIDENT_ART_MAP_H
/* Main-owned resident compass/lift gap. Shared by HUD and custom swords. */
#define REDUX_DISCOVERY_TILE_BASE 1320u
#define REDUX_LIFE_DASH_TILE 1352u
#define REMIX_GREEN_RUPEE_HUD_TILE 1353u
#define MASTER_SWORD_TILE 1354u
#define MASTER_SWORD_TILE_COUNT 21u
_Static_assert(REDUX_DISCOVERY_TILE_BASE >= ROOMROM_COMPASS_TILE_BASE+ROOMROM_COMPASS_TILE_COUNT,"discovery after compass");
_Static_assert(REDUX_DISCOVERY_TILE_BASE+32u<=REDUX_LIFE_DASH_TILE,"map before life");
_Static_assert(REDUX_LIFE_DASH_TILE+1u<=REMIX_GREEN_RUPEE_HUD_TILE,"life before rupee");
_Static_assert(REMIX_GREEN_RUPEE_HUD_TILE+1u<=MASTER_SWORD_TILE,"rupee before master sword");
_Static_assert(MASTER_SWORD_TILE+MASTER_SWORD_TILE_COUNT<=ROOMROM_LINK_LIFT_TILE_BASE,"master sword before lift");
#endif
