# RoRvzzzWare-Sober

note: Int gui (only interface) has some issues with mouse not rendering  over and typing in the codebox will be fixed soon

> [!IMPORTANT]
> **Frozen / Unmaintained Release:** This repository is a one-time open-source snapshot targeting **Roblox Android `2.748.0.1527` (x86_64, `libroblox.so` build-id `00ce2627`)** running under **Sober** (`org.vinegarhq.Sober`). **It will not be updated past this version.**

## Dependencies (Linux x86_64)

- `cmake`, `gcc`/`g++` (C++20), `pkg-config`
- `dbus-1` (`libdbus-1-dev`), `wayland-client` (`libwayland-dev`), `libcurl` (`libcurl4-openssl-dev`), `libzstd` (`libzstd-dev`)

## Quick Build & Launch

1. **Build the module:**
   ```bash
   cmake -S Module -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j$(nproc)
   ```

2. **Install `libroblox_module.so` into Sober's data directory:**
   ```bash
   install -m0755 build/libroblox_module.so ~/.var/app/org.vinegarhq.Sober/data/sober/libroblox_module.so
   ```

3. **Launch Sober with `LD_PRELOAD`:**
   ```bash
   flatpak run --env=LD_PRELOAD=/var/data/sober/libroblox_module.so org.vinegarhq.Sober
   ```
   Or use `./sober-launch.sh` (or compile `Injector/fd_launch.c` if needed: `gcc -O2 Injector/fd_launch.c -o fd_launch`).

4. **Workspace & Autoexec:**
   - Scripts/workspace: `~/.var/app/org.vinegarhq.Sober/data/RoRvzzzWare/Workspace`
   - Autoexec: `~/.var/app/org.vinegarhq.Sober/data/RoRvzzzWare/autoexec`
