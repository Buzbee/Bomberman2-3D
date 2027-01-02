# Runtime patches

This repo's changes to the submodules, applied by `apply.cmake` when `CMakeLists.txt` configures.

- `rt64-stereo-and-texture-packs.patch`: stereoscopic 3D (a second pass per frame for the other eye, the packings,
  Auto Convergence, ghost reduction, 3D gamma, Leia SR through `bm64u2_leia_sr.dll`), and GLideN64 (Rice) texture name
  matching, ported from Rayman 2: Recompiled's RT64 patches.
- `plume-1-image-to-buffer-readback.patch`: the texture-to-buffer copy Auto Convergence reads the depth with.
- `RecompFrontend-stereo-and-texture-packs.patch`: the stereo settings reach the renderer, the menus are shown to both
  eyes, Save State and Load State are bound in the Controls tab, the launcher lets go of the mouse hover for the controller, the Mods menu accepts `.htc` and `.hts` files, and
  `recompui::renderer::apply_pending_changes` does both for this game's own render context.

- `N64ModernRuntime-save-states.patch`: the runtime's save states, as in Rayman 2: Recompiled, with
  `stack_signature` for this game's process coroutines (`src/game/save_states.cpp`).
