# Tabler Icons provenance

- Component: Tabler Icons
- Purpose: source artwork for Metroplex UI icons
- Upstream: https://github.com/tabler/tabler-icons
- Release: `v3.46.0`
- Commit: `8ac7d81b72ece11072ef25ea9fd92e80c6f3c9fc`
- Retrieved from: `https://raw.githubusercontent.com/tabler/tabler-icons/8ac7d81b72ece11072ef25ea9fd92e80c6f3c9fc/`
- License: MIT
- Copyright: `Copyright (c) 2020-2026 Paweł Kuna`
- License SHA-256: `b740a1d46122672da62833e97f7e7c8a13fa85cbc7445b584b297cc00dde93db`
- Selected source location: `assets_source/ui/icons/tabler/outline/`
- Selection manifest: `assets_source/ui/icons/icon_manifest.inc`
- Update tool: `tools/update_ui_icons.py`

Only manifest-selected SVGs are vendored. The normal Metroplex build never
contacts the network. Run `python3 tools/update_ui_icons.py --fetch` explicitly
to retrieve the pinned upstream files and license, then run the tool without
`--fetch` for offline validation.

The upstream `LICENSE` file beside this README is stored byte-for-byte and must
be included with distributions containing the icons or derived icon atlases.
