#ifndef ENGINE_FRAME_QUEUE_H
#define ENGINE_FRAME_QUEUE_H

#include <stdbool.h>
#include <stdint.h>

// Destroys the frame queue's queues (docs/ENGINE.md), giving back the memory
// a heavy scene grew them to: each keeps the largest frame it has recorded.
// Waits for the RSP and RDP, which also runs every engine_call_after_rdp()
// call made before it (the scene's freed sprites and surfaces go back to the
// heap here, before the next scene loads). Not while a frame records. The
// scene manager calls it when it switches to another scene.
void engine_frame_queue_release(void);

// For checks of what the RDP may still read (debug code; texture.c, D43).
// engine_frame_serial(): the frames handed to the RSP so far, plus the one
// being recorded. engine_frames_ran(serial): whether the RSP has run every
// frame up to that one (the RDP may still be drawing the last). Frames drawn
// with the queue off (engine_set_frame_queue(false)) are not counted.
uint32_t engine_frame_serial(void);
bool     engine_frames_ran(uint32_t serial);

// Whether a frame is being recorded into the frame queue now (scene draw and
// overlay code runs then). Calls that build rspq blocks or wait for the RSP
// (rspq_wait, a font or sprite upload block) assert while it records: loaders
// check this and refuse (text_load_font)
bool     engine_frame_recording(void);

// The same two values, read inline, for optional modules (src/model/, the
// Tiny3D module; Phase 4 T1): a module that calls the functions above links
// them into a game that otherwise never does, and each such function moves
// every function linked after it (docs/RENDER_PATHS.md, section 8). Read the
// state only through these; engine.c alone writes it.
extern uint32_t engine_frames_submitted;        // frames handed to the RSP so far
extern bool     engine_frame_recording_flag;    // a frame records into the queue now
static inline uint32_t engine_frame_serial_inline(void) {
    return engine_frames_submitted + (engine_frame_recording_flag ? 1u : 0u);
}
static inline bool engine_frame_recording_inline(void) { return engine_frame_recording_flag; }

#endif
