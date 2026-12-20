// A server's world and a client's in one process: the server writes an entity, and the client sees it spawn.
// In a game each runs in its own process, and Forward is the transport.
//   dotnet run
using System;
using System.Runtime.InteropServices;
using Netick;

const int PlayerType = 1;

NetickConfigData config = NetickWorld.DefaultConfig();
config.LocalPeer = 0;
using var server = new NetickWorld(in config);
config.LocalPeer = 1;
using var client = new NetickWorld(in config);

long serverToClient = server.AddConnection(new NetworkPlayerId(1));
long clientToServer = client.AddConnection(new NetworkPlayerId(0));

NetickEntityId player   = server.CreateEntity(Marshal.SizeOf<PlayerState>(), PlayerType);
int            received = 0;

for (int tick = 0; tick < 3; tick++)
{
    ref PlayerState state = ref MemoryMarshal.AsRef<PlayerState>(server.State(player));
    state.X += 10;
    state.Y =  20;

    server.Step();
    Forward(server, serverToClient, client, clientToServer);
    client.Step();
    Forward(client, clientToServer, server, serverToClient);

    while (client.PollEvent(out NetickEvent e))
    {
        if (e.Type == NetickEventType.Spawned)
        {
            PlayerState seen = MemoryMarshal.Read<PlayerState>(client.State(e.Entity));
            Console.WriteLine($"spawned {e.NetId.BirthPeer}:{e.NetId.LocalIndex}, state = {seen.X}, {seen.Y}");
            received++;
        }
    }
}

return received == 1 ? 0 : 1;

static void Forward(NetickWorld from, long fromConnection, NetickWorld to, long toConnection)
{
    while (from.PopSend(fromConnection, out ReadOnlySpan<byte> datagram))
        to.Recv(toConnection, datagram);
}

internal struct PlayerState
{
    public int X, Y;
}
