# TrenchBroom setup

1. Build the project so `build/mapc` exists. Then export the textures:

   ```bash
   ./build/mapc --export-textures trenchbroom/Gloomvault/textures/gloomvault
   ```

2. Copy (or symlink) `trenchbroom/Gloomvault` into TrenchBroom's user games folder.
   On macOS that folder is `~/Library/Application Support/TrenchBroom/games/`:

   ```bash
   ln -s "$PWD/trenchbroom/Gloomvault" "$HOME/Library/Application Support/TrenchBroom/games/Gloomvault"
   ```

3. In TrenchBroom open Preferences → Games → Gloomvault, and set the game path to this
   folder's `trenchbroom/Gloomvault` directory (it contains `textures/`).

4. Save maps in `maps/`. Compile and play:

   ```bash
   ./build/mapc maps/mymap.map && ./build/gloomvault +map mymap
   ```

   `cmake --build build` also recompiles every `maps/*.map` that changed.

Special textures: `clip` (invisible, collision only) and `skip` (face not drawn).
