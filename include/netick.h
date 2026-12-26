/* Netick replication core public C API. Instance-based, sans-I/O, callback-free, and globally
   change-detected at each step. Documented capacity failures return sentinel values. Programmer
   errors may assert in debug builds; validate handles before dependent calls.

   Conventions: yes/no parameters and results are bool, flags inside structs are int32_t (0 or 1),
   output parameters are named out*, a Poll function consumes what it returns and a Next function
   walks with a caller-owned cursor without consuming. */
#ifndef NETICK_H
#define NETICK_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#if defined(NK_BUILD_SHARED) && defined(_WIN32)
#define NK_API __declspec(dllexport)
#elif defined(NK_BUILD_SHARED) && defined(__GNUC__)
#define NK_API __attribute__((visibility("default")))
#else
#define NK_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- versions ---------------------------------------------------------------------------------- */

/* Bump for any public ABI break. Bindings compare this with NkVersion() before struct access. */
#define NK_ABI_VERSION 109u
/* Bump when builds can no longer exchange replication packets. */
#define NK_PROTOCOL_VERSION 29u

NK_API uint32_t NkVersion(void);
NK_API uint32_t NkProtocolVersion(void);

/* Called just before a failed internal check ends the process, with what failed and where, so a
   host that hides the process's error output can report it. One per process; NULL clears it.
   Builds made with NDEBUG carry no such checks. */
typedef void (*NkAssertHandler)(const char* message, const char* file, int32_t line);
NK_API void NkSetAssertHandler(NkAssertHandler handler);

/* ---- handles and host hooks -------------------------------------------------------------------- */

/* Handles (worlds, entities, frame streams, replay writers and readers) hold one 64-bit Value: a slot
   in the low 32 bits and the slot's generation in the high 32. A single field, so every language and C
   ABI passes a handle the same way. */
#define NK_ID_INDEX(id)      ((uint32_t)(id).Value)
#define NK_ID_GENERATION(id) ((uint32_t)((id).Value >> 32))

/* World handle: a slot and the generation the slot had when the world was created. Once the world
   is destroyed its id stays invalid, and a call made with it fails as it would for a missing world.
   Generations start at 1, so a zeroed id names no world. At most NK_MAX_WORLDS worlds exist at once. */
typedef struct NkWorldId {
    uint64_t Value;
} NkWorldId;

#ifndef NK_MAX_WORLDS
#define NK_MAX_WORLDS 4096
#endif

/* Threads. A world takes one call at a time, except that its read-only queries may run on several
   threads at once while no other call on that world runs: NkWorldIsValid, NkWorldTick,
   NkWorldGetError, NkWorldClock, NkWorldMemoryInfo, NkWorldStateBlockCount, NkWorldCopyStateBlock,
   NkEntityIsValid, NkEntityIsReadable, NkEntityIsStateOwner, NkEntityIsEnabled, NkEntityIsPredictedSpawn,
   NkEntityGroup, NkEntityStateOwner, NkEntityInputOwner, NkEntityStateBytes, NkEntityInputOwnerOnlyBytes,
   NkEntityStateOwnerOnlyBytes, NkEntityType, NkEntityNetId, NkEntityFind, NkEntityState, NkEntityStateLocation, NkEntityRemoteState, NkEntityRecvTick,
   NkEntityArrivedInFirstTick, NkEntityRenderTick, NkEntitySample, NkEntityInterpolate,
   NkEntitySyncDivisor, NkEntityNarrowphaseInterest, NkInputFetch, NkInputRowBytes,
   NkConnectionIsValid, NkConnectionTick, NkConnectionInterpolate, NkConnectionStats, NkConnectionQueueInfo,
   NkConnectionKickReason, NkConnectionIsRelay, NkConnectionGroupInterest,
   NkFrameUserData. Different worlds are independent, and NkWorldCreate and NkWorldDestroy may run
   on any thread. Entity state is plain memory: threads may write different entities' state at
   once while no call runs on its world. */

/* Local entity handle. Its generation distinguishes successive uses of a slot; handles belong to one
   world. */
typedef struct NkEntityId {
    uint64_t Value;
} NkEntityId;

/* Network identity, identical on every peer and stable across interest-group and state-ownership
   changes. */
typedef struct NkNetId {
    uint32_t BirthPeer;    /* the peer that created the entity: its immutable identity namespace. The
                              current state owner is NkEntityStateOwner. */
    uint32_t LocalIndex;   /* birth-peer entity number; zero is reserved */
    uint32_t Generation;   /* bumped whenever that birth-namespace slot is reused */
} NkNetId;

/* Opaque local connection handle. Never use it as an array index or truncate it to 32 bits. */
typedef int64_t NkConnId;
#define NK_INVALID_CONN ((NkConnId)-1)

/* "No tick": returned where a tick has not been reached or received yet. */
#define NK_TICK_NONE 0xFFFFFFFFu

/* Injected backing allocator. Leave zeroed to use the C runtime. Alloc must return memory aligned to
   at least 8 bytes, as malloc does. */
typedef struct NkAllocator {
    void* (*Alloc)(void* user, size_t size);
    void  (*Release)(void* user, void* ptr);
    void*   User;
} NkAllocator;

/* Run the supplied work over [start, end). Dispatch ranges must not overlap. */
typedef void (*NkJobFn)(void* context, int32_t start, int32_t end);

/* Optional host-owned fork/join jobs. Dispatch must complete every range before returning, and
   workers must not re-enter Netick. A zeroed system runs ranges inline. */
typedef struct NkJobSystem {
    void  (*Dispatch)(void* user, NkJobFn job, void* context, int32_t count);
    void*   User;
} NkJobSystem;

/* ---- configuration ----------------------------------------------------------------------------- */

/* MaxPeers, MaxGroups, MaxEntities and every field marked as shared set fixed wire widths or wire
   behaviour and must match on every peer; the rest is local tuning. */
