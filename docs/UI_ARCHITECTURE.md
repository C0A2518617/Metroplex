# Player UI architecture

Metroplex treats its WebView player UI as a versioned client of the native
simulation. C++ remains authoritative for simulation, validation, prices,
commands, persistence, selection, and world interaction. The Web UI owns
layout, accessibility, presentation state, and temporary form state.

## Runtime layers

```text
C++ simulation
    <-> versioned WebView message protocol
bridge adapter
    -> authoritative snapshot store
    -> UI session store
    -> draft/form stores
feature registry
    -> HUD / context tray / inspector / notification / modal layers
```

`workplace/final.html` is the stable host document. It contains the legacy DOM
surface while feature slices are migrated. Legacy presentation and behavior
live in `workplace/styles` and `workplace/legacy`; new feature source lives in
`workplace/ui/src` and is compiled to the staged `web_ui/app` directory.

The modular application uses strict TypeScript, React, and Vite. Features below
`src/features/*/index.tsx` are discovered at build time and register a stable
feature ID plus their component. Adding a feature must not require branching in
the application shell.

## State ownership

- Authoritative state is a read-only reflection of a versioned native snapshot.
- Session state includes selected tabs, expanded details, and other disposable
  presentation choices.
- Draft state includes form input and incomplete construction gestures. It must
  not be replaced by an unrelated native snapshot.

Only the bridge adapter may use `window.chrome.webview`. Feature components send
stable semantic command IDs through the adapter. Visible Japanese or English
labels are never command identifiers.

During protocol migration, commands include both a typed `payload` and the same
fields at the top level. Native parsing continues to accept the compatibility
shape. Snapshots publish `protocolVersion` and capability flags. Future
protocol changes should be additive within a version and introduce a new
version before removing fields.

## Feature boundaries

- A feature may import shared components, bridge types, stores, and tokens.
- A feature must not query or mutate another feature's DOM.
- Simulation-derived values are not calculated or committed in JavaScript.
- Construction catalogs use stable IDs and separate dynamic native values from
  localized presentation metadata.
- Layer priority is centralized; features do not invent global z-index values.
- Runtime dependencies are bundled. The shipped WebView never uses the network.

## Build and verification

The mandatory `web-ui-release` build installs exact dependencies from
`package-lock.json`, type-checks the modular UI, runs its unit tests, builds the
bundle, and stages both modular and transitional legacy assets. The Python Web
UI verifier checks the resulting runtime tree and bridge contract.

Do not edit staged files below `build/`. Source changes belong below
`workplace/`, and acceptance uses:

```powershell
build.bat test
```

## Migration status

1. Baseline verification remains active for the existing product surface.
2. CSS and legacy JavaScript have been extracted from the host document.
3. The typed bridge, state separation, feature discovery, and build pipeline are
   active.
4. Transport is the first migrated context feature. Rail tools are grouped into
   track, station/depot, and service categories with progressive disclosure.
5. Roads, zoning, construction, management screens, and the persistent HUD
   remain operational through the legacy adapter and can migrate independently.
6. The legacy directories may be deleted only after the last feature has moved
   and equivalent visual/input regression coverage exists.
