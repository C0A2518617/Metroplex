# Rendering

The first renderer is DirectX 12 only. `engine/graphics/rhi` defines the backend-neutral resource vocabulary: `RenderDevice`, `Buffer`, `Texture`, `CommandList`, `Pipeline`, and `Swapchain`. `engine/graphics/dx12` owns device creation, command queue/list, allocators, render targets, fence synchronization, resize, clear, and Present.

Debug builds enable the DirectX 12 debug layer when the SDK provides it. GPU-based validation is optional and can be enabled with `-DMETROPLEX_ENABLE_GPU_VALIDATION=ON`. The current window clear loop is intentionally simpler than a full triangle pipeline; HLSL compilation is already reproducible through the CMake shader target.
