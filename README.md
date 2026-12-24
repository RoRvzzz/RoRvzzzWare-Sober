# RoRvzzzWare-Sober

![RoRvzzz-Ware UI](preview.png)

> [!IMPORTANT]
>  **Roblox Android `2.748.0.1527` (x86_64, `libroblox.so` build-id `00ce2627`)** running under **Sober** (`org.vinegarhq.Sober`). **It likely will not be updated past this version.**


sUNC may not be 100 might fix idk
Also auto updater doesnt have sig check

## Dependencies (Linux x86_64)

- `cmake`, `gcc`/`g++` (C++20), `pkg-config`
- `dbus-1` (`libdbus-1-dev`), `wayland-client` (`libwayland-dev`), `libcurl` (`libcurl4-openssl-dev`), `libzstd` (`libzstd-dev`)

## Quick Build & Launch

1. **Build the module:**
   ```bash
   cmake -S Module -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j$(nproc)
   ```

2. **Install the module and the [Tovek](https://github.com/Kiet1308/Tovek) decompiler (downloaded by the build) into Sober's data directory:**
   ```bash
   install -m0755 build/libroblox_module.so ~/.var/app/org.vinegarhq.Sober/data/sober/libroblox_module.so
   install -m0755 build/decompiler-linux ~/.var/app/org.vinegarhq.Sober/data/sober/decompiler-linux
   ```

3. **Launch Sober with `LD_PRELOAD`:**
   ```bash
   flatpak run --env=LD_PRELOAD=/var/data/sober/libroblox_module.so org.vinegarhq.Sober
   ```
   Or use `./sober-launch.sh` (or compile `Injector/fd_launch.c` if needed: `gcc -O2 Injector/fd_launch.c -o fd_launch`).

4. **Workspace & Autoexec:**
   - Scripts/workspace: `~/.var/app/org.vinegarhq.Sober/data/RoRvzzzWare/Workspace`
   - Autoexec: `~/.var/app/org.vinegarhq.Sober/data/RoRvzzzWare/autoexec`

## module is from https://github.com/llevel/dihh !!!!!!!!!!!!! ported with a ton of changes to work with android  roblox
