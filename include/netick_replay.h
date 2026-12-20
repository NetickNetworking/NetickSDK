/* Netick replay files: an OPTIONAL layer that keeps frame streams as files. A writer turns recorded frames
   into the bytes of a replay file; a reader turns them back into frames, from anywhere in the file. Recording,
   clips and playback are built on the frame-stream API in netick.h. To leave this layer out, build the core
   without nk_replay.cpp and nk_deflate_*.c.

   Sans-I/O, like the rest of the core: a writer hands out the bytes to store, and a reader asks for the bytes
   it needs. Storage (disk, cloud, memory) and the threads that read and write it belong to the integration.
   Compression is built in. Writers and readers touch no world: each takes one call at a time, on any thread. */
#ifndef NETICK_REPLAY_H
#define NETICK_REPLAY_H

#include "netick.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Ids, as NkWorldId: a destroyed object's id fails safely, and a zeroed id names none. */
typedef struct NkReplayWriterId { uint64_t Value; } NkReplayWriterId;
typedef struct NkReplayReaderId { uint64_t Value; } NkReplayReaderId;

/* How many writers, and how many readers, exist at once. */
#ifndef NK_MAX_REPLAY_OBJECTS
#define NK_MAX_REPLAY_OBJECTS 1024
#endif

/* The longest game version a recording stores, in bytes. */
#define NK_REPLAY_MAX_VERSION_BYTES 1024

/* What describes a recording. The file also stores the sizes of the recorded world's NkConfig, so a player
   can make a world that holds it. */
typedef struct NkReplayDesc {
    uint64_t       ContentFingerprint;  /* identifies what the game can spawn; players compare it */
    const uint8_t* GameVersion;         /* UTF-8; at most NK_REPLAY_MAX_VERSION_BYTES */
    const uint8_t* Metadata;            /* the application's own bytes describing the recording */
    float          TickRate;            /* recorded ticks per second; must be positive */
    int32_t        GameVersionBytes;
    int32_t        MetadataBytes;
    int32_t        Compress;            /* compress the frames */
    int32_t        BlockBytes;          /* compressed: frames gathered before each compression; a seek reads and
                                           expands one such block. <=0: 256 KB */
    uint32_t       StartTick;           /* playback starts here; the frames before it only build up to it (a
                                           clip cut from a keyframe). An earlier tick, or 0: the first frame */
    NkAllocator    Allocator;           /* zeroed: the C runtime */
} NkReplayDesc;

/* What a recording holds. The pointers stay valid while the reader that filled it lives. */
typedef struct NkReplayInfo {
    uint64_t       StateBlockBytes;     /* the recorded world's sizes */
    uint64_t       ContentFingerprint;
    const uint8_t* GameVersion;
    const uint8_t* Metadata;
    float          TickRate;
    uint32_t       StartTick;           /* playback starts here: at or after the first frame */
    uint32_t       LastTick;
    int32_t        FrameCount;
    int32_t        LongestKeyframeRun;  /* the most frames from one keyframe to the next; 0 for infoOnly */
    int32_t        MaxEntities;
    int32_t        MaxPeers;
    int32_t        MaxGroups;
    int32_t        GameVersionBytes;
    int32_t        MetadataBytes;
    int32_t        Compressed;
    int32_t        Complete;            /* its writer was closed; a file cut short plays to its last whole frame */
} NkReplayInfo;

/* ---- writer ---------------------------------------------------------------------------------- */
/* Write each recorded frame (NkFrameStreamLastFrame), append every byte NkReplayWriterPop hands out to the
   file in order, and close it: the file then ends with an index, so a reader seeks without walking it. A file
   cut short (a crash) still plays to its last whole frame. A recording held in memory (a clip) is a file too. */

/* `config`: the recorded world's. A zeroed id for a missing or invalid desc, when memory runs out, or when
   too many writers exist. The file's first bytes are ready to pop at once. */
