#ifndef SCENE_PROBE_ABI_H
#define SCENE_PROBE_ABI_H
/* Dormant Debug-ROM self-test entry points. No persistent probe RAM, polling
 * command byte or user-facing mode. Only a ROM-bound emulator fixture enters. */
unsigned short render_scene_probe_queue(const void *base);
void render_scene_probe_frame(unsigned char publish);
unsigned char render_scene_probe_publications(unsigned short count);
#endif
