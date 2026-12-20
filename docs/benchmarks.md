# Bandwidth benchmark

This page compares the inbound bandwidth of one client in Netick 3 and other networking frameworks, with 100 objects that
replay recorded player movement. The tests were last run on 17 December 2026.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/bandwidth-dark.svg">
  <img src="images/bandwidth-light.svg" width="880" alt="Inbound bandwidth per client in KB/s. Netick 3 12.2, Netick 2 28.8, Unreal 5.8 with Iris 55.5, Unreal 5.8 81.5, FishNet 83.2, Photon Fusion 2 90.5, Mirror 102.9, Netcode for GameObjects 113.3, Mirror Hybrid 121.9, Godot On Change 189.6, Godot 260.4.">
</picture>

## Workload

The objects are driven by the movement of the ten players in a professional Counter-Strike 2 match on Nuke, taken from
its public demo file. The demo contains the position and view angles of each player at 64 ticks per second.

- The test uses the 120 seconds of the match with the most movement. Players move on 76% of the ticks and turn on 48%.
  The median speed while moving is 2.2 m/s, and the 95th percentile is 4.8 m/s.
- Object *i* replays player *i* mod 10, starting at a different time for each object. At the end, the recording is played
  backwards to avoid a jump to the start.
- The tick rate is 64, and the recorded samples are used without interpolation.

All frameworks use the same objects, recording and tick rate.

A recording is used instead of generated movement. Players stop, start, strafe and turn at irregular times, which
generated paths such as circles, constant speeds or random turns at a fixed rate do not reproduce. What such a path
costs depends on how well it suits a framework's encoding, so it can favour one framework over another and says little
about what a game sends.

## Settings

Each framework was tested twice:

- **Transform:** the framework's transform component, replicating position and view direction.
- **Properties:** four float properties, x, y and z in metres and yaw in radians.

| Framework | Version | Transform precision | Property precision | Send rate and delivery |
| --- | --- | --- | --- | --- |
| Netick 3 | development build, December 2026 | 1 mm, rotation 0.001 | 0.001 | 64 per second |
| Netick 2 | development build | 1 mm, smallest-three rotation | 0.001 | 64 per second |
| Unreal (Iris) | 5.8.3 | `ReplicatedMovement`: 1 cm, rotation 1.4° | 32-bit float | 64 per second, Iris delta compression enabled for the class |
| Unreal | 5.8.3 | `ReplicatedMovement`: 1 cm, rotation 1.4° | 32-bit float | 64 per second, default replication system |
| FishNet | 4.7.4 | 1 cm, packed quaternion | 32-bit float | 64 per second, properties reliable (default) |
| Photon Fusion 2 | 2.1.4 | about 1 mm, compressed rotation | 32-bit float | 64 per second |
| Mirror | 96.11.6 | `NetworkTransformReliable`: 1 cm, compressed rotation | 32-bit float | 64 per second, `SyncMethod.Reliable` |
| Netcode for GameObjects | 2.14.0 | 32-bit float, thresholds 1 mm and 0.01° | 32-bit float | 64 per second |
| Mirror (Hybrid) | 96.11.6 | `NetworkTransformHybrid`: 1 cm, compressed rotation | 32-bit float | 64 per second, `SyncMethod.Hybrid` |
| Godot (On Change) | 4.7.2 | 32-bit float | 32-bit float | 64 per second, changed properties reliable |
| Godot | 4.7.2 | 32-bit float | 32-bit float | 64 per second, all properties unreliable (default) |

- Precision is the default of each framework. Compressed property types, such as `FloatCompressed` in Fusion and
  `FVector_NetQuantize` in Unreal, were not used.
- The send rate is 64 per second in all frameworks. FishNet's `SyncVar` interval was changed from its default of 0.1
  seconds. In Unreal, the net update frequency and the connection rate limits were raised and random update delays were
  disabled.
- Godot has no transform component, so its transform test uses synchronized position and rotation properties.
- All other settings are the defaults.

## Results

Values are for a client with no added network delay or packet loss. KB/s includes IP and UDP headers (1 KB = 1024 bytes).
The graph shows the average of the two tests.

| Framework | Average KB/s | Transform KB/s | Properties KB/s | Transform error | Property error |
| --- | ---: | ---: | ---: | ---: | ---: |
| **Netick 3** | **12.2** | **12.9** | **11.4** | 0.76 mm, 0.09° | 0.76 mm |
| Netick 2 | 28.8 | 29.1 | 28.4 | 0.75 mm, 0.69° | 0.81 mm |
| Unreal (Iris) | 55.5 | 52.8 | 58.2 | 7.81 mm, 0.96° | 0 |
| Unreal | 81.5 | 78.0 | 85.1 | 7.81 mm, 0.96° | 0 |
| FishNet | 83.2 | 50.8 | 115.6 | 14.75 mm, 0.14° | 0 |
| Photon Fusion 2 | 90.5 | 80.4 | 100.5 | 0.77 mm, 0.28° | 0 |
| Mirror | 102.9 | 66.5 | 139.2 | 8.00 mm, 0.28° | 0 |
| Netcode for GameObjects | 113.3 | 106.9 | 119.7 | 7.54 mm, 0.01° | 0 |
| Mirror (Hybrid) | 121.9 | 81.4 | 162.4 | 3.84 mm, 0.03° | 0 |
| Godot (On Change) | 189.6 | 199.6 | 179.7 | 0 | 0 |
| Godot | 260.4 | 260.4 | 260.4 | 0 | 0 |

The error is the largest difference between a client's value and the server's after movement stops. The client held all
100 objects in every test. In the property test, watched values changed 54 to 55 times per second on the client, which
matches the recording, except in Unreal (49) and Unreal with Iris (42).

## Method

- One dedicated server and four clients run as separate headless processes on one Windows 11 machine. Unity frameworks use
  Unity 6000.0.62f1 Mono release players. Unreal runs from the editor binary without rendering, and Godot runs headless.
- Clients connect through a UDP relay that counts every datagram and adds 28 bytes for the IP and UDP headers. Framework
  statistics are not used.
- After all clients have all objects, there is a warm-up of 5 seconds, followed by a measurement of 30 seconds.
- Movement then stops, and after 3 seconds the values of each client are compared with the server's.
- The processes are coordinated through files, which adds no network traffic.

Each value is from a single run.

## Reproducing the results

1. Get a Counter-Strike 2 demo (`.dem`). Different demos give different absolute values, so use the same one for all
   frameworks.
2. Extract `X`, `Y`, `Z`, `pitch`, `yaw` and `is_alive` for each player and tick with
   [demoparser2](https://pypi.org/project/demoparser2/). Multiply positions by 0.01905 to convert them to metres, and
   convert the axes if the engine is y-up. Skip the warm-up, keep the last position of dead players, and use the 120
   seconds with the most movement.
3. Spawn 100 objects with the framework's transform component, or with four replicated float properties. In the server's
   tick callback, set each object from the recording as described in [Workload](#workload).
4. Set the tick and send rates to 64 per second, and disable any option that skips or delays sends.
5. Connect a client through a relay that counts bytes, or use a packet capture. Use release builds and separate processes.
6. Measure for 30 seconds after the client has all objects. Bytes per object per tick = payload bytes / (seconds × 64 ×
   100).
7. Stop the movement and compare the client's values with the server's. Also count how often a value changes on the
   client, to verify that no updates are skipped.

Report problems with the settings or different results on [Discord](https://discord.com/invite/uV6bfG66Fx).
