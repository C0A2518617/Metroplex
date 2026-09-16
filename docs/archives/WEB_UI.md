# Web UI architecture

## Decision

WebView2 is the authoritative player-facing presentation. C++ remains
authoritative for simulation state, validation, commands, persistence,
selection, and world interaction. HTML, CSS, and JavaScript may own layout,
local animation, transient form state, and accessibility metadata only.

The native DX12 UI mesh remains buildable as a startup fallback and for renderer
benchmarks. `metroplex_web_ui_probe` validates the document in isolation, while
the normal WebView2 Release build provides the playable integration without a
launch flag.

## Production boundary

The intended bridge is narrow and asynchronous:

```text
C++ PlayerUiPresentation -- JSON snapshot/patch --> WebView2 DOM
C++ PlayerCommandQueue    <-- semantic command --- WebView2 DOM
```

Snapshots publish a protocol version and capability flags. Modular feature
code accesses the native host only through the typed bridge adapter under
`workplace/ui/src/bridge`; direct `window.chrome.webview` access remains only
in transitional legacy code. The migration structure and invariants are
documented in `docs/UI_ARCHITECTURE.md`.

JavaScript must not calculate or commit money, population, tax, construction,
simulation, save-game, or entity state. DOM element identifiers are not native
command identifiers. Messages use versioned semantic names and malformed or
out-of-range commands are rejected in C++.

Normal HUD snapshots should be limited to 5-10 Hz. Notifications and panel
changes are event-driven. CSS hover and transitions remain local to the page.
Large tables and chart series are sent only while their screen is visible.

## Rendering and input plan

A production overlay should use `ICoreWebView2CompositionController`, not a
full-window child controller. Native code decides whether each pointer event is
sent to the WebView or to the existing camera/world tools. Text entry explicitly
transfers keyboard focus; Escape and global game commands retain native routing.
Road previews, zoning brushes, selection outlines, and heatmaps remain DX12.

The current playable prototype uses the simpler child controller. JavaScript
forwards pointer, wheel, and keyboard input from transparent city regions to
the existing Win32 input state. Toolbar actions are converted to semantic C++
controls, and a 10 Hz native snapshot updates population, cash, balance, and
speed. The WebView layer is kept visible as the player UI; it cannot be toggled
into a legacy native presentation during normal play.

This is intentionally an intermediate implementation. A shipping overlay
should use the composition controller so native code owns hit routing without
depending on browser event forwarding.

All shipping content is local and immutable. WebView2 maps the staged
`web_ui` directory to the private `https://metroplex.local/` virtual host so
HTML, scripts, and CSS mask atlases share one secure origin; direct `file://`
navigation is not used. Incoming messages are accepted only from that origin.
Production configuration must
disable arbitrary navigation, new windows, downloads, default context menus,
and DevTools, and must validate the origin and schema of every web message.

UI icons are also local compiled content. `metroplex_asset_compiler` derives a
PNG mask atlas and semantic JavaScript metadata from the same native `.masset`
used by DX12. The WebView never reads source SVG; see `docs/UI_ICONS.md`.

## Release confidence checks

The WebView2 player UI should ship only when measurements demonstrate:

- Correct layout and Japanese IME at 1080p, 1440p, 4K, and supported DPI scales.
- Correct resizing, fullscreen transitions, Alt+Tab, focus, and shutdown.
- No lost world clicks, camera gestures, wheel input, or keyboard shortcuts in
  transparent page regions.
- Stable CPU/GPU frame time and an explicitly accepted memory/process budget.
- A verified fallback when the Evergreen Runtime is missing or fails to start.
- UI-inclusive screenshot and regression capture independent of the raw DX12
  backbuffer capture.
- Verified appearance of translucent panels. CSS `backdrop-filter` must not be
  assumed to blur a separately composed DX12 surface; use tinted acrylic or a
  native blur layer if the spike disproves it.
- WebView process failure does not corrupt simulation state or save data.

## Migration order

The WebView path now owns statistics, finance, settings, menus, notifications,
side panels, and the persistent HUD. Keep the native backend buildable as a
fallback until WebView2 startup and release coverage are ubiquitous.