typedef struct NkConfig {
    uint32_t    LocalPeer;                  /* this peer's id (0 = server in hub modes) */
    uint32_t    LocalEpoch;                 /* arbiter-supplied slot occupancy epoch; increment on reuse and
                                               preserve across reconnect, with zero reserved for first occupancy */
    uint64_t    ApplicationProtocol;        /* game/schema fingerprint; every peer must match */
    int32_t     MaxPeers;                   /* size of the peer namespace; shared */
    int32_t     MaxEntities;                /* per-peer namespace size; shared */
    int32_t     MaxConnections;             /* local */
    int32_t     MtuBytes;                   /* per-tick datagram budget */
    size_t      StateBlockBytes;            /* state allocation block in bytes; one entity's state must fit in
                                               one, and NkWorldCreate raises it as the capacities require;
                                               shared */
    size_t      MetaBlockBytes;             /* metadata allocation growth increment in bytes */
    int32_t     MaxSnapshots;               /* retained snapshot capacity; at least 2 */
    int32_t     MaxPacketRecords;           /* how long, in ticks, a delayed packet confirmation stays usable.
                                               Scale with tick rate * RTT. */
    int32_t     LossWindowTicks;            /* loss-measurement window (NkConnStats), in ticks */
    int32_t     DeltaEncoding;              /* 1 (default) = changed state relative to what the receiver has;
                                               0 = absolute values */
    int32_t     ExtraCompression;           /* with DeltaEncoding: smaller updates for large entities at some
                                               serialization cost. On by default; shared. */
    int32_t     Relay;                      /* 1 = hub node: apply and republish proxies */
    int32_t     AcceptRemoteEntities;       /* 1 (default) = symmetric authoring; 0 restricts peers to allowlisted
                                               types in their own namespace and to entities they are state owner of */
    int32_t     StateOwnershipRequests;     /* NkStateOwnershipRequests: how this world, as state owner, answers
                                               requests (default GRANT); NkWorldSetStateOwnershipRequests
                                               overrides it per type */
    int32_t     StateOwnershipRequestTicks; /* a pending state-ownership request lapses after this many ticks
                                               without a takeover (default 60); scale with TickRate */
    int32_t     MaxGroups;                  /* interest-group capacity; group zero is global; shared */
    int32_t     MaxRemoteGroupsPerPeer;     /* local proxy-directory budget under the accept gate;
                                               <=0 defaults to MaxGroups, overflow kicks unauthorized */
    int32_t     SyncDivisors;               /* enable per-entity/peer divisor control; shared. Disabled APIs
                                               are no-ops with no wire overhead. */
    int32_t     Interpolation;              /* enable interpolation */
    int32_t     RetainRemoteState;          /* retain authoritative state for prediction, independently of
                                               encoding and rendering */
    int32_t     MaxStateBytesPerTick;       /* maximum state payload bytes sent per tick (split across MtuBytes
                                               datagrams); <=0 defaults to one datagram */
    int32_t     ReliableBufferBytes;        /* bytes each reliable channel of a connection may hold until the peer
                                               acknowledges them, sent or waiting, and bytes of received messages a
                                               connection may hold until polled; a send past it would block.
                                               <=0 selects 256 KB; never less than the largest message */
    int32_t     ReliableMaxMsgBytes;        /* max bytes in one application message */
    int32_t     MaxReliableFragmentsPerTick; /* the reliable channel's paced per-tick fragment budget; sizes a
                                               wire field, so shared */
    int32_t     ReliableChannels;           /* independent ordered channels; lower indices have priority; shared */
    int32_t     ReliableResendTicks;        /* shortest wait, in ticks, before an unacknowledged fragment is resent
                                               when no loss shows sooner; a slower connection waits for its
                                               measured RTT */
    int32_t     ReliableStateOverflow;      /* use reliable delivery to assist large state backlogs */
    int32_t     PoolChunkBytes;             /* small-object pool backing chunk size */
    int32_t     MultiThreading;             /* enable Jobs; active workers require a thread-safe allocator
                                               because connection buffers may grow */
    int32_t     TickRate;                   /* ticks per second (default 60), used to convert render and
                                               simulation-clock frame time */
    float       DivisorCatchupSeconds;      /* local duration (default 0.05 s) for removing obsolete proxy delay
                                               after an immediately applied denser cadence */
    float       ExtraInterpolationDelay;    /* local seconds (default 0) added to the adaptive remote playback
                                               delay, for a steadier picture over a poor connection */
    float       MaxInterpolationDelay;      /* local seconds (default 0: no cap) the remote playback delay may
                                               reach, ExtraInterpolationDelay included: less delay for choppier
                                               playback under jitter. Never below the time between arrivals. */
    int32_t     ClockMaxStepsPerFrame;      /* catch-up cap (default 8); excess banked ticks are dropped and
                                               reported through NkClock.Clamped */
    int32_t     MaxPendingEvents;           /* local queued-event limit; <=0 selects 65536 */
    uint64_t    MaxEventStateBytes;         /* local retained callback-state budget; 0 selects 64 MiB */
    NkAllocator Allocator;
    NkJobSystem Jobs;                       /* host threading hook (see NkJobSystem); zeroed = serial */
} NkConfig;

/* Fills `out` with the defaults; start every configuration from them. */
NK_API void NkConfigDefault(NkConfig* out);

/* Validate a configuration without creating a world. Returns NULL when valid, otherwise a static
   diagnostic string. NkWorldCreate performs the same validation. */
NK_API const char* NkConfigValidate(const NkConfig* config);

/* Fixed, endian-stable transport preflight. Exchange this descriptor before adding a connection; it
   detects incompatible core protocols, wire settings, and game schemas. */
#define NK_COMPATIBILITY_BYTES 32
typedef enum NkCompatibilityResult {
    NK_COMPATIBILITY_OK                   = 0,
    NK_COMPATIBILITY_INVALID              = 1,
    NK_COMPATIBILITY_PROTOCOL_MISMATCH    = 2,
    NK_COMPATIBILITY_CONFIG_MISMATCH      = 3,
    NK_COMPATIBILITY_APPLICATION_MISMATCH = 4
} NkCompatibilityResult;

NK_API int32_t NkCompatibilityBytes(void);
NK_API bool NkWorldWriteCompatibility(NkWorldId world, uint8_t* out, int32_t capacity);
NK_API NkCompatibilityResult NkWorldValidateCompatibility(NkWorldId world, const uint8_t* data, int32_t length);
NK_API const char* NkCompatibilityResultString(NkCompatibilityResult result);

/* A member that takes its session's settings from the session (NkConfigReadSessionConfig) greets
   before it has a world: the preflight descriptor holds the protocol and application only. Never admit
   a connection on a preflight alone; exchange full descriptors once both worlds exist. */
NK_API bool NkCompatibilityWritePreflight(uint64_t applicationProtocol, uint8_t* out, int32_t capacity);
NK_API NkCompatibilityResult NkWorldValidatePreflight(NkWorldId world, const uint8_t* data, int32_t length);

/* Session settings: the configuration every member of a session must share (peer, entity and group
   capacities, MTU, encodings, reliable geometry, tick rate, state block size), as endian-stable bytes. A session host
   writes its own; a joining member reads them over its local configuration, keeping every other
   field, and false leaves the configuration unchanged (malformed, another protocol, or values
   NkConfigValidate refuses). */
#define NK_SESSION_CONFIG_BYTES 68
NK_API int32_t NkSessionConfigBytes(void);
NK_API bool NkWorldWriteSessionConfig(NkWorldId world, uint8_t* out, int32_t capacity);
NK_API bool NkConfigReadSessionConfig(NkConfig* config, const uint8_t* data, int32_t length);

/* ---- world ------------------------------------------------------------------------------------- */

/* A zeroed id when the configuration is invalid, memory runs out, or NK_MAX_WORLDS worlds exist. */
NK_API NkWorldId NkWorldCreate(const NkConfig* config);
NK_API void NkWorldDestroy(NkWorldId world);
/* True from NkWorldCreate until NkWorldDestroy. */
NK_API bool NkWorldIsValid(NkWorldId world);

/* Sticky fatal world errors. On failure, stop using the world except to inspect diagnostics, end
   outstanding event batches, and destroy it. Lifecycle events are never silently lost. */
typedef enum NkWorldError {
    NK_WORLD_OK                = 0,
    NK_WORLD_EVENT_LIMIT       = 1,
    NK_WORLD_EVENT_STATE_LIMIT = 2
} NkWorldError;
NK_API NkWorldError NkWorldGetError(NkWorldId world);

/* Replication tick advanced by NkWorldStep; not an application simulation/resimulation tick. */
NK_API uint32_t NkWorldTick(NkWorldId world);
/* Advanced/test starting-tick seed. Call immediately after creation and before step/receive, or
   later only while the world has no connections, as a host-migration successor moving onto its old
   host's timeline does; snapshot and clock timelines key off it. */
NK_API void NkWorldSetTick(NkWorldId world, uint32_t tick);

/* This peer's time per tick in seconds, measured by the application around all of its work for a
   tick. Every state frame sent from now on carries it to the remote (NkConnStats.RemoteTickSeconds). */
NK_API void NkWorldSetTickSeconds(NkWorldId world, float seconds);

/* Operational memory estimate. Category totals include dominant replication allocations, not
   transport memory or allocator overhead. This diagnostic query is not intended for hot loops. */
typedef struct NkMemoryInfo {
    int32_t  Entities, StateOwned, Proxies, Connections;
    int32_t  PendingEvents, EventStateBlocks;
    uint64_t StateBytes, HistoryBytes, MetadataBytes;
    uint64_t EventQueueBytes, EventStateBytes, TotalBytes;
} NkMemoryInfo;
NK_API void NkWorldMemoryInfo(NkWorldId world, NkMemoryInfo* out);

/* The world's networked state as raw bytes, block by block, for saving, hashing or comparing what this
   peer holds. The layout is internal and differs between peers and sessions; NkEntityStateLocation
   finds an entity's state bytes in a copy made on this peer in this session.
   Returns the block count, -1 for an invalid world; `outBlockBytes` (optional) receives every block's size. */
