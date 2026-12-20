# Netick documentation

## Getting started

- [Native quickstart](core/quickstart.md)
- [Configuration](core/configuration.md)
- [Errors and capacity limits](core/error-handling.md)
- [State synchronization](core/state-synchronization.md)

## Native core manual

| Foundations | Replication policy | Gameplay | Recording and operations |
| --- | --- | --- | --- |
| [World lifecycle](core/world-lifecycle.md) | [Interest groups](core/interest-groups.md) | [Messaging](core/messaging.md) | [Frame streams and replay](core/frame-streams-and-replay.md) |
| [Entities and state](core/entities-and-state.md) | [Sync divisors](core/sync-divisors.md) | [Inputs and prediction](core/inputs-and-prediction.md) | [Replay files](core/replay-files.md) |
| [Entity events](core/entity-events.md) | [State ownership transfer](core/state-ownership-transfer.md) | [Interpolation](core/interpolation.md) | [Host migration](core/host-migration.md) |
| [State changes and observation](core/state-changes.md) | | | [Diagnostics](core/diagnostics.md) |
| [Connections and packets](core/connections-and-packets.md) | | | |

## Reference

- [Bandwidth benchmark](benchmarks.md)
- [netick.h](../include/netick.h): C API
- [netick_replay.h](../include/netick_replay.h): replay files
- [C# binding](../csharp/README.md)
