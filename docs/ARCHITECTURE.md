# Architecture

Metroplex is split into platform-neutral engine code, a thin RHI, and backend/platform implementations.

```text
Game / simulation / tools
            |
            v
     Platform-neutral engine
            |
            v
           RHI
            |
            v
     DirectX 12 backend
```

`engine/platform/windows` owns Win32 types. `engine/graphics/dx12` owns DirectX 12 types. World, economy, transport, and simulation code must not include Windows or DX12 headers. A future backend can implement the RHI without changing those systems.

The initial architecture favors contiguous data, batches, chunk boundaries, simulation LOD, and measurement. New abstractions should earn their place through a concrete use case.