NK_API int32_t NkWorldStateBlockCount(NkWorldId world, int64_t* outBlockBytes);
/* Returns block `index`'s byte size, or -1 past the last block; copies it into `out` when `capacity` holds it. */
NK_API int64_t NkWorldCopyStateBlock(NkWorldId world, int32_t index, uint8_t* out, int64_t capacity);

/* ---- entities ---------------------------------------------------------------------------------- */

/* Opaque deterministic identity for one predicted creation. Value zero is valid; a NULL pointer
   passed to NkEntityCreate means the ordinary, non-predicted-spawn path. */
typedef struct NkSpawnPredictionKey {
    uint64_t Value;
} NkSpawnPredictionKey;

/* Creating an entity makes this world its state owner. Group zero is global. A non-NULL
   predictionKey publishes the identity of this creation to interested peers; its tick is inferred
   from the upcoming replication step. Entity state size and relevancy are fixed at creation: model
   variable capacity with a fixed maximum or tail, or with additional entities.
   Relevancy: the state may end in inputOwnerOnlyBytes, then stateOwnerOnlyBytes; 0 and 0 make every
   byte shared. Input-owner-only bytes replicate only to the entity's input owner, and to a peer a
   state-ownership grant names while the grant is pending. State-owner-only bytes replicate only to
   that grantee, whole, before it takes state ownership; frame images, and so host-migration
   snapshots, carry them too. Every other peer keeps the last value it received. Both sizes are
   multiples of four that together fit the state; anything else fails the creation. */
NK_API NkEntityId NkEntityCreate(NkWorldId world, int32_t stateBytes, int32_t inputOwnerOnlyBytes, int32_t stateOwnerOnlyBytes,
                                 int32_t type, int32_t group, const NkSpawnPredictionKey* predictionKey);
/* Create the client's speculative half of an input-driven spawn. Resimulating the same (server,
   spawnTick, predictionKey) returns the existing entity. It has no wire identity or interest group
   until a matching authoritative birth arrives on `server`; a birth with another type, size or
   relevancy fails the prediction. */
NK_API NkEntityId NkEntityCreatePredicted(NkWorldId world, int32_t stateBytes, int32_t inputOwnerOnlyBytes, int32_t stateOwnerOnlyBytes,
                                          int32_t type, NkConnId server, uint32_t spawnTick, NkSpawnPredictionKey predictionKey);
/* Destroy an entity this world is the state owner of, or cancel a still-pending local predicted
   spawn. */
NK_API void NkEntityDestroy(NkWorldId world, NkEntityId entity);

/* Valid means alive. Readable also includes retained terminal state during event dispatch. */
NK_API bool NkEntityIsValid(NkWorldId world, NkEntityId entity);
NK_API bool NkEntityIsReadable(NkWorldId world, NkEntityId entity);
/* Speculative-spawn status, including the final value during rejection callbacks. */
NK_API bool NkEntityIsPredictedSpawn(NkWorldId world, NkEntityId entity);

/* State-owner-controlled replication pause. Identity and state allocation survive disabling. Peers
   retain inactive proxies; re-enable becomes observable with complete current state.
   Interest/divisor policy is preserved. A disabled entity can still be destroyed. Integrations should
   skip its gameplay work while disabled; validity and state access remain available. A peer without
   a complete initial state receives no spawn event until enabled state is ready. */
NK_API void NkEntitySetEnabled(NkWorldId world, NkEntityId entity, bool enabled);
NK_API bool NkEntityIsEnabled(NkWorldId world, NkEntityId entity);

NK_API int32_t NkEntityType(NkWorldId world, NkEntityId entity);
/* False, with a zeroed `out`, when the handle names no readable entity. */
NK_API bool NkEntityNetId(NkWorldId world, NkEntityId entity, NkNetId* out);
NK_API NkEntityId NkEntityFind(NkWorldId world, const NkNetId* netId);

/* Replicated payload capacity in bytes, fixed at creation and safe to cache for the identity's
   lifetime. Capacity is rounded up to four bytes; aligned layouts avoid padding bandwidth. */
NK_API int32_t NkEntityStateBytes(NkWorldId world, NkEntityId entity);
/* The state bytes, aligned to at least four bytes; the address is fixed for the entity's life. The
   state owner writes directly and NkWorldStep detects final-value changes. Proxies may be written for
   prediction; detect those once afterward with NkWorldDetectLocalWrites. NkEntityDestroy frees the
   state at once. A terminal event (despawned, predicted spawn rejected) keeps it at the same address
   until batch end or pop, though the id is already invalid; writes to it then are never synced. */
NK_API uint8_t* NkEntityState(NkWorldId world, NkEntityId entity);
/* Where those bytes sit in the world state: the NkWorldCopyStateBlock index and the byte offset in
   that block, both fixed for the entity's life. False, with -1s, for a handle that names no readable
   entity. */
NK_API bool NkEntityStateLocation(NkWorldId world, NkEntityId entity, int32_t* outBlock, int64_t* outOffset);

/* Input-owner-only bytes in the entity's state, as created; every peer learns them with the entity. 0 = none. */
NK_API int32_t NkEntityInputOwnerOnlyBytes(NkWorldId world, NkEntityId entity);
/* State-owner-only bytes at the end of the entity's state, as created; 0 = none. */
NK_API int32_t NkEntityStateOwnerOnlyBytes(NkWorldId world, NkEntityId entity);

/* ---- state owner and input owner --------------------------------------------------------------- */

/* State-ownership transfer preserves entity identity and state access. The current state owner
   authors the entity's state: author only while NkEntityIsValid and NkEntityIsStateOwner are both
   true; a state owner that grants a request stops authoring at once. */
NK_API bool NkEntityIsStateOwner(NkWorldId world, NkEntityId entity);
NK_API uint32_t NkEntityStateOwner(NkWorldId world, NkEntityId entity);

/* Request state ownership of a visible, enabled proxy with received state. Returns true when a
   request is pending, false when one cannot be made (including at MaxEntities: the request reserves
   the capacity its takeover needs, and while the state owner's last refusal of this peer, or a grant
   whose request lapsed, is still visible). A granting state owner stops authoring and the requester takes over from exactly its
   final state. A refused request ends with NK_EVENT_STATE_OWNERSHIP_REFUSED; one not taken over
   within cfg.StateOwnershipRequestTicks, or whose entity is disabled, ends with
   NK_EVENT_STATE_OWNERSHIP_REQUEST_LAPSED. Calling again while pending restarts its lifetime. */
NK_API bool NkEntityRequestStateOwnership(NkWorldId world, NkEntityId entity);

/* How a state owner answers requests, set per world (cfg.StateOwnershipRequests) and per type. */
typedef enum NkStateOwnershipRequests {
    NK_STATE_OWNERSHIP_REQUESTS_GRANT    = 0, /* default: grant the first request */
    NK_STATE_OWNERSHIP_REQUESTS_REFUSE   = 1, /* refuse every request */
    NK_STATE_OWNERSHIP_REQUESTS_EXPLICIT = 2, /* raise NK_EVENT_STATE_OWNERSHIP_REQUESTED once per request and
                                                 state ownership tenure; answer with Grant or Refuse */
} NkStateOwnershipRequests;

/* Answer a pending request from `peer` on an entity this world is the state owner of and is not
   handing off. Grant hands it off as an automatic grant would; Refuse ends the request on the
   requester. Both return false when there is nothing to answer, including after the other. */
NK_API bool NkEntityGrantStateOwnership(NkWorldId world, NkEntityId entity, uint32_t peer);
NK_API bool NkEntityRefuseStateOwnership(NkWorldId world, NkEntityId entity, uint32_t peer);

/* Input owner: the replicated id of the player driving the entity, independent of the state owner and
   of identity; -1 means none. Input data travels separately (NkInputCreate). */
NK_API int32_t NkEntityInputOwner(NkWorldId world, NkEntityId entity);
NK_API void NkEntitySetInputOwner(NkWorldId world, NkEntityId entity, int32_t peer);

