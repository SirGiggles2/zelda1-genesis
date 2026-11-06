#ifndef GAUNTLET_SAVE_H
#define GAUNTLET_SAVE_H
/* Ganon's Gauntlet run record (T-265 Task10). Two 448-byte images per file
 * in the audited reservation $1500..$1F7F (docs/audit/2026-11-02_T265_
 * save_capacity.md); explicit big-endian fields, length, sum and a commit
 * byte written last. The newest complete image wins; a failed load leaves
 * the caller's buffer untouched. Never touches ordinary quest records. */
#define GG_SAVE_BODY 412u   /* serialized run + inventory + room flags */
unsigned char gg_save_store(unsigned char slot, const unsigned char *body);
unsigned char gg_save_load(unsigned char slot, unsigned char *body);
unsigned char gg_save_exists(unsigned char slot);
void gg_save_erase(unsigned char slot);
#endif
