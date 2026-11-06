#include <genesis.h>
#include "../abi/render_abi.h"
#include "../abi/scene_probe_abi.h"

void render_scene_probe_frame(unsigned char publish)
{
    render_wait_vblank();
    if(publish){SYS_doVBlankProcessEx(IMMEDIATELY);render_plane_defer_flush();}
}
unsigned short render_scene_probe_queue(const void *base)
{
    unsigned short i,n=DMA_getMaxQueueSize(),old=DMA_getMaxTransferSize();
    if(!n ||n>192u ||DMA_getQueueSize())return 0u;
    DMA_setMaxTransferSize(16u);DMA_setIgnoreOverCapacity(TRUE);
    for(i=0u;i<=n;++i){
        unsigned char ok=DMA_queueDmaFast(DMA_VRAM,(void *)((const unsigned char *)base+i*32u),
            (unsigned short)(0xa000u+i*32u),16u,2u);
        if(i<n && (ok ||DMA_getQueueSize()!=i+1u)){DMA_setMaxTransferSize(old);return 0u;}
        if(i==n && (ok ||DMA_getQueueSize()!=n)){DMA_setMaxTransferSize(old);return 0u;}
    }
    DMA_setMaxTransferSize(old);
    return n;
}
unsigned char render_scene_probe_publications(unsigned short count)
{
    unsigned short i,j,words[16];
    for(i=0u;i<count;++i){
        render_vram_read_run((unsigned short)(0xa000u+i*32u),words,16u);
        for(j=0u;j<16u;++j){
            unsigned short k=(unsigned short)(i*32u+j*2u);
            unsigned short expected=(unsigned short)(((unsigned short)((k*37u+0x53u)&255u)<<8)
                |(((k+1u)*37u+0x53u)&255u));
            if(words[j]!=expected)return 0u;
        }
    }
    return 1u;
}