/* Local per-type leave policy: what happens to an entity when its state owner or its input owner
   leaves. If both apply, destroy wins. Defaults: destroy on state-owner leave, keep on input-owner
   leave. */
typedef enum NkOnStateOwnerLeave {
    NK_ON_STATE_OWNER_LEAVE_DESTROY          = 0, /* default: despawn the entity */
    NK_ON_STATE_OWNER_LEAVE_TRANSFER_TO_HOST = 1, /* the session host claims it (world objects) */
} NkOnStateOwnerLeave;

typedef enum NkOnInputOwnerLeave {
    NK_ON_INPUT_OWNER_LEAVE_KEEP    = 0, /* default: clear the input owner, the entity lives */
    NK_ON_INPUT_OWNER_LEAVE_DESTROY = 1, /* despawn the entity (player avatars) */
} NkOnInputOwnerLeave;

NK_API void NkWorldRegisterLeavePolicy(NkWorldId world, int32_t type, NkOnStateOwnerLeave onStateOwnerLeave, NkOnInputOwnerLeave onInputOwnerLeave);

/* Departed-peer sweep: fences the departed occupancy, releases handoffs to it, and applies both leave
   policies. Run it on every survivor that knew the peer. Pass NK_PEER_LEAVE_ADOPT only on the session
   host (the host, or a promoted successor): it takes over TRANSFER_TO_HOST entities, which other
   survivors leave for it. NK_PEER_LEAVE_TRANSFER_ALL, passed on every survivor, treats each entity's
   state-owner policy as TRANSFER_TO_HOST, for a host that moved rather than left; the input-owner
   policy still applies. NK_PEER_LEAVE_STATE_ONLY applies only the state-owner policy, leaving the
   departed peer the input owner until a later sweep without it. Late state-ownership facts from that
   occupancy are fenced until a higher LocalEpoch. Connection removal is separate. */
typedef enum NkPeerLeaveFlags {
    NK_PEER_LEAVE_ADOPT        = 1, /* this survivor is the session host */
    NK_PEER_LEAVE_TRANSFER_ALL = 2, /* the departed peer's entities pass to the session host */
    NK_PEER_LEAVE_STATE_ONLY   = 4, /* input-owner policy deferred to a later sweep */
} NkPeerLeaveFlags;

NK_API void NkWorldApplyPeerLeave(NkWorldId world, uint32_t peer, uint32_t flags);

/* Purge a departed peer's birth namespace and received directories to reclaim memory. Forward
   occupancy epochs do this automatically for correctness; the leave sweep and connection teardown are
   separate. */
NK_API void NkWorldPurgePeerNamespace(NkWorldId world, uint32_t peer);

/* ---- per-type registration --------------------------------------------------------------------- */

/* Declare that a type's state is a run of identical structs `strideBytes` apart (an input ring, a
   history buffer, a fixed array), so updates to it are smaller. A positive multiple of four; register
   it identically on every peer before adding connections or spawning that type. NkInputStateStride
   gives an input ring's stride. */
NK_API void NkWorldRegisterStateStride(NkWorldId world, int32_t type, int32_t strideBytes);

/* Local remote-entity policy when the global accept gate is off: a type peers may spawn, with its
   largest state and how many each peer may hold. Violations kick unauthorized; input rings are
   ordinary types. */
NK_API void NkWorldAllowRemoteType(NkWorldId world, int32_t type, int32_t maxStateBytes, int32_t maxPerPeer);

/* Local: turn the accept gate (cfg.AcceptRemoteEntities) on or off while the world runs, as a member that takes
   over as host does. Turned on, it holds every peer to its limits from then on, counting what that peer already
   has here; nothing already here is refused. Allow the types first. */
NK_API void NkWorldSetAcceptRemoteEntities(NkWorldId world, bool accept);

/* Local per-type relay: this world passes on to its other connections the entities of `type` that
   another peer is state owner of, as cfg.Relay does for every type. It does not allow peers to spawn the
   type, so a gated hub can relay a type that only it spawns and grants. Set it before such entities exist. */
NK_API void NkWorldRelayType(NkWorldId world, int32_t type, bool relay);

/* Local state-owner-side per-type override of cfg.StateOwnershipRequests. Re-registering updates it;
   pending requests are answered again under the new policy. */
NK_API void NkWorldSetStateOwnershipRequests(NkWorldId world, int32_t type, NkStateOwnershipRequests policy);

/* ---- interest ---------------------------------------------------------------------------------- */

NK_API int32_t NkEntityGroup(NkWorldId world, NkEntityId entity);
/* Move an entity's interest group, on its state owner, without changing identity, state, or state
   ownership. Losing peers freeze the proxy and receive a visibility event; gaining peers resume or
   first-spawn it. */
NK_API void NkEntitySetGroup(NkWorldId world, NkEntityId entity, int32_t group);
/* The entities of a group this world syncs: those it is the state owner of and those it relays, in no
   particular order. Writes at most `capacity` of them and returns how many there are. */
NK_API int32_t NkWorldGroupEntities(NkWorldId world, int32_t group, NkEntityId* out, int32_t capacity);

/* Set interest for a group; group zero is always active. Loss freezes proxies without despawn; regain
   resumes synchronization. */
NK_API void NkConnectionSetGroupInterest(NkWorldId world, NkConnId conn, int32_t group, bool interested);
NK_API bool NkConnectionGroupInterest(NkWorldId world, NkConnId conn, int32_t group);

/* Per-entity/peer sync divisor: 0 hides, 1 syncs every tick, N syncs every Nth tick with widened
   interpolation delay. Denser rates apply immediately; sparser rates wait for confirmation.
   MaxSnapshots must cover divisor plus delay, and one divisor covers the entire entity. */
NK_API void NkEntitySetSyncDivisor(NkWorldId world, NkEntityId entity, uint32_t peer, int32_t divisor);
NK_API int32_t NkEntitySyncDivisor(NkWorldId world, NkEntityId entity, uint32_t peer);

/* Narrowphase interest is the divisor's {0, 1} case, kept because "can this peer see it" is how a game
   asks the question: interested = false is divisor 0, true is divisor 1. */
NK_API void NkEntitySetNarrowphaseInterest(NkWorldId world, NkEntityId entity, uint32_t peer, bool interested);
NK_API bool NkEntityNarrowphaseInterest(NkWorldId world, NkEntityId entity, uint32_t peer);

/* ---- connections ------------------------------------------------------------------------------- */
/* Indirect routing falls back to the first active relay connection. Host-client, hub/star, and full
   mesh are supported; partial meshes are not. */

NK_API NkConnId NkWorldAddConnection(NkWorldId world, uint32_t remotePeer);
NK_API void NkWorldRemoveConnection(NkWorldId world, NkConnId conn);
/* True only for a currently active local connection handle. */
NK_API bool NkConnectionIsValid(NkWorldId world, NkConnId conn);

/* Mark the far end of a connection as a relay hub. Only such a connection may deliver a message whose
   source is another peer, and only such a connection is used to reach a peer with no direct
   connection. On any other connection a message that names another source is refused and the
   connection is flagged NK_KICK_UNAUTHORIZED. Set it right after NkWorldAddConnection. */
NK_API void NkConnectionSetRelay(NkWorldId world, NkConnId conn, bool on);
NK_API bool NkConnectionIsRelay(NkWorldId world, NkConnId conn);

/* Core-requested disconnect reason. The integration closes the transport and removes flagged
   connections; NK_KICK_NONE means healthy. */
typedef enum NkKickReason {
    NK_KICK_NONE              = 0,
    NK_KICK_RELIABLE_OVERFLOW = 1, /* reliable messages this world had to forward did not fit ReliableBufferBytes:
                                      the peer is not keeping up */
    NK_KICK_UNAUTHORIZED      = 2, /* accept-gate violation (AcceptRemoteEntities = 0): spoofed namespace,
                                      non-allowlisted spawn, or a state-ownership assertion for an entity
                                      it is not the state owner of; or, on any world, a message that names
                                      another peer as its source over a connection that is not a relay */
    NK_KICK_MALFORMED         = 3  /* the peer's reliable messages do not parse: another build, or corrupted data */
} NkKickReason;

