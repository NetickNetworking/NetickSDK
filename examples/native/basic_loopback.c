#include "netick.h"

#include <stdio.h>

static void Forward(NkWorldId from, NkConnId fromConn, NkWorldId to, NkConnId toConn)
{
    NkDatagram datagram;
    while (NkConnectionPopSend(from, fromConn, &datagram))
        NkConnectionRecv(to, toConn, datagram.Data, datagram.Length, -1.0);
}

static int CreateWorld(const NkConfig* config, NkWorldId* out)
{
    const char* error = NkConfigValidate(config);
    if (error != NULL) {
        fprintf(stderr, "invalid Netick configuration: %s\n", error);
        return 0;
    }
    *out = NkWorldCreate(config);
    if (!NkWorldIsValid(*out)) {
        fprintf(stderr, "Netick world allocation failed\n");
        return 0;
    }
    return 1;
}

int main(void)
{
    NkConfig serverConfig;
    NkConfigDefault(&serverConfig);
    serverConfig.MaxPeers = 2;
    serverConfig.MaxEntities = 64;
    NkConfig clientConfig = serverConfig;
    serverConfig.LocalPeer = 0;
    clientConfig.LocalPeer = 1;

    NkWorldId server = {0, 0};
    NkWorldId client = {0, 0};
    if (!CreateWorld(&serverConfig, &server) || !CreateWorld(&clientConfig, &client)) {
        NkWorldDestroy(client);
        NkWorldDestroy(server);
        return 1;
    }

    NkConnId serverToClient = NkWorldAddConnection(server, 1);
    NkConnId clientToServer = NkWorldAddConnection(client, 0);
    if (serverToClient == NK_INVALID_CONN || clientToServer == NK_INVALID_CONN) {
        fprintf(stderr, "Netick connection setup failed\n");
        NkWorldDestroy(client);
        NkWorldDestroy(server);
        return 1;
    }

    NkEntityId player = NkEntityCreate(server, 3 * sizeof(int32_t), 0, 0, 1, 0, NULL);
    if (!NkEntityIsValid(server, player)) {
        fprintf(stderr, "Netick entity capacity exhausted\n");
        NkWorldDestroy(client);
        NkWorldDestroy(server);
        return 1;
    }
    int32_t* state = (int32_t*)NkEntityState(server, player);
    state[0] = 10;
    state[1] = 20;
    state[2] = 30;

    for (int tick = 0; tick < 3; ++tick) {
        NkWorldStep(server, 1);
        Forward(server, serverToClient, client, clientToServer);
        NkWorldStep(client, 1);
        Forward(client, clientToServer, server, serverToClient);
    }

    int received = 0;
    NkEventBatch batch;
    if (!NkWorldBeginEventBatch(client, &batch)) {
        fprintf(stderr, "Netick event dispatch failed (%d)\n", (int)NkWorldGetError(client));
        NkWorldDestroy(client);
        NkWorldDestroy(server);
        return 1;
    }
    int32_t eventCount = batch.Count;
    for (int32_t i = 0; i < eventCount; i++) {
        NkEvent event;
        if (!NkWorldEventAt(client, &batch, i, &event))
            continue;
        if (event.Type == NK_EVENT_SPAWNED) {
            const int32_t* remote = (const int32_t*)NkEntityState(client, event.Entity);
            printf("spawned (%u:%u:%u), state = {%d, %d, %d}\n",
                   event.NetId.BirthPeer, event.NetId.LocalIndex, event.NetId.Generation,
                   remote[0], remote[1], remote[2]);
            received = remote[0] == 10 && remote[1] == 20 && remote[2] == 30;
        }
    }
    NkWorldEndEventBatch(client, &batch);

    NkWorldRemoveConnection(server, serverToClient);
    NkWorldRemoveConnection(client, clientToServer);
    NkWorldDestroy(client);
    NkWorldDestroy(server);
    return received ? 0 : 1;
}
