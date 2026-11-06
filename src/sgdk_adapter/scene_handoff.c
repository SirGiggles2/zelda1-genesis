/* T-265 scene boundary only. No future payload reads and correct presentation
 * are separate predicates. This conservatively requires old publication idle
 * as well as an exact span scan. No gameplay frame scheduling is changed. */
#include <genesis.h>
#include "../abi/render_abi.h"
#include "frame_pipeline.h"
static unsigned short s_start;
static unsigned char s_phase,s_ignore;

void render_scene_handoff_boot_init(void)
{ s_start=0u;s_phase=0u;s_ignore=0u; }

void render_scene_handoff_vblank(void)
{
    unsigned short elapsed=(unsigned short)((unsigned short)vtimer-s_start);
    if((s_phase&3u)!=1u ||(s_phase&4u) ||!elapsed)return;
    if(elapsed>=120u){DMA_setIgnoreOverCapacity(s_ignore);s_phase=2u;return;}
    if(!DMA_getQueueSize() && !frame_pipeline_pending() && render_present_idle()){
        s_phase|=4u;DMA_setIgnoreOverCapacity(s_ignore);
    }
}

static unsigned char overlaps(const DMAOpInfo *op,unsigned long base,unsigned short bytes)
{
    unsigned long from=(((op->regAddrHAddrL>>16)&0x7fu)<<17)
        |(((op->regAddrMStep>>16)&255u)<<9)|((op->regAddrHAddrL&255u)<<1);
    unsigned long words=(op->regLenL&255u)|((op->regLenH&255u)<<8);
    unsigned long lo,hi,start,end;
    if(from<0xe00000ul)return 0u; /* ROM source cannot alias this RAM payload. */
    if(!words)words=65536ul; /* VDP length encoding: zero is65536 words. */
    if(words>=32768ul)return 1u; /* covers the full64KB mirrored RAM window */
    lo=from&65535ul;hi=lo+words*2ul;
    start=base&65535ul;end=start+bytes;
    return (unsigned char)((lo<end && hi>start)
        ||(hi>65536ul && hi-65536ul>start));
}

unsigned short render_scene_source_overlaps(const void *base,unsigned short bytes)
{
    unsigned short sr=SYS_getInterruptMaskLevel(),i,n,result=0u;
    SYS_setInterruptMaskLevel(7u);
    n=DMA_getQueueSize();
    for(i=0u;i<n;++i)if(overlaps(&dmaQueues[i],(unsigned long)base,bytes))++result;
    /* Committed pipeline RAM operations already reference its private arena,
     * above the heap wall. Failed commits leave their sources in dmaQueues.
     * Adapter scalar deferrals copy values, not pointers into this payload. */
    SYS_setInterruptMaskLevel(sr);
    return result;
}

unsigned char render_scene_handoff_begin(const void *base,unsigned short bytes)
{
    if(!base || bytes!=6144u || s_phase || SYS_isInVInt()
       ||SYS_getInterruptMaskLevel()>=6u)return 0u;
    s_start=(unsigned short)vtimer;
    s_ignore=DMA_getIgnoreOverCapacity();
    /* At a scene boundary required old publications must not be discarded.
     * Drain all admitted operations at the existing next VBlank, even if that
     * one transition frame overruns. Restore normal policy after handover. */
    DMA_setIgnoreOverCapacity(FALSE);
    s_phase=1u;
    return 1u;
}

RenderHandoffResult render_scene_handoff_poll(const void *base,unsigned short bytes)
{
    unsigned short elapsed=(unsigned short)((unsigned short)vtimer-s_start);
    if((s_phase&3u)!=1u)return RENDER_HANDOFF_FAILED;
    if(!base ||bytes!=6144u ||(elapsed>=120u && !(s_phase&4u))){
        DMA_setIgnoreOverCapacity(s_ignore);s_phase=2u;return RENDER_HANDOFF_FAILED;
    }
    if(!elapsed ||SYS_getInterruptMaskLevel()>=6u ||SYS_isInVInt())return RENDER_HANDOFF_BUSY;
    if(render_scene_source_overlaps(base,bytes)){
        /* A reader introduced after the old frame drained violates the frozen
         * producer contract. Retain ownership and fail; never poll forever. */
        if(s_phase&4u){DMA_setIgnoreOverCapacity(s_ignore);s_phase=2u;return RENDER_HANDOFF_FAILED;}
        return RENDER_HANDOFF_BUSY;
    }
    /* Receipt refers to the old scene boundary, not unrelated uploads the
     * current tick may already have queued before this poll. */
    if(!(s_phase&4u))return RENDER_HANDOFF_BUSY;
    DMA_setIgnoreOverCapacity(s_ignore);s_phase=0u;
    return RENDER_HANDOFF_READY;
}