NK_API NkKickReason NkConnectionKickReason(NkWorldId world, NkConnId conn);
/* The next connection at or after `*cursor` with a kick reason, which it returns and steps past. Zero
   the cursor and call until false to visit every kicked connection without one call per connection. */
NK_API bool NkWorldNextKick(NkWorldId world, int32_t* cursor, NkConnId* outConn, NkKickReason* outReason);

/* Newest complete remote tick promoted to readable live state, or NK_TICK_NONE. This is the rollback
   anchor; incomplete payload ticks never advance it, and a waiting tick advances it when it goes live. */
NK_API uint32_t NkConnectionTick(NkWorldId world, NkConnId conn);

/* Connection loss derives approximately from state-tick gaps and is reported for reliable fragment
   backoff. Traffic rates are per tick; multiply by TickRate for bytes/second. */
typedef struct NkConnStats {
    uint64_t BytesIn;             /* cumulative datagram bytes received */
    uint64_t BytesOut;            /* cumulative datagram bytes handed to the transport */
    uint64_t PacketsIn, PacketsOut;
    float    InLoss;              /* 0..1: loss of their packets toward us (measured) */
    float    OutLoss;             /* 0..1: loss of our packets toward them (their report) */
    float    AvgBytesInPerTick;   /* smoothed */
    float    AvgBytesOutPerTick;
    /* Smoothed RTT and its deviation in ticks, from a packet's build to its confirmation: timed in the
       simulation clock's seconds once it runs, else counted in steps. Includes the remote's send hold
       and remains zero until measured. */
    float    RttTicks;
    float    RttJitterTicks;
    /* EMA packet-arrival spacing and deviation in seconds. In is measured locally; Out is the peer's
       report. Values remain zero without arrival timestamps or a report. */
    float    InArrivalMeanSeconds,  InArrivalJitterSeconds;
    float    OutArrivalMeanSeconds, OutArrivalJitterSeconds;
    /* The remote's own time per tick in seconds, as it reports it with NkWorldSetTickSeconds, to 1/50
       of the tick budget and at most 2.54 budgets. Zero before a report. */
    float    RemoteTickSeconds;
} NkConnStats;
NK_API void NkConnectionStats(NkWorldId world, NkConnId conn, NkConnStats* out);

/* ---- stepping and the sans-I/O boundary -------------------------------------------------------- */

/* Integrate changes and advance one replication tick. Build packets exactly as often as they are
   drained: during multi-tick frames pass false for intermediate ticks and true only for the last.
   Proxy live state advances only on a complete interest-set tick, staying stale but coherent under
   congestion, and each entity updates atomically. */
NK_API void NkWorldStep(NkWorldId world, bool buildPackets);

typedef struct NkDatagram {
    const uint8_t* Data;   /* view into core memory; valid until the next step */
    int32_t        Length;
} NkDatagram;

NK_API bool NkConnectionPopSend(NkWorldId world, NkConnId conn, NkDatagram* out);
/* NkConnectionPopSend over every connection: the next datagram of the connection at or after
   `*cursor`. Zero the cursor once per send pass and call until false; idle connections cost nothing. */
NK_API bool NkWorldPopSend(NkWorldId world, int32_t* cursor, NkConnId* outConn, NkDatagram* out);
/* A datagram whose first byte has both low bits set is the integration's own: the core never sends one
   and NkConnectionRecv ignores one, so an integration can carry its own messages, such as a connection
   handshake, among the core's datagrams on the same connection. */
#define NK_INTEGRATION_DATAGRAM_BITS 3u

/* Feed one datagram. `arrivalTime` is its monotonic receive timestamp in seconds; pass a negative
   value when unavailable. Stamp at transport receipt so batching does not hide arrival jitter.
   A complete tick waits, with its state, events and deaths, until a tick begins: a NkWorldClockStep
   that returns true, NkWorldReleaseReceived, or at the latest the next NkWorldStep. A newer complete
   tick replaces the waiting one; an incomplete tick makes it live as it arrives. The simulation clock
   and the remote playback delay count a waiting tick; remote playback draws it once it is live. */
NK_API void NkConnectionRecv(NkWorldId world, NkConnId conn, const uint8_t* data, int32_t length, double arrivalTime);

/* Make every waiting tick live now. A loop that does not use the simulation clock calls it before
   simulating a tick; NkWorldClockStep does it for one that does. */
NK_API void NkWorldReleaseReceived(NkWorldId world);

/* ---- events ------------------------------------------------------------------------------------ */
/* Proxy events begin only after readable state reaches live, so DESPAWNED always follows SPAWNED;
   unpublished deaths emit neither. Entities this world creates publish immediately without SPAWNED. */

typedef enum NkEventType {
    NK_EVENT_SPAWNED                   = 1,
    NK_EVENT_DESPAWNED                 = 2,
    NK_EVENT_STATE_OWNER_CHANGED       = 3, /* Peer = the new state owner, or the grantee when this state owner
                                               stops authoring to hand off */
    NK_EVENT_INTEREST_CHANGED          = 4, /* proxy visibility changed; loss freezes without despawn, and the
                                               first bracket after return snaps to fresh state */
    NK_EVENT_INPUT_OWNER_CHANGED       = 6, /* independently of the state owner; -1 means none, and born-driven
                                               proxies emit this after SPAWNED */
    NK_EVENT_PREDICTED_SPAWN_CONFIRMED = 7, /* speculative entity matched an authoritative birth */
    NK_EVENT_PREDICTED_SPAWN_REJECTED  = 8, /* a complete authority tick omitted the prediction */
    NK_EVENT_ENABLED_CHANGED           = 9, /* Enabled is the effective local state; identity is retained */
    NK_EVENT_STATE_OWNERSHIP_REQUESTED = 10, /* EXPLICIT policy, on the state owner: Peer = the requester */
    NK_EVENT_STATE_OWNERSHIP_REFUSED   = 11, /* on the requester: Peer = the state owner that refused */
    NK_EVENT_STATE_OWNERSHIP_REQUEST_LAPSED = 12 /* on the requester: unanswered in time, or the entity was
                                                    disabled; Peer = the state owner */
} NkEventType;

typedef struct NkEvent {
    NkEventType          Type;
    NkEntityId           Entity;             /* terminal-event handles/state remain readable through the active
                                                batch, or from NkWorldPeekEvent until NkWorldPopEvent */
    NkNetId              NetId;
    int32_t              EntityType;
    uint32_t             Peer;               /* SPAWNED/DESPAWNED: the current state owner; STATE_OWNER_CHANGED:
                                                the new state owner; state-ownership requests: see the type */
    int32_t              Visible;            /* INTEREST_CHANGED: 1 when the entity became visible to this peer */
    int32_t              Enabled;            /* enabled state when this event was queued */
    int32_t              InputOwner;         /* INPUT_OWNER_CHANGED: the new input owner (-1 = none) */
    int32_t              PreviousInputOwner; /* INPUT_OWNER_CHANGED: the one before it (-1 = none) */
    uint32_t             PredictionTick;     /* SPAWNED/predicted-spawn events: deterministic spawn tick, or
                                                NK_TICK_NONE for an ordinary SPAWNED event */
    NkSpawnPredictionKey PredictionKey;      /* paired caller-supplied opaque key */
    const uint8_t*       State;              /* final payload for DESPAWNED/REJECTED while held; otherwise NULL */
    int32_t              StateBytes;         /* readable bytes at State, rounded to four-byte state capacity */
    int32_t              Group;              /* terminal events: final interest group (-1 for a prediction) */
    int32_t              WasStateOwner;      /* terminal events: 1 when this world was the entity's state owner */
} NkEvent;

typedef struct NkEventBatch {
    uint64_t Token;
    int32_t  Count;
} NkEventBatch;

/* Freeze the current queue, including an empty queue. Returns false if another batch/peek is active.
   Only the returned token may access/end this batch; appended events wait for the next. */
