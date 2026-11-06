#ifndef GAUNTLET_RUN_H
#define GAUNTLET_RUN_H
#include <stdint.h>
#define GAUNTLET_GENERATOR_VERSION 2u /* 2: difficulty-ordered floors, new items */
#define GAUNTLET_DUNGEONS 9u
/* Native lifecycle state, not a serialized layout or a second HP owner. */
typedef struct {
    uint32_t seed;
    uint16_t version;
    uint16_t cleared_mask;
    uint8_t current_dungeon;
} GauntletRun;
void gauntlet_run_begin(GauntletRun *run, uint32_t seed);
uint8_t gauntlet_run_valid(const GauntletRun *run);
uint8_t gauntlet_run_retry(GauntletRun *run);
uint8_t gauntlet_run_new(GauntletRun *run);
uint8_t gauntlet_dungeon_seed(const GauntletRun *run, uint8_t dungeon, uint32_t *out);
/* Caller supplies nine bytes; eight uppercase hex digits plus terminator. */
void gauntlet_seed_text(uint32_t seed, char *out);
#endif
