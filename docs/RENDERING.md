# Rendering

The first renderer is DirectX 12 only. `engine/graphics/rhi` defines the backend-neutral resource vocabulary: `RenderDevice`, `Buffer`, `Texture`, `CommandList`, `Pipeline`, and `Swapchain`. `engine/graphics/dx12` owns device creation, command queue/list, allocators, render targets, fence synchronization, resize, clear, Present, and the first triangle pipeline. The renderer's vertex buffer is created through the RHI `BufferDesc` API and backed by a DX12 upload resource.

Debug builds enable the DirectX 12 debug layer when the SDK provides it. GPU-based validation is optional and can be enabled with `-DMETROPLEX_ENABLE_GPU_VALIDATION=ON`. The current pipeline is intentionally small: a root signature with no parameters, a position/color vertex layout, and HLSL vertex/pixel shaders. HLSL compilation is reproducible through the CMake shader target, and compiled shader bytecode is copied beside the executable.