NK_API bool NkWorldBeginEventBatch(NkWorldId world, NkEventBatch* out);
NK_API bool NkWorldEventAt(NkWorldId world, const NkEventBatch* batch, int32_t index, NkEvent* out);
NK_API bool NkWorldEndEventBatch(NkWorldId world, NkEventBatch* batch);

/* Peek keeps one terminal event's final state readable through both event.State and
   NkEntityState(world, event.Entity). Handle callbacks before Pop. Poll is the metadata-only
   convenience equivalent to Peek followed immediately by Pop. Do not mix these with a batch. */
NK_API bool NkWorldPeekEvent(NkWorldId world, NkEvent* out);
NK_API void NkWorldPopEvent(NkWorldId world);
NK_API bool NkWorldPollEvent(NkWorldId world, NkEvent* out);

/* ---- received state and prediction ------------------------------------------------------------- */

/* Latest source tick applied to live, or NK_TICK_NONE. It is monotonic per source and reports the
   newest data when several updates arrived between polls. */
NK_API uint32_t NkEntityRecvTick(NkWorldId world, NkEntityId entity);

/* True when a received entity first became readable with the first complete tick this peer applied
   from its source, or was seeded by a host-migration baseline: it already existed before this peer
   received from that source. False for entities this world is the state owner of, and later
   arrivals. */
NK_API bool NkEntityArrivedInFirstTick(NkWorldId world, NkEntityId entity);

/* Drain deduplicated entities whose newly received state became readable, frame and replay
   application included, skipping those already despawned and those this world is the state owner of.
   Loop until false to start a fresh accumulation window. For targeted prediction reconciliation. */
NK_API bool NkWorldPollRecvEntity(NkWorldId world, NkEntityId* out);

/* Read the newest received proxy payload without restoring it. outTick is its authored tick; the
   aliased history pointer remains valid until receive/step mutates the entity. */
NK_API const uint8_t* NkEntityRemoteState(NkWorldId world, NkEntityId entity, uint32_t* outTick);

/* Restore a proxy from received authoritative state, discarding local prediction writes. Enable
   RetainRemoteState for this facility; no-op before the first receive. The state owner's own entities
   cannot be restored. */
NK_API void NkEntityRestoreRemote(NkWorldId world, NkEntityId entity);

/* Local writes: proxy payloads changed since their newest authoritative state. Detect them once after
   local prediction jobs join; the state owner's writes are detected automatically by NkWorldStep. */
NK_API void NkWorldDetectLocalWrites(NkWorldId world);

/* Drain the detected set with one consumer. Revert restores every live proxy from source history and
   requires that history; Poll drains one entity at a time; Clear empties the set without reverting,
   the drain for a peer that never predicts. Clear is not interchangeable with Revert: reverting would
   undo a local write on a peer that will not resimulate it. */
NK_API void NkWorldRevertLocalWrites(NkWorldId world);
NK_API bool NkWorldPollLocalWrite(NkWorldId world, NkEntityId* out);
NK_API void NkWorldClearLocalWrites(NkWorldId world);
/* Non-consuming iterator over the detected set. Zero-initialize the caller-owned `cursor`; stale/dead
   entries are skipped, and independent observers may walk without disturbing the eventual drain. */
NK_API bool NkWorldNextLocalWrite(NkWorldId world, int32_t* cursor, NkEntityId* out);

/* ---- inputs ------------------------------------------------------------------------------------ */
/* Input entities store fixed-size opaque input rows by tick. Rows are padded to four bytes internally. */

/* Create an input ring this world is the state owner of. rowBytes is the payload per player and tick;
   localPlayers supports local multiplayer, and ringTicks should cover tick rate times worst RTT. */
NK_API NkEntityId NkInputCreate(NkWorldId world, int32_t rowBytes, int32_t localPlayers, int32_t ringTicks, int32_t type, int32_t group);
/* The state stride of an input ring with these rows, to pass to NkWorldRegisterStateStride for its
   type; 0 for arguments NkInputCreate refuses. */
NK_API int32_t NkInputStateStride(int32_t rowBytes, int32_t localPlayers);

/* Stage the full row (all local players: localPlayers * rowBytes bytes) for `targetTick`, on the
   writer's choice of timeline (host-client: the client's predicted server tick). Skipped entirely
   when equal to the newest row. */
NK_API void NkInputWrite(NkWorldId world, NkEntityId entity, uint32_t targetTick, const uint8_t* row);

/* Fetch the newest input row <= tick, on the state owner or a proxy. outBytes aliases entity state
   until receive/write; outDuplicated marks held older input, and false means no suitable row. */
NK_API bool NkInputFetch(NkWorldId world, NkEntityId entity, uint32_t tick, int32_t playerIndex, const uint8_t** outBytes, bool* outDuplicated);

/* Bytes in one player's row of this input ring, as its creator declared them; 0 when the entity is not
   an input ring or its header has not arrived. A fetched row is readable for this many bytes, rounded
   up to four: check it before reading a remote ring's rows as a local type. */
NK_API int32_t NkInputRowBytes(NkWorldId world, NkEntityId entity);

/* ---- simulation clock -------------------------------------------------------------------------- */
/* It holds local simulation ahead of a chosen peer by RTT plus jitter, scaling the tick interval to
   converge while exposing target tick and interpolation alpha. It is advisory: callers drain steps and
   run simulation; integrations with their own pacing may ignore it. */

typedef struct NkClock {
    uint32_t TargetTick;     /* the tick the local simulation should be on: sample input for it and
                                predict to it. Runs LeadTicks ahead of the pacer. */
    int32_t  LeadTicks;      /* TargetTick minus the pacer's newest complete tick, waiting or live:
                                how far ahead we are running */
    int32_t  IsFirstStep;    /* the step just consumed was the first of this frame: reconcile here */
    int32_t  IsLastStep;     /* ...and the last: no more ticks are owed. Capture the local
                                interpolation 'from' here. */
    int32_t  Clamped;        /* ticks dropped by cfg.ClockMaxStepsPerFrame this Advance. > 0 means a
                                hitch/stall outran the cap: the simulation is behind and the loop will
                                keep speeding up. Never silently swallowed. */
    float    Alpha;          /* sub-tick remainder in [0,1): banked / ScaledInterval. The local
                                interpolation fraction between the last stepped tick and the next. */
    float    ScaledInterval; /* the tick interval being drained right now, in seconds. Below
                                1/TickRate = speeding up to catch a lead we are short of; above =
                                slowing down to shed one. Equal = converged. */
} NkClock;

/* Bank frame time without consuming ticks. `pacer` selects the peer whose committed timeline, RTT,
   and arrival spacing determine lead; NK_INVALID_CONN free-runs at the nominal interval. */
NK_API void NkWorldClockAdvance(NkWorldId world, NkConnId pacer, float deltaSeconds);
/* Consume one banked tick; false when drained or capped. A true result first makes received ticks live
   (NkWorldReleaseReceived). Then read NkClock, simulate TargetTick, and call NkWorldStep with
   buildPackets = IsLastStep. */
NK_API bool NkWorldClockStep(NkWorldId world);
/* The clock's current state. After a Step returns true this describes that step; after the loop ends,
   Alpha is the render fraction. False until it has locked onto a target. */
NK_API bool NkWorldClock(NkWorldId world, NkClock* out);

/* ---- interpolation ----------------------------------------------------------------------------- */

/* Snapshot timeline: LOCAL = world simulation snapshots; REMOTE = proxy source history; AUTO = LOCAL
   for entities this world is the state owner or input owner of and for locally predicted spawns,
   REMOTE otherwise. */
typedef enum NkInterpSource {
    NK_INTERP_AUTO   = 0,
    NK_INTERP_LOCAL  = 1,
    NK_INTERP_REMOTE = 2
} NkInterpSource;

/* Whole-tick snapshots bracketing a sample, plus interpolation alpha when available. From/To alias the
   chosen byte buffers; the format-agnostic core leaves typed interpolation to the caller. */
