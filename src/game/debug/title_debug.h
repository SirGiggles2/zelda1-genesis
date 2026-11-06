#ifndef TITLE_DEBUG_H
#define TITLE_DEBUG_H
/* Return 1/2 on a new complete title chord; zero for ordinary input. */
unsigned char title_debug_quest(unsigned short held, unsigned short previous);
/* Fresh permanent equipment/world profile; runtime/graphics init stays caller-owned. */
void title_debug_seed(void);
#endif
