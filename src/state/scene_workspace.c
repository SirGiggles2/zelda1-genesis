/* Native scene-exclusive storage; no NES layout or alternate inventory authority.
 * Credits sources remain resident through the render adapter's release fence. */
#include "scene_workspace.h"
#define RELEASE_PENDING 0x80u
#define REFUSED_ACCESS 1u
#define CORRUPT_GUARD 2u
#define TRANSFER_FAILED 4u
#define HEAD_GUARD 0x4757u
#define TAIL_GUARD 0x5747u
/* 68000 long accesses require word alignment; both typed arrays provide it.
 * may_alias makes these bounded constructor stores valid over their own bytes.
 * Volatile prevents synthesis of an incompatible host-libc memset call. */
typedef unsigned int SceneInitLong __attribute__((may_alias));
_Static_assert(sizeof(SceneInitLong)==4u,"scene initialization word");
SceneWorkspaceStorage g_scene_workspace;

void scene_workspace_boot_init(void)
{
    render_scene_handoff_boot_init();
    g_scene_workspace.owner=SCENE_NONE;
    g_scene_workspace.fault=0u;
    g_scene_workspace.head=HEAD_GUARD;
    g_scene_workspace.tail=TAIL_GUARD;
}
unsigned char scene_workspace_guards_valid(void)
{
    if(g_scene_workspace.head!=HEAD_GUARD || g_scene_workspace.tail!=TAIL_GUARD)
        g_scene_workspace.fault|=CORRUPT_GUARD;
    return (unsigned char)(!(g_scene_workspace.fault&CORRUPT_GUARD));
}
SceneOwner scene_workspace_owner(void)
{ return (SceneOwner)(g_scene_workspace.owner&0x7fu); }
SceneResult scene_workspace_acquire(SceneOwner owner)
{
    unsigned short i;
    volatile unsigned short *words=(volatile unsigned short *)(void *)&g_scene_workspace.payload;
    if(owner!=SCENE_ENDING && owner!=SCENE_GAUNTLET)return SCENE_BAD_OWNER;
    if(!scene_workspace_guards_valid())return SCENE_CORRUPT;
    if(g_scene_workspace.owner!=SCENE_NONE)return SCENE_BUSY;
    /* Target has no libc headers; volatile word stores also prevent a compiler
     * synthesized host-libc call. Scene entry only, never a gameplay tick. */
    if(owner==SCENE_ENDING){
        SceneEnding *ending=&g_scene_workspace.payload.ending;
        volatile SceneInitLong *dst=(volatile SceneInitLong *)(void *)ending->words;
        for(i=0u;i<sizeof(ending->words)/4u;i+=8u){
            dst[i]=dst[i+1u]=dst[i+2u]=dst[i+3u]=0u;
            dst[i+4u]=dst[i+5u]=dst[i+6u]=dst[i+7u]=0u;
        }
        dst=(volatile SceneInitLong *)(void *)ending->tiles;
        for(i=0u;i<sizeof(ending->tiles)/4u;i+=8u){
            dst[i]=dst[i+1u]=dst[i+2u]=dst[i+3u]=0x24242424u;
            dst[i+4u]=dst[i+5u]=dst[i+6u]=dst[i+7u]=0x24242424u;
        }
    }else for(i=0;i<SCENE_WORKSPACE_BYTES/2u;++i)words[i]=0u;
    g_scene_workspace.owner=(unsigned char)owner;
    return SCENE_OK;
}
static unsigned char accessible(SceneOwner owner)
{
    if(!scene_workspace_guards_valid())return 0u;
    if(g_scene_workspace.owner==(unsigned char)owner)return 1u;
    if(!(g_scene_workspace.owner&RELEASE_PENDING))g_scene_workspace.fault|=REFUSED_ACCESS;
    return 0u;
}
SceneEnding *scene_workspace_ending(void)
{ return accessible(SCENE_ENDING)?&g_scene_workspace.payload.ending:0; }
SceneGauntlet *scene_workspace_gauntlet(void)
{ return accessible(SCENE_GAUNTLET)?&g_scene_workspace.payload.gauntlet:0; }
SceneResult scene_workspace_release_begin(SceneOwner owner)
{
    if(owner==SCENE_NONE || owner!=scene_workspace_owner())return SCENE_BAD_OWNER;
    if(!scene_workspace_guards_valid())return SCENE_CORRUPT;
    if(g_scene_workspace.owner&RELEASE_PENDING)return SCENE_BUSY;
    if(!render_scene_handoff_begin(&g_scene_workspace.payload,SCENE_WORKSPACE_BYTES))
        return SCENE_TRANSFER_FAILED;
    g_scene_workspace.owner|=RELEASE_PENDING;
    return SCENE_OK;
}
SceneResult scene_workspace_release_poll(SceneOwner owner)
{
    RenderHandoffResult result;
    if(owner==SCENE_NONE || owner!=scene_workspace_owner())return SCENE_BAD_OWNER;
    if(!scene_workspace_guards_valid())return SCENE_CORRUPT;
    if(g_scene_workspace.fault&TRANSFER_FAILED)return SCENE_TRANSFER_FAILED;
    if(!(g_scene_workspace.owner&RELEASE_PENDING))return SCENE_BUSY;
    result=render_scene_handoff_poll(&g_scene_workspace.payload,SCENE_WORKSPACE_BYTES);
    if(result==RENDER_HANDOFF_FAILED){g_scene_workspace.fault|=TRANSFER_FAILED;return SCENE_TRANSFER_FAILED;}
    if(result!=RENDER_HANDOFF_READY)return SCENE_BUSY;
    g_scene_workspace.owner=SCENE_NONE;
    return SCENE_OK;
}