typedef struct NkInterp {
    const uint8_t* From;
    const uint8_t* To;
    uint32_t       FromTick;
    uint32_t       ToTick;
    float          Alpha;     /* set by NkEntityInterpolate (anti-jitter playback fraction in [0,1]);
                                 0 from NkEntitySample, which only brackets a tick */
} NkInterp;

/* Bracket a caller-selected integer timeline tick without alpha, for replay/custom playback. LOCAL
   returns previous/live; REMOTE brackets targetTick. False means history cannot bracket. */
NK_API bool NkEntitySample(NkWorldId world, NkEntityId entity, NkInterpSource source, uint32_t targetTick, NkInterp* out);

/* Advance playback for rendering. AUTO chooses local simulation or remote playback as appropriate. */
NK_API void NkWorldRenderAdvance(NkWorldId world, float deltaSeconds);

/* Capture live as LOCAL interpolation's `from` endpoint immediately before the final tick's writes (or
   the final prediction resimulation). This opt-in full-state copy runs once per frame and does nothing
   without Interpolation; when omitted, LOCAL interpolation returns false. */
NK_API void NkWorldCaptureLocalFrom(NkWorldId world);
NK_API bool NkEntityInterpolate(NkWorldId world, NkEntityId entity, NkInterpSource source, NkInterp* out);

/* Floor of the remote playback head, or NK_TICK_NONE before warmup/no source. Playback has reached data
   tick T when `(int32_t)(renderTick + 1 - T) >= 0`; pair with NkEntityRecvTick. */
NK_API uint32_t NkEntityRenderTick(NkWorldId world, NkEntityId entity);

/* A connection's remote timeline: the received ticks around its play head and the alpha between them,
   as a full-rate entity from it is drawn; a divided entity plays further back. From and To are NULL, a
   connection holding no state. False before warmup or when no received ticks bracket the play head. */
NK_API bool NkConnectionInterpolate(NkWorldId world, NkConnId conn, NkInterp* out);

/* ---- messages ---------------------------------------------------------------------------------- */
/* Generic byte messages underlie integration-defined RPCs. Reliable delivery yields confirmation
   tokens. */

typedef enum NkDelivery {
    NK_DELIVERY_UNRELIABLE = 0,
    NK_DELIVERY_RELIABLE   = 2  /* reliable-ordered */
} NkDelivery;

/* NkMsg.Target value for broadcast messages: addressed to every eligible peer rather than one. A relay
   hub receiving it fans it out (excluding the source and any peers the sender excluded); every other
   receiver just delivers it. */
#define NK_PEER_EVERYONE 0xFFFFFFFFu
/* Replay-only target: record while enabled and deliver to no live peer. Broadcasts are recorded
   automatically; ordinary private targets are not. */
#define NK_PEER_REPLAY   0xFFFFFFFEu

typedef struct NkMsg {
    uint32_t       Source;     /* sending peer */
    uint32_t       Target;     /* destination peer, or NK_PEER_EVERYONE (broadcast) */
    NkDelivery     Delivery;
    const uint8_t* Data;       /* opaque payload, 8-byte aligned; valid until the next receive or poll */
    int32_t        Length;
} NkMsg;

typedef enum NkSendResult {
    NK_SEND_QUEUED             = 0,
    NK_SEND_WOULD_BLOCK        = 1,
    NK_SEND_TOO_LARGE          = 2,
    NK_SEND_INVALID_CONNECTION = 3,
    NK_SEND_INVALID_ARGUMENT   = 4,
    NK_SEND_CONNECTION_CLOSING = 5,
    NK_SEND_NO_RECIPIENTS      = 6,
    NK_SEND_PARTIAL            = 7,
    NK_SEND_WORLD_FAILED       = 8
} NkSendResult;

typedef struct NkSendReport {
    NkSendResult Result;
    int32_t      Queued, Backpressured, Rejected; /* counts of local recipient connections */
} NkSendReport;

typedef struct NkQueueInfo {
    uint64_t ReliableBytes, ReliableCapacity; /* what the channel holds against ReliableBufferBytes, and it */
    int32_t  UnreliableBytes, UnreliableCapacity;
    uint64_t ReliableBackpressure, UnreliableDropped;
} NkQueueInfo;

/* Inspect one reliable channel plus the connection's shared unreliable outbox. A reliable message holds
   its bytes plus a few for its header until the peer acknowledges it, and a nonzero token holds a few
   more until NkConnectionPollDelivered reports it. */
NK_API bool NkConnectionQueueInfo(NkWorldId world, NkConnId conn, int32_t channel, NkQueueInfo* out);

/* Queue opaque bytes on a connection. Reliable ordering is per channel; lower channels have priority,
   so isolate bulk traffic to avoid head-of-line blocking. QUEUED means locally accepted, not
   delivered. WOULD_BLOCK leaves the connection healthy; retry later. Nonzero tokens report
   confirmation. */
NK_API NkSendResult NkConnectionSendMsg(NkWorldId world, NkConnId conn, uint32_t target, NkDelivery delivery, int32_t channel, const uint8_t* data, int32_t length, uint64_t token);

/* Entity-relative targets, resolved at send time. Pending predicted spawns cannot target STATE_OWNER,
   INPUT_OWNER, or PROXIES. Reliable delivery only. */
typedef enum NkMsgPeers {
    NK_MSG_PEERS_STATE_OWNER = 0,
    NK_MSG_PEERS_INPUT_OWNER = 1,
    NK_MSG_PEERS_PROXIES     = 2, /* interested connections except the state owner and the input owner */
    NK_MSG_PEERS_EVERYONE    = 3,
    NK_MSG_PEERS_REPLAY      = 4  /* record into the replay only, deliver to no live peer (entity is
                                     ignored). Recording must be on. */
} NkMsgPeers;

/* Multicast is not atomic. A partial report means some connections queued successfully; do not retry
   the entire multicast. Use per-connection sends when individual retries are required. Returns the
   report's result; `outReport`, when not NULL, receives the whole report. */
NK_API NkSendResult NkWorldSendMsg(NkWorldId world, NkMsgPeers peers, NkEntityId entity, NkDelivery delivery, int32_t channel, const uint8_t* data, int32_t length, uint64_t token, NkSendReport* outReport);

/* Record broadcast and replay-only messages into the next encoded frame. Broadcasts still deliver live;
   replay targets do not. */
NK_API void NkWorldSetReplayRecording(NkWorldId world, bool on);

/* Drain received messages (callback-free, like events). */
NK_API bool NkConnectionPollMsg(NkWorldId world, NkConnId conn, NkMsg* out);
/* NkConnectionPollMsg over every connection, the same way as NkWorldPopSend; each connection's
   messages keep their order. */
NK_API bool NkWorldPollMsg(NkWorldId world, int32_t* cursor, NkConnId* outConn, NkMsg* out);

/* Drain reliable-delivery tokens promptly. Undrained messages/notifications stall reliable progress;
   application sends then backpressure, while already accepted forwarding can request a kick. */
NK_API bool NkConnectionPollDelivered(NkWorldId world, NkConnId conn, uint64_t* outToken);

/* ---- frames: capture, replay and host-migration images ----------------------------------------- */
/* Frame images are opaque byte buffers produced and consumed by these functions. Do not interpret
   their layout. Allocate them 4-byte aligned, as malloc does; a misaligned image is refused (-1).
   Lengths and capacities are in bytes. Retain the matching previous image when encoding/decoding
   incremental frames; I/O is external. */

NK_API int32_t NkFrameImageBytes(NkWorldId world);
/* Returns the image length, which is also the length to retry with when `out` is NULL or too small. */
NK_API int32_t NkFrameCaptureImage(NkWorldId world, uint8_t* out, int32_t capacity);
NK_API int32_t NkFrameEncodeBound(NkWorldId world, int32_t imageLength);
/* Encode appends and drains this tick's replay messages; a zeroed world encodes a frame without
   messages and drains none (a migration baseline). Decode returns the image length and the
   messages' byte offset for normal connection receive. Too-small buffers return -1 without
   draining, so resize and retry safely. NkFrameDecodeDelta may decode in place (out == previous)
   when out holds `capacity` bytes. */
