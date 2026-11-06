/* NES source: NONE (native storage self-test, not gameplay).
 * Drained C: NONE; Coverage: NONE; Stance: GREENFIELD (probe only).
 * Entry is explicit via a fresh, same-ROM checkpoint PC fixture. Never return
 * to the interrupted game: keep results in CPU registers and end the process. */
#include "../scene_workspace.h"
#include "../../abi/scene_probe_abi.h"
#include "../../game/world/ending_render.h"
#include "../native_debug_layout.h"
#include "../../../engine/src/engine_runtime.h"
extern void roomrom_debug_tick(void);

static __attribute__((noreturn,noinline)) void stop(unsigned long code,unsigned long detail)
{
    register unsigned long result __asm__("d0")=code;
    register unsigned long count __asm__("d1")=detail;
    for(;;)__asm__ volatile("" : "+d"(result),"+d"(count));
}
static void require(unsigned char ok,unsigned short step)
{if(!ok)stop(0x2650ee00ul|step,0u);}
static void pattern(unsigned char kind)
{
    unsigned short i;unsigned char *p=(unsigned char *)&g_scene_workspace.payload;
    for(i=0u;i<SCENE_WORKSPACE_BYTES;++i)p[i]=kind?kind:(unsigned char)(i*37u+0x53u);
}
static unsigned long checksum(void)
{
    unsigned short i;unsigned long sum=2166136261ul;
    const unsigned char *p=(const unsigned char *)&g_scene_workspace.payload;
    for(i=0u;i<SCENE_WORKSPACE_BYTES;++i)sum=(sum^p[i])*16777619ul;
    return sum;
}
static void release(SceneOwner owner)
{
    unsigned short i;SceneResult result;
    require(scene_workspace_release_begin(owner)==SCENE_OK,10u);
    for(i=0u;i<121u;++i){
        render_scene_probe_frame(1u);result=scene_workspace_release_poll(owner);
        if(result==SCENE_OK)return;
        require(result==SCENE_BUSY,11u);
    }
    require(0u,12u);
}
__attribute__((used,noinline,externally_visible)) void scene_workspace_probe_reuse(void)
{
    unsigned short i,n;unsigned long before;SceneEnding *ending;
    render_scene_probe_frame(1u);
    require(scene_workspace_owner()==SCENE_NONE,1u);
    require(scene_workspace_acquire(SCENE_GAUNTLET)==SCENE_OK,2u);
    /* Ordinary runtime publishers and formerly destructive controls must not
     * touch any payload byte. All legacy fixture bytes are first range-checked. */
    {
        unsigned char *payload=(unsigned char *)&g_scene_workspace.payload;
        volatile unsigned char *old=(volatile unsigned char *)0xFF73F8ul;
        volatile unsigned char *control=(volatile unsigned char *)(NDBG_BASE+NDBG_CONTROL_OFF);
        require(((unsigned long)payload&0xFFFFFFul)<=0xFF73F8ul &&
                ((unsigned long)payload&0xFFFFFFul)+6144u>0xFF77F8ul,24u);
        pattern(0xa5u);
        old[0]=0x52u;old[1]=0x50u;old[2]=0xffu;
        old=(volatile unsigned char *)0xFF77D0ul;old[0]='F';old[1]='X';
        old=(volatile unsigned char *)0xFF77E0ul;old[0]='D';old[1]='D';
        old=(volatile unsigned char *)0xFF77F0ul;old[0]='I';old[1]='T';
        before=checksum();
        /* Heavy read-only mirrors, no destructive stress flag. */
        *(volatile unsigned short *)(NDBG_BASE+NDBG_OW_TILES_OFF)=0u;
        *(volatile unsigned short *)(NDBG_BASE+NDBG_UW_WALKABLE_OFF)=0u;
        *(volatile unsigned short *)(NDBG_BASE+NDBG_STATE_OFF)=0u;
        control[0]=0x52u;control[1]=0x50u;control[2]=ROOMROM_DEBUG_PROBE_HEAVY_MIRROR;
        for(i=0u;i<6u;++i)roomrom_debug_tick();
        require(checksum()==before && scene_workspace_guards_valid(),25u);
        require(*(volatile unsigned short *)(NDBG_BASE+NDBG_OW_TILES_OFF)==0x5443u &&
                *(volatile unsigned short *)(NDBG_BASE+NDBG_UW_WALKABLE_OFF)==0x5557u &&
                *(volatile unsigned short *)(NDBG_BASE+NDBG_STATE_OFF)==0x5750u,26u);
        control[0]=0u;control[1]=0u;control[2]=0u;
    }
    render_scene_probe_frame(1u);
    pattern(0u);before=checksum();
    require(!scene_workspace_ending(),3u);
    require(scene_workspace_acquire(SCENE_ENDING)==SCENE_BUSY,4u);
    require(scene_workspace_release_begin(SCENE_ENDING)==SCENE_BAD_OWNER,5u);
    require(checksum()==before,6u);
    n=render_scene_probe_queue(&g_scene_workspace.payload);require(n!=0u,7u);
    require(render_scene_source_overlaps(&g_scene_workspace.payload,6144u)==n,8u);
    release(SCENE_GAUNTLET);
    require(render_scene_probe_publications(n),13u);
    require(!render_scene_source_overlaps(&g_scene_workspace.payload,6144u),14u);
    pattern(0xa5u); /* immediate poison, before another game/display frame */
    for(i=0u;i<10u;++i)render_scene_probe_frame(1u);
    require(render_scene_probe_publications(n),15u);
    pattern(0x3cu);
    for(i=0u;i<10u;++i)render_scene_probe_frame(1u);
    require(render_scene_probe_publications(n),16u);
    require(scene_workspace_acquire(SCENE_ENDING)==SCENE_OK,17u);
    ending=scene_workspace_ending();require(ending!=0,18u);
    for(i=0u;i<2048u;++i){
        require(ending->words[i/32u][i%32u]==0u,19u);
        require(ending->tiles[i/32u][i%32u]==0x24u,20u);
    }
    release(SCENE_ENDING);
    require(scene_workspace_acquire(SCENE_GAUNTLET)==SCENE_OK,21u);
    {const unsigned char *p=(const unsigned char *)&g_scene_workspace.payload;
        for(i=0u;i<6144u;++i)require(p[i]==0u,22u);}
    release(SCENE_GAUNTLET);
    require(scene_workspace_guards_valid(),23u);
    stop(0x26500001ul,n);
}
__attribute__((used,noinline,externally_visible)) void scene_workspace_probe_timeout(void)
{
    unsigned short i;unsigned long before;SceneResult result=SCENE_BUSY;
    render_scene_probe_frame(1u);
    require(scene_workspace_acquire(SCENE_GAUNTLET)==SCENE_OK,1u);
    pattern(0u);before=checksum();
    require(scene_workspace_release_begin(SCENE_GAUNTLET)==SCENE_OK,2u);
    for(i=0u;i<121u && result==SCENE_BUSY;++i){
        render_scene_probe_frame(0u);result=scene_workspace_release_poll(SCENE_GAUNTLET);
    }
    require(result==SCENE_TRANSFER_FAILED,3u);
    require(scene_workspace_owner()==SCENE_GAUNTLET && checksum()==before,4u);
    require(scene_workspace_acquire(SCENE_ENDING)==SCENE_BUSY && scene_workspace_guards_valid(),5u);
    ending_render_error();
    stop(0x26500002ul,i);
}
__attribute__((used,noinline,externally_visible)) void scene_workspace_probe_reset(void)
{
    unsigned short cycle,i;
    require(scene_workspace_owner()==SCENE_ENDING,1u);
    for(cycle=0u;cycle<2u;++cycle){
        ending_render_reset();
        for(i=0u;i<121u;++i){
            render_scene_probe_frame(1u);
            if(ending_render_begin())break;
        }
        require(i<121u,2u);
    }
    for(i=0u;i<121u;++i){
        render_scene_probe_frame(1u);
        if(ending_render_release())break;
    }
    require(i<121u && scene_workspace_owner()==SCENE_NONE,3u);
    require(scene_workspace_guards_valid(),4u);
    stop(0x26500003ul,cycle);
}
