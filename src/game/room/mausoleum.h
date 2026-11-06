#ifndef MAUSOLEUM_H
#define MAUSOLEUM_H

unsigned char mausoleum_room(unsigned char room);
unsigned char mausoleum_stairs(unsigned char room, unsigned char tile);
unsigned char mausoleum_enter(unsigned char room, unsigned char overworld);
void mausoleum_load_art(void);
void mausoleum_load_emblem(void);
void mausoleum_reward_repaint(void);
/* Reveal-light CRAM glow/flash for MBR_LIGHT tick (mausoleum_reveal.h). */
void mausoleum_reward_light(unsigned short tick, unsigned short *backdrop);
unsigned short mausoleum_emblem_word(unsigned char col, unsigned char row);
void mausoleum_palette(unsigned short *pal);
unsigned char mausoleum_tile(unsigned char col, unsigned char row,
                             unsigned char *raw, unsigned short *word);
unsigned char mausoleum_touch(void);
unsigned char mausoleum_recorder(void);
void mausoleum_tick(void);
unsigned char mausoleum_guard(unsigned int slot);
unsigned short mausoleum_guard_word(unsigned char tile, unsigned short word);
void enemy_loop_wake_mausoleum(unsigned int slot, unsigned char x, unsigned char y);

#endif