NK_API int32_t NkFrameEncodeKeyframe(NkWorldId world, const uint8_t* image, int32_t imageLength, uint8_t* buffer, int32_t capacity);
NK_API int32_t NkFrameEncodeDelta(NkWorldId world, const uint8_t* image, int32_t imageLength, const uint8_t* previous, int32_t previousLength, uint8_t* buffer, int32_t capacity);
NK_API int32_t NkFrameDecodeKeyframe(const uint8_t* buffer, int32_t length, uint8_t* out, int32_t capacity, int32_t* outMsgOffset);
NK_API int32_t NkFrameDecodeDelta(const uint8_t* buffer, int32_t length, const uint8_t* previous, int32_t previousLength, uint8_t* out, int32_t capacity, int32_t* outMsgOffset);

/* Apply an absolute replay/seek image, despawning entities absent from its directory. Returns the
   applied count or -1; use NkFrameBackfill instead for host-migration cold data. */
NK_API int32_t NkFrameApply(NkWorldId world, const uint8_t* image, int32_t imageLength);

/* Host-migration cold backfill seeds missing proxies whose state owner is `stateOwner` from a
   baseline keyframe, and replaces held ones this world stopped receiving before the baseline was
   captured. Newer held state and dead identities win; captured epochs support the later leave
   sweep's adoption. Returns the seeded count or -1 for malformed input. */
NK_API int32_t NkFrameBackfill(NkWorldId world, const uint8_t* image, int32_t imageLength, uint32_t stateOwner);

/* Apply a decoded replay frame for playback. Supply the matching previous image when available;
   teleport resets interpolation. Returns the applied entity count, or -1 for malformed input. */
NK_API int32_t NkFrameReplayApply(NkWorldId world, const uint8_t* image, int32_t imageLength, const uint8_t* previous, int32_t previousLength, uint32_t tick, bool teleport);

/* Game data carried by frames: bytes the application owns, recorded beside the entities and restored
   with them. Set copies the bytes; every later capture or record on this world carries them until they
   are replaced (zero bytes clears). A change of length does not force a keyframe. */
NK_API void NkFrameSetUserData(NkWorldId world, const uint8_t* data, int32_t bytes);
/* The game data of the image most recently applied to this world by NkFrameApply, NkFrameReplayApply,
   NkFrameBackfill or NkFrameStreamSeek; NULL and zero when it carried none. Valid until the next
   apply. */
NK_API const uint8_t* NkFrameUserData(NkWorldId world, int32_t* outBytes);

/* ---- frame streams ----------------------------------------------------------------------------- */
/* Indexed in-memory keyframes and deltas. Seek restores the nearest earlier keyframe then applies
   deltas; geometry growth forces a keyframe. The integration owns I/O. */

/* As NkWorldId: a destroyed stream's id fails safely; a zeroed id names none. */
typedef struct NkFrameStreamId {
    uint64_t Value;
} NkFrameStreamId;

#ifndef NK_MAX_FRAME_STREAMS
#define NK_MAX_FRAME_STREAMS 4096
#endif

/* Create a recorder with a keyframe interval (<=0 means every frame). Positive ringFrames retains
   recent whole GOPs for killcam; zero is unbounded and intended for persistence/draining. A zeroed id
   when the world is missing, memory runs out, or NK_MAX_FRAME_STREAMS streams exist. */
NK_API NkFrameStreamId NkFrameStreamCreate(NkWorldId world, int32_t keyframeInterval, int32_t ringFrames);
NK_API void NkFrameStreamDestroy(NkFrameStreamId stream);
/* True from NkFrameStreamCreate until NkFrameStreamDestroy. */
NK_API bool NkFrameStreamIsValid(NkFrameStreamId stream);

/* Leave input-owner-only and state-owner-only bytes out of what this stream records: they are stored as
   zeros. For a recording that will be shown to peers who never held them. */
NK_API void NkFrameStreamExcludePrivate(NkFrameStreamId stream, bool exclude);

/* Append a keyframe at GOP/geometry boundaries or a delta otherwise, embedding recorded messages. Ticks
   must be non-decreasing; returns encoded bytes or -1. Record after NkWorldStep, which takes the world's
   own changes for the frame; changes to entities it does not own are found as they are recorded. */
NK_API int32_t NkFrameStreamRecord(NkFrameStreamId stream, NkWorldId world, uint32_t tick);

/* The latest frame, for fan-out to every consumer, valid until record/clear/destroy. False when none
   has been recorded since clear. */
NK_API bool NkFrameStreamLastFrame(NkFrameStreamId stream, const uint8_t** outBytes, int32_t* outLength, uint32_t* outTick, bool* outIsKeyframe);

/* Force the next frame to be a keyframe so a late-joining consumer can begin decoding there. Existing
   consumers may continue through the harmless early keyframe. */
NK_API void NkFrameStreamForceKeyframe(NkFrameStreamId stream);

/* Clear recorded frames while preserving recording continuity. Export frames before draining; drained
   frames are no longer seekable in this stream. */
NK_API void NkFrameStreamClear(NkFrameStreamId stream);

/* Seek by applying the governing keyframe and deltas through the latest tick <= target. Returns -1 when
   unavailable/malformed; this restores state only and does not redeliver embedded messages. */
NK_API int32_t NkFrameStreamSeek(NkFrameStreamId stream, NkWorldId playWorld, uint32_t targetTick);

/* Play forward: apply every frame after the one this stream last applied to playWorld, through the
   latest tick <= target, without breaking interpolation. A target behind the last applied frame, or a
   first call, seeks instead. Returns the frames applied, or -1. */
NK_API int32_t NkFrameStreamAdvance(NkFrameStreamId stream, NkWorldId playWorld, uint32_t targetTick);

/* The messages recorded with the frame this stream applied last, in order: start with *cursor = 0 and
   call until it returns false. Advance one frame at a time to see every frame's messages. The bytes are
   valid until the stream changes. */
NK_API bool NkFrameStreamNextMessage(NkFrameStreamId stream, int32_t* cursor, const uint8_t** outData, int32_t* outLength);

/* Append an already-encoded frame: a saved recording, a clip, frames received. The first frame
   retained must be a keyframe and ticks must not decrease. A ring evicts as it does when recording.
   False for bytes that are not such a frame. */
NK_API bool NkFrameStreamAppend(NkFrameStreamId stream, const uint8_t* frame, int32_t length, uint32_t tick);

/* The index of the latest frame at or before `tick`, or -1 when there is none. */
NK_API int32_t NkFrameStreamFrameAt(NkFrameStreamId stream, uint32_t tick);

/* Change how many frames a ring keeps; 0 keeps every frame. A smaller ring evicts when the next frame
   is stored. */
NK_API void NkFrameStreamSetRing(NkFrameStreamId stream, int32_t ringFrames);

/* Recorded-frame count, and the raw byte blob for an integration to persist; pair it with the
   per-frame index from NkFrameStreamFrameInfo. */
NK_API int32_t NkFrameStreamFrameCount(NkFrameStreamId stream);
NK_API const uint8_t* NkFrameStreamData(NkFrameStreamId stream);
NK_API int32_t NkFrameStreamSize(NkFrameStreamId stream);
/* Index entry `index`: its tick, byte offset/length within the data, and whether it is a keyframe.
   False when `index` is out of range. */
NK_API bool NkFrameStreamFrameInfo(NkFrameStreamId stream, int32_t index, uint32_t* outTick, int32_t* outOffset, int32_t* outLength, bool* outIsKeyframe);

/* ---- utilities --------------------------------------------------------------------------------- */

/* First differing byte, or -1. Native equality benefits long managed buffers; avoid call overhead for
   tiny runs. */
NK_API int32_t NkCompareBytes(const uint8_t* a, const uint8_t* b, int32_t bytes);

#ifdef __cplusplus
}
#endif

#endif /* NETICK_H */
