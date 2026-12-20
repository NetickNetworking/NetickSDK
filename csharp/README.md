# Netick C# binding

The C# binding of the Netick core, as source code for .NET Standard 2.1. It is engine agnostic.

| Type | Description |
| --- | --- |
| `NetickWorld` | The core API: worlds, entities, connections, messages, inputs and interpolation |
| `NetickFrameStream`, replay files, `MigrationSnapshot` | Recording, playback and host migration |
| `INetworkTransport` | The transport interface. Includes `UdpTransport`, and `LoopbackTransport` and `SimulatedTransport` for tests |
| `NetickConnections`, `NetickMembers`, `Session` types | Optional session layer: admission, membership and transfers |
| `NetworkArray`, `NetworkDictionary` and the other collections | Arrays, lists, dictionaries, sets, queues and strings stored in entity state |

## Setup

Add the following to the project of your application:

```xml
<Import Project="path/to/NetickSDK/csharp/Netick.Native.props" />
<ItemGroup>
  <ProjectReference Include="path/to/NetickSDK/csharp/Netick/Netick.csproj" />
</ItemGroup>
```

On Windows, Linux and macOS, `Netick.Native.props` copies the native library to the output folder. It uses the library of
the `RuntimeIdentifier` if one is set, and of the build machine otherwise. On other platforms, or with another build
system, copy the library from `native/`.

On iOS, tvOS, visionOS and WebAssembly the native library is linked statically. In Unity, the binding imports it
accordingly on these platforms.

## Example

A server that moves a player and a client that draws it. `Transport` and `Draw` are provided by the application.

```csharp
using System;
using System.Runtime.InteropServices;
using Netick;

struct PlayerState
{
    public int X, Y;
}

class Game
{
    const int PlayerType = 1;

    NetickWorld    _world;
    long           _remote;   // the client on the server, the server on the client
    NetickEntityId _player;

    public void Start(bool isServer)
    {
        NetickConfigData config = NetickWorld.DefaultConfig();
        config.LocalPeer = isServer ? 0u : 1u;   // unique per peer

        _world  = new NetickWorld(in config);
        _remote = _world.AddConnection(new NetworkPlayerId(isServer ? 1 : 0));
        if (isServer)
            _player = _world.CreateEntity(Marshal.SizeOf<PlayerState>(), PlayerType);
    }

    public void Tick(bool isServer)
    {
        // receive packets
        while (Transport.Receive(out byte[] packet))
            _world.Recv(_remote, packet, Transport.Seconds);

        // handle events; the client receives the server's player here
        while (_world.PollEvent(out NetickEvent e))
            if (e.Type == NetickEventType.Spawned && e.EntityType == PlayerType)
                _player = e.Entity;

        // the server writes the state and the client reads it
        if (isServer)
            MemoryMarshal.AsRef<PlayerState>(_world.State(_player)).X += 1;
        else if (_world.IsReadableEntity(_player))
            Draw(MemoryMarshal.Read<PlayerState>(_world.State(_player)));

        // step the world and send the resulting packets
        _world.Step();
        while (_world.PopSend(_remote, out ReadOnlySpan<byte> datagram))
            Transport.Send(datagram);
    }

    public void Stop() => _world.Dispose();
}
```

[examples/csharp](../examples/csharp) contains a complete program. The [native core manual](../docs/core/index.md)
describes each subsystem. C# names follow the C names, for example `NetickWorld.CreateEntity` for `NkEntityCreate`.

`NetickWorld` is a value type that identifies a world, and copies refer to the same world. Dispose it once. A native
library with a different ABI version is rejected on first use.
