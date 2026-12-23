#!/usr/bin/env bash

set -euo pipefail

readonly app_id="org.vinegarhq.Sober"
readonly default_module="${HOME}/Downloads/RoRvzzzWare/Sober/Module/build/libroblox_module.so"
readonly destination_dir="${HOME}/.var/app/${app_id}/data/sober"
readonly destination_module="${destination_dir}/libroblox_module.so"

module="${SOBER_MODULE:-${default_module}}"
sober_args=()
extra_env=()

while (($#)); do
    case "$1" in
        --module)
            if (($# < 2)); then
                printf '[sober-launch] --module requires a path\n' >&2
                exit 2
            fi
            module="$2"
            shift 2
            ;;
        --probe) extra_env+=(--env=ORION_OVERLAY_PROBE=1); shift ;;
        --trace) extra_env+=(--env=ORION_PROBE_TRACE=1); shift ;;
        --steps) extra_env+=(--env=ORION_PROBE_STEPS=1); shift ;;
        --vk-debug) extra_env+=(--env=ORION_VKLAYER_DEBUG=1); shift ;;
        --no-port) extra_env+=(--env=ORION_NO_PORT=1); shift ;;
        --no-input) extra_env+=(--env=ORION_NO_INPUT=1); shift ;;
        --no-layer) extra_env+=(--env=VK_LOADER_LAYERS_DISABLE=VK_LAYER_ORION_overlay); shift ;;
        --log)
            mkdir -p "${HOME}/.var/app/org.vinegarhq.Sober/data/Orion"
            touch "${HOME}/.var/app/org.vinegarhq.Sober/data/Orion/logs.on"
            extra_env+=(--env=ORION_LOG_STDERR=1); shift ;;
        --seh-test) extra_env+=(--env=ORION_SEH_SELFTEST=1); shift ;;
        --)
            shift
            sober_args=("$@")
            break
            ;;
        *)
            sober_args+=("$1")
            shift
            ;;
    esac
done

if [[ ! -f "${module}" ]]; then
    printf '[sober-launch] module not found: %s\n' "${module}" >&2
    printf '[sober-launch] build it with: cmake --build %s\n' \
        "${HOME}/Downloads/RoRvzzzWare/Sober/Module/build" >&2
    exit 1
fi

if [[ "$(head -c 4 "${module}" | od -An -tx1 | tr -d ' \n')" != '7f454c46' ]]; then
    printf '[sober-launch] module is not an ELF file: %s\n' "${module}" >&2
    exit 1
fi

if ! flatpak info "${app_id}" >/dev/null 2>&1; then
    printf '[sober-launch] Flatpak application not installed: %s\n' "${app_id}" >&2
    exit 1
fi

install -D -m 0755 "${module}" "${destination_module}"

decompiler="$(dirname "${module}")/decompiler-linux"
if [[ -f "${decompiler}" ]]; then
    install -m 0755 "${decompiler}" "${destination_dir}/decompiler-linux"
else
    printf '[sober-launch] decompiler-linux not found next to the module, decompile() will not work\n' >&2
fi

printf '[sober-launch] preloading /var/data/sober/libroblox_module.so\n' >&2
exec flatpak run --die-with-parent \
    --env=LD_PRELOAD=/var/data/sober/libroblox_module.so \
    "${extra_env[@]}" \
    "${app_id}" "${sober_args[@]}"
