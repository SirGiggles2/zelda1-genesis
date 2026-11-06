#ifndef AUDIO_REQUESTS_H
#define AUDIO_REQUESTS_H

/* NES sound-request cells consumed like the NES sound engine (Z_00.asm
 * DriveSample / DriveEffect): SampleRequest $0601 -> DMC sample,
 * EffectRequest $0603 -> noise-channel effect. Call once per frame. */
void audio_requests_consume(void);

/* SilenceAllSound's tune-state reset boundary. Clear native repeats and
 * stop their PCM owners, preserving a newer sample on a shared channel. */
void audio_requests_silence_tunes(void);

/* T-315 Remix: request the Master Sword reveal fanfare. Call once when the
 * sword reveal starts. The next audio_requests_consume() starts the song
 * (after the frame's NES tune requests, so a same-frame silence cannot cut
 * it); it plays once (~14 s) and the area music that was playing resumes
 * afterwards. Original profile: no effect. */
void audio_request_master_sword_song(void);

#endif
