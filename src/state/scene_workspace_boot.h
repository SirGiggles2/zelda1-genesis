#ifndef SCENE_WORKSPACE_BOOT_H
#define SCENE_WORKSPACE_BOOT_H
/* Boot-only boundary has no fixed-width/gameplay types: SGDK's stdint macros
 * differ from the native game's standalone shim. Keep the two headers apart. */
void scene_workspace_boot_init(void);
#endif
