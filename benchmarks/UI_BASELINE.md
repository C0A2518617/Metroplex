# UI Performance Baseline

The player UI is generated as one CPU mesh and submitted as one DirectX 12 draw call. `Dx12Renderer::FrameMetrics` records `ui_draw_calls` and `ui_vertices`; the DX12 smoke log reports both values with total CPU/GPU frame time.

Current baseline scenarios:

| Scenario | Expected UI draws | Notes |
|---|---:|---|
| HUD + build panel | 1 | Left rail, lower HUD, contextual tool panel |
| Data view | 1 | Adds the labelled low/high legend; world overlay remains a separate preview draw |
| Notification stress | 1 | Display is bounded to the newest three deduplicated messages |

The mesh is rebuilt from a read-only presentation each frame. Memory is bounded by the fixed control count, 38-character feedback limit, and three notification rows. Layout and mesh determinism are covered by unit tests at 720p, 1080p, 1440p, and 4K.
