#ifndef SCENE_WORKSPACE_H
#define SCENE_WORKSPACE_H
#include "scene_workspace_boot.h"
#include "../game/gauntlet/gauntlet_types.h"
#include "../abi/render_abi.h"
#define SCENE_WORKSPACE_BYTES 6144u
typedef enum { SCENE_NONE=0, SCENE_ENDING=1, SCENE_GAUNTLET=2 } SceneOwner;
typedef enum { SCENE_OK=0, SCENE_BUSY, SCENE_BAD_OWNER,
               SCENE_CORRUPT, SCENE_TRANSFER_FAILED } SceneResult;
typedef struct {
    unsigned short words[64][32];
    unsigned char tiles[64][32];
} SceneEnding;
typedef struct {
    GgRunState run;
    GgFloor floor;
    unsigned char scratch[SCENE_WORKSPACE_BYTES-sizeof(GgRunState)-sizeof(GgFloor)];
} SceneGauntlet;
typedef union {
    SceneEnding ending;
    SceneGauntlet gauntlet;
} ScenePayload;
/* Exposed layout is for target/probe assertions; clients use checked accessors.
 * Never cache a pointer across release/acquire. Enum types are not stored. */
typedef struct {
    unsigned short head;
    ScenePayload payload;
    unsigned short tail;
    unsigned char owner, fault;
} SceneWorkspaceStorage;
extern SceneWorkspaceStorage g_scene_workspace;
_Static_assert(sizeof(SceneEnding)==6144u,"ending storage contract");
_Static_assert(sizeof(SceneGauntlet)==6144u,"Gauntlet bounded storage contract");
_Static_assert(sizeof(ScenePayload)==6144u,"single shared payload");
SceneResult scene_workspace_acquire(SceneOwner owner);
SceneOwner scene_workspace_owner(void);
SceneEnding *scene_workspace_ending(void);
SceneGauntlet *scene_workspace_gauntlet(void);
SceneResult scene_workspace_release_begin(SceneOwner owner);
SceneResult scene_workspace_release_poll(SceneOwner owner);
unsigned char scene_workspace_guards_valid(void);
#endif