NK_API NkReplayWriterId NkReplayWriterCreate(const NkConfig* config, const NkReplayDesc* desc);
NK_API void NkReplayWriterDestroy(NkReplayWriterId writer);
NK_API bool NkReplayWriterIsValid(NkReplayWriterId writer);
/* Add the frame recorded at `tick`. Ticks must not decrease and the first frame must be a keyframe. False
   when it was not added: closed, refused, or out of memory. */
NK_API bool NkReplayWriterWrite(NkReplayWriterId writer, const uint8_t* frame, int32_t length, uint32_t tick, bool isKeyframe);
/* Finish the file. What is left, and the index, are then ready to pop. Writing ends here. */
NK_API void NkReplayWriterClose(NkReplayWriterId writer);
/* The next bytes to append to the file, valid until the next call on this writer. False when none are ready;
   frames gather until a block is complete. */
NK_API bool NkReplayWriterPop(NkReplayWriterId writer, const uint8_t** outBytes, int32_t* outLength);

/* ---- reader ---------------------------------------------------------------------------------- */
/* Reads a replay file of `fileBytes` bytes without holding it: the index of its frames, and the bytes around
   the frames being taken, a little ahead. It names the bytes it needs (NkReplayReaderNeed); the integration
   reads them, on any thread, and supplies them (NkReplayReaderSupply). */

typedef enum NkReplayReaderStatus {
    NK_REPLAY_READER_OPENING = 0,       /* reading what the file holds: supply what it needs */
    NK_REPLAY_READER_READY   = 1,
    NK_REPLAY_READER_INVALID = 2        /* not a recording, or not one this version reads */
} NkReplayReaderStatus;

/* infoOnly: read only what NkReplayReaderInfo reports, a few small reads however long the file; such a reader
   takes no frames. NULL allocator: the C runtime. A zeroed id when memory runs out or too many readers exist. */
NK_API NkReplayReaderId NkReplayReaderCreate(int64_t fileBytes, bool infoOnly, const NkAllocator* allocator);
NK_API void NkReplayReaderDestroy(NkReplayReaderId reader);
NK_API bool NkReplayReaderIsValid(NkReplayReaderId reader);
NK_API NkReplayReaderStatus NkReplayReaderGetStatus(NkReplayReaderId reader);
/* The bytes it needs next: `*outLength` bytes of the file from `*outOffset`. It asks again until they are
   supplied, and asks for something else once what it needs changes. False when it needs nothing now. */
NK_API bool NkReplayReaderNeed(NkReplayReaderId reader, int64_t* outOffset, int32_t* outLength);
/* Bytes read from the file at `offset`: what Need asked for, or the start of it. False, and ignored, when it
   is not what the reader needs now (a request it has since dropped). */
NK_API bool NkReplayReaderSupply(NkReplayReaderId reader, int64_t offset, const uint8_t* bytes, int32_t length);
/* What the file holds; false until READY. */
NK_API bool NkReplayReaderInfo(NkReplayReaderId reader, NkReplayInfo* outInfo);
/* The latest frame at or before `tick`, or -1. */
NK_API int32_t NkReplayReaderFrameAt(NkReplayReaderId reader, uint32_t tick);
/* The keyframe `frame` decodes from. */
NK_API int32_t NkReplayReaderKeyframeOf(NkReplayReaderId reader, int32_t frame);
/* Frames will be taken from `frame` on: the reader reads ahead from there. */
NK_API void NkReplayReaderReadFrom(NkReplayReaderId reader, int32_t frame);
/* The bytes and tick of `frame`, valid until the next call on this reader: append them to a frame stream to
   play them. Returns 1, 0 when its bytes have not been supplied yet (supply what Need asks, then take again),
   or -1 when the file does not hold it whole and undamaged. */
NK_API int32_t NkReplayReaderTake(NkReplayReaderId reader, int32_t frame, const uint8_t** outBytes, int32_t* outLength, uint32_t* outTick);

#ifdef __cplusplus
}
#endif

#endif /* NETICK_REPLAY_H */
