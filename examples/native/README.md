# Native loopback example

`basic_loopback.c` creates a server world and a client world in one process, replicates one entity, and checks that the
client receives it. The datagrams are passed in memory.

```text
cmake -S . -B build
cmake --build build --config Release
```

Run `netick_example` from the build folder.
