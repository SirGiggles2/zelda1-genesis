/* T-260: ordered recipes from docs/plans/T260-item-combos.xlsx.
 * NES source: WieldArrow/WieldBomb, reusable inventory owners.
 * Drained C: existing item owners. Coverage: PARTIAL combinations.
 * Stance: EXTEND, retaining the original resolver and two approved recipes. */
#include "combo_recipes.h"
#include "combo_effects.h"
#include "arrow.h"
#include "bomb.h"
#include "../../abi/platform_abi.h"
#include "../../state/inventory.h"
#include "../../state/game_profile.h"

static const unsigned char slots[5]={0u,1u,2u,4u,8u};
static const unsigned char recipes[5][5]={
 {0,COMBO_BOOM_BOMB,COMBO_BOOM_ARROW,COMBO_BOOM_FIRE,COMBO_BOOM_PIERCE},
 {COMBO_FREEZE_BOMB,0,COMBO_ARROW_BURST,COMBO_FIRE_BOMB,COMBO_FLYING_BOMB},
 {COMBO_FREEZE_ARROW,COMBO_BOMB_ARROW,0,COMBO_FIRE_ARROW,COMBO_PIERCE_ARROW},
 {COMBO_FREEZE_FIRE,COMBO_CHAIN_FIRE,COMBO_FAST_FIRE,0,COMBO_MAGIC_FIRE},
 {COMBO_REMOTE_BOOM,COMBO_REMOTE_BOMB,COMBO_REMOTE_ARROW,COMBO_REMOTE_FIRE,0}
};

combo_kind_t combo_recipe_lookup(unsigned char b_slot,unsigned char c_slot)
{
 unsigned char b,c;
 if(!game_profile_is_remix())return COMBO_NONE;
 for(b=0;b<5u;b++)if(slots[b]==b_slot)break;
 for(c=0;c<5u;c++)if(slots[c]==c_slot)break;
 return b<5u&&c<5u?(combo_kind_t)recipes[b][c]:COMBO_NONE;
}
static unsigned char owned(unsigned char slot)
{
 switch(slot){
 case COMBO_SLOT_ARROW:return F_ram_0659_N!=0u;
 case COMBO_SLOT_BOOMERANG:return (unsigned char)((F_NES_INV_BOOMERANG_N|F_ram_0675_N)!=0u);
 case COMBO_SLOT_CANDLE:return F_ram_065B_N!=0u;
 case COMBO_SLOT_ROD:return F_NES_INV_WAND_N!=0u;
 default:return 1u;
 }
}
combo_result_t combo_recipe_try(unsigned char player,unsigned char b,unsigned char c)
{
 const combo_kind_t kind=combo_recipe_lookup(b,c);
 const unsigned char arrow=(unsigned char)(b==COMBO_SLOT_ARROW||c==COMBO_SLOT_ARROW);
 const unsigned char bomb=(unsigned char)(b==COMBO_SLOT_BOMBS||c==COMBO_SLOT_BOMBS);
 combo_result_t result=COMBO_OK;
 if(kind==COMBO_NONE)return COMBO_NO_RECIPE;
 if(player>=4u)result=COMBO_BUSY;
 else if(!owned(b)||!owned(c))result=COMBO_NOT_OWNED;
 else if(arrow&&!F_ram_065A_N)result=COMBO_NO_BOW;
 else if(arrow&&!F_ram_0677_R)result=COMBO_NO_ARROW;
 else if(bomb&&!F_ram_0658_N)result=COMBO_NO_BOMB;
 else if(kind==COMBO_BOMB_ARROW && (F_ram_00AC_O(18u)||roomrom_arrow_active()||roomrom_arrow_explosive_live(player)||COMBO_RAM->blast_slot[player]))result=COMBO_BUSY;
 else if(kind==COMBO_ARROW_BURST&&combo_burst_live())result=COMBO_BUSY;
 else if((kind==COMBO_BOMB_ARROW||kind==COMBO_ARROW_BURST)&&!roomrom_bomb_slot_free())result=COMBO_BUSY;
 else if(kind!=COMBO_BOMB_ARROW&&kind!=COMBO_ARROW_BURST)result=combo_effect_check(player,kind);
 if(result!=COMBO_OK){F_ram_0604_N=COMBO_ERROR_TUNE0;return result;}
 if(kind==COMBO_BOMB_ARROW)roomrom_arrow_fire_explosive(player);
 else if(kind==COMBO_ARROW_BURST)combo_arrow_burst_place(player);
 else if(!combo_effect_spawn(player,kind)){F_ram_0604_N=COMBO_ERROR_TUNE0;return COMBO_BUSY;}
 if(arrow)--F_ram_0677_R;
 if(bomb){--F_ram_0658_N;g_inventory.bombs=F_ram_0658_N;}
 if(arrow||bomb)inventory_hud_mark_dirty();
 return COMBO_OK;
}
