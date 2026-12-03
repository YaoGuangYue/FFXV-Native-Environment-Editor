# Third-party build dependencies

The source package does not contain third-party binaries. CMake fetches pinned source releases at build time:

- Dear ImGui `v1.91.9b` — in-game immediate-mode UI and Win32/DX11 backends.
- MinHook `v1.3.4` — D3D11 Present/ResizeBuffers hooks.
- Lua `5.4.9` — embedded scripting runtime.

Their upstream licenses apply to those components. System fonts are loaded from the user's Windows installation at runtime; no font files are redistributed.
