#!/usr/bin/env bash
# Longshot Oberon: builds the PS5 title folder PPSA93339 from your own game file, on Linux, Ubuntu under WSL, or macOS.
#
#   ./build.sh [your game.nup] [--jobs N] [--out DIR] [--skip-hash-check]
#
# With no game file named, the .nup beside build.sh is used (put your game.nup in this folder and run ./build.sh).
#
# Everything the build needs comes in deps/ (the release zip): clang/lld 18, Python with its packages, the PS5 payload
# SDK, RADV (PS5_Mesa) and PS5_Vulkan's link tools, FFmpeg, zstd, the Vulkan headers. Nothing is
# downloaded and nothing needs installing. The only input is your game file: T2NhcmluYSBvZiBUaW1lIE5TMg==
# 1.1.1 as a .nup. Its title and update, the hashes the .nup holds for each file the build reads, and the
# game's program (EXEFS_SHA256 below) are checked before anything is built.
#
# A step that is done is not done again: after an interrupted run, run it again. Nothing made from your game leaves
# work/ and dist/.
#
# --jobs N           compile N files at once (default: one per 6 GB of memory, at most your cores)
# --out DIR          also copy the finished PPSA93339 folder into DIR
# --skip-hash-check  on by default since 3.0.0 (see below); still taken, it changes nothing
#
# -----------------------------------------------------------------------------------------------------
# DISTRIBUTION NOTICE
#
# This builds a PORT. It contains no game data. The only lawful and supported use is to build it, yourself,
# from a copy of the game you own and dumped yourself, and run it on your own console.
#
# Distributing this project already built — as a PKG, an FPKG, or an archive of the whole project with the
# game included — distributes that copyrighted game to people who do not own it. That is piracy, and it is
# not endorsed by this project's author, whatever form it takes. Keep the credits intact; do not pass the
# work off as an original or anonymous build.
# -----------------------------------------------------------------------------------------------------
set -euo pipefail
# (macOS) Which platform this is: the toolchain comes from Homebrew there, not from deps/, and a few tools differ
is_macos=; [[ $(uname -s) == Darwin ]] && is_macos=1
ncores() { if command -v nproc > /dev/null 2>&1; then nproc; else sysctl -n hw.ncpu; fi; }
# (3.0.1, issue 13) sort and comm in one byte order whatever the system's locale: with en_US.UTF-8, link.sh's comm
# found sort's output "not in sorted order" and the link stopped
export LC_ALL=C

TITLE_ID=PPSA93339
VERSION=4.6.0
# (the game's program as the build lifts it, decompressed: the same from any good dump of 1.1.1)
EXEFS_SHA256="2591fb99008d0814f8056c3f36b36790048ed857ff0ae2bb3a4c1e37b960a4de  main
94c154d83cbaca00d092958cc2b3a0494d7308fe49de8cb33ece7e9e67303ea7  main.npdm
219f25ef4a64a704e86dacfeb25d9e8977045f2145e629268b94baf34d5e0bbe  rtld
3ae3cd4cf340d72bdaba9e6f66016a74c1eae13737a5f7299375ed6654b9b1c5  sdk
0d32c4bdbcfcfa1c4110c37eff18eaf70061a55090b7fedc741a2e37224065ba  subsdk0"

die() { printf '\nbuild: %s\n' "$*" >&2; exit 1; }
step() { printf '\n==> %s\n' "$*"; }
note() { printf '    %s\n' "$*"; }

# (3.0.0) The hash check is skipped by default: players with good dumps were told theirs was wrong. The build says so when it
# starts. A damaged dump then shows up in the game itself (crashes or wrong pictures), not here
game= out= jobs= skip_hash=1
while (( $# )); do
    case $1 in
        --jobs) jobs=${2:?--jobs takes a number}; shift ;;
        --out) out=${2:?--out takes a folder}; shift ;;
        --skip-hash-check) skip_hash=1 ;;
        -h | --help) sed -n '2,18p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        -*) die "unknown option $1 (--help lists them)" ;;
        *) game=$1 ;;
    esac
    shift
done
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
if [[ -z $game ]]; then   # (NUP1: the .nup beside build.sh, when none is named)
    shopt -s nullglob nocaseglob
    nups=("$root"/*.nup)
    shopt -u nullglob nocaseglob
    (( ${#nups[@]} )) || die "no game file: put your game.nup beside build.sh, or name it: ./build.sh <your game.nup> [--jobs N] [--out DIR]"
    (( ${#nups[@]} == 1 )) || die "more than one .nup beside build.sh (${nups[*]##*/}): name the one to use: ./build.sh <your game.nup>"
    game=${nups[0]}
fi
[[ -f $game ]] || die "no such file: $game"
game=$(realpath -- "$game")
deps="$root/deps"
cd "$root"
logs="$root/work/logs"
mkdir -p "$logs"

run() {   # log-name command...: quiet while it works, the end of its log when it fails
    local log="$logs/$1.log" start=$SECONDS
    shift
    "$@" > "$log" 2>&1 || { tail -n 40 "$log" >&2; die "that step failed; the whole log: $log"; }
    note "done in $(( SECONDS - start )) s"
}

step "this PC"
[[ -n $is_macos || ( $(uname -s) == Linux && $(uname -m) == x86_64 ) ]] ||
    die "this builds on x86-64 Linux (or Ubuntu under WSL), or on macOS: see 'Build on macOS' in the README"
if [[ -n $is_macos ]]; then
    # (the release zip's deps/llvm and deps/python are Linux binaries: on macOS those come from Homebrew)
    [[ -d $deps/ps5-payload-sdk && -d $deps/PS5_Vulkan ]] ||
        die "deps/ is missing or incomplete: build from the release zip (longshot-oberon-*.zip), which carries it"
else
    [[ -d $deps/llvm && -d $deps/python && -d $deps/ps5-payload-sdk && -d $deps/PS5_Vulkan ]] ||
        die "deps/ is missing or incomplete: build from the release zip (longshot-oberon-*.zip), which carries it"
fi
# (macOS) sha256sum is GNU coreutils', not part of the system: Homebrew's coreutils names it gsha256sum. The function
# keeps every call below as it is (--check and a here-string included)
if [[ -n $is_macos ]] && ! command -v sha256sum > /dev/null 2>&1; then
    command -v gsha256sum > /dev/null 2>&1 ||
        die "sha256sum is needed on macOS: brew install coreutils (it brings gsha256sum)"
    sha256sum() { gsha256sum "$@"; }
fi
for command in bash tar sha256sum awk sed sort comm find cp; do
    command -v "$command" > /dev/null || die "$command is needed (it is part of every Linux system's base tools)"
done
case $root in
    /mnt/[a-z]/*) note "warning: $root is on a Windows drive: the build is several times slower there. Unzip into your"
                  note "Linux home folder (cd ~) for a faster build." ;;
esac
# (a zip unpacked by another tool may lose the executable bits: given back here)
if [[ -n $is_macos ]]; then
    find "$deps/ps5-payload-sdk/bin" "$deps/PS5_Vulkan/build/host" "$deps/PS5_Vulkan/tooling" \
        "$deps/PS5_Vulkan/tools" "$root/ps5/tools" -type f -exec chmod +x {} + 2> /dev/null || true
    # (macOS) llvm-ar, llvm-objcopy, llvm-profdata and ld.lld come from Homebrew's llvm and lld
    llvm_bin=${PS5_LLVM_BIN:-$(brew --prefix llvm 2> /dev/null || true)/bin}
    lld_bin=$(brew --prefix lld 2> /dev/null || true)/bin
    [[ -x $llvm_bin/clang && -x $lld_bin/ld.lld ]] ||
        die "macOS: Homebrew's LLVM and LLD are needed: brew install llvm lld (or set PS5_LLVM_BIN to their bin)"
    export PATH="$llvm_bin:$lld_bin:$PATH"
    # (macOS) Homebrew's clang does not look for the macOS SDK by itself: SDKROOT is what tells it where the system
    # headers are (the payload SDK's -isysroot in prospero-clang18 is another one, for the console's target)
    export SDKROOT="${SDKROOT:-$(xcrun --show-sdk-path 2> /dev/null || true)}"
    export PS5_CLANG="${PS5_CLANG:-$llvm_bin/clang}" LLVM_CONFIG="${LLVM_CONFIG:-$llvm_bin/llvm-config}"
else
    find "$deps/llvm/bin" "$deps/python/bin" "$deps/ps5-payload-sdk/bin" "$deps/PS5_Vulkan/build/host" "$deps/PS5_Vulkan/tooling" \
        "$deps/PS5_Vulkan/tools" "$root/ps5/tools" -type f -exec chmod +x {} + 2> /dev/null || true
    export PATH="$deps/llvm/bin:$deps/python/bin:$PATH"
    export PS5_CLANG="$deps/llvm/bin/clang" LLVM_CONFIG="$deps/llvm/bin/llvm-config"
fi
export PS5_PAYLOAD_SDK="$deps/ps5-payload-sdk" PS5_VULKAN="$deps/PS5_Vulkan"
# (macOS) PS5_Vulkan's ps5-native-tool in the release zip is a Linux binary: build a Mach-O copy from the bundled
# sources into work/tools/ps5-native-tool automatically when needed, unless PS5_NATIVE_TOOL or the bundled one is Mach-O
if [[ -n $is_macos ]]; then
    native_tool=${PS5_NATIVE_TOOL:-$deps/PS5_Vulkan/build/host/ps5-native-tool}
    if [[ -z ${PS5_NATIVE_TOOL:-} ]] && { [[ ! -f $native_tool ]] || ! file -b -- "$native_tool" | grep -q Mach-O; }; then
        native_tool="$root/work/tools/ps5-native-tool"
        if [[ ! -x $native_tool ]] || ! file -b -- "$native_tool" | grep -q Mach-O; then
            native_src="$deps/PS5_Vulkan/tooling/native"
            [[ -f $native_src/native_app_builder.cpp ]] ||
                die "macOS: PS5_Vulkan's ps5-native-tool is missing and its sources are not in $native_src: set PS5_NATIVE_TOOL to a Mach-O build of it"
            mkdir -p "$root/work/tools"
            note "building Mach-O ps5-native-tool from bundled PS5_Vulkan sources"
            run native-tool "$llvm_bin/clang++" -std=c++20 -O2 -I"$native_src" \
                "$native_src/native_app_builder.cpp" "$native_src/elf_object.cpp" \
                "$native_src/sce_module_writer.cpp" "$native_src/self_container.cpp" \
                -lz -o "$native_tool"
        fi
    fi
    [[ -f $native_tool ]] ||
        die "macOS: PS5_Vulkan's ps5-native-tool is missing: set PS5_NATIVE_TOOL to a Mach-O build of it"
    file -b -- "$native_tool" | grep -q Mach-O ||
        die "macOS: $native_tool is not a Mach-O build (the zip carries a Linux one): set PS5_NATIVE_TOOL to a Mach-O ps5-native-tool"
    export PS5_NATIVE_TOOL="$native_tool"
fi
export PS5_DEPS="$deps" LONGSHOT_VERSION="oberon-$VERSION"
# (2026-11-27) The settings this release is built and tested with, as build.cmd sets them: the lifted code's floats as host
# floats (recomp/fp_native.py) and the game's hot code built with the shipped profile. Set either one outside to change it; set it
# empty (RX_FP_NATIVE= PS5_PGO=) for a build without it
# (2026-12-22, TURBO6) RX_FP_NATIVE=2: the float helpers as the host's own instructions in the hot functions too (1: as before).
# GAME_LIFT_FAST=1: the game translated with registers and flags as C locals (recomp/lift_fast.py). ps5/profiles/vk.profdata holds the hot
# functions' counts for that form: GAME_LIFT_FAST=0 builds them without a profile
export RX_FP_NATIVE="${RX_FP_NATIVE-2}" PS5_PGO="${PS5_PGO-$root/ps5/profiles/vk.profdata}" GAME_LIFT_FAST="${GAME_LIFT_FAST-1}"
unset PYTHONPATH PYTHONHOME
if [[ -n $is_macos ]]; then
    if [[ -n ${PS5_PYTHON:-} ]]; then
        python=$PS5_PYTHON
    elif [[ -x $root/.venv/bin/python ]]; then
        python="$root/.venv/bin/python"
    else
        python=python3
    fi
    command -v "$python" > /dev/null 2>&1 || die "macOS: python3 is needed: brew install python@3.12"
    "$python" -c 'import capstone, unicorn, numpy, zstandard, lz4' 2> /dev/null ||
        die "macOS: $python lacks the build's packages: $python -m pip install -r requirements.txt"
else
    python="$deps/python/bin/python3"
    "$python" -c 'import capstone, unicorn, numpy, zstandard, lz4' 2> /dev/null || die "the bundled Python in deps/python does not run"
fi
"$PS5_CLANG" --version > /dev/null 2>&1 || die "clang does not run: $PS5_CLANG"
ulimit -s unlimited 2> /dev/null || ulimit -s 1048576 2> /dev/null || note "warning: the stack size could not be raised (ulimit -s)"
if [[ -r /proc/meminfo ]]; then
    mem_gb=$(awk '/MemTotal/ { printf "%d", $2 / 1048576 }' /proc/meminfo)
else
    mem_gb=$(( $(sysctl -n hw.memsize) / 1073741824 ))
fi
if [[ -z $jobs ]]; then
    jobs=$(( mem_gb / 6 ))
    (( jobs <= $(ncores) )) || jobs=$(ncores)
    (( jobs >= 1 )) || jobs=1
fi
note "ok: $(ncores) cores, $mem_gb GB of memory, $jobs files at once (--jobs)"
(( mem_gb >= 8 )) || note "warning: under 8 GB of memory; under WSL, raise it in %UserProfile%\\.wslconfig (memory=12GB)"

step "your game file"
check="$root/work/.nup-checked"
# (macOS) stat's Linux spelling is -c; the system one is BSD stat, whose is -f
# (UPGRADE1: nup_id omits the file path so reusing work/ after moving or unzipping a new release does not re-extract)
if [[ -n $is_macos ]]; then nup_id="$(stat -f '%z %m' -- "$game")"; else nup_id="$(stat -c '%s %Y' -- "$game")"; fi
mark="$nup_id $game"
if [[ -n $skip_hash ]]; then
    note "not checked: this build runs with --skip-hash-check by default (3.0.0). If the game crashes or shows wrong"
    note "pictures, check your dump first."
elif [[ $(cat "$check" 2> /dev/null) == "$mark" ]]; then
    note "checked already"
else
    note "(if this check fails on a dump you know is good, run the same command again with --skip-hash-check at the end)"
    if ! "$python" -I -X utf8 ps5/tools/check_nup.py "$game" | sed 's/^/    /'; then
        die "$(basename -- "$game") is not a good .nup of the game's version 1.1.1 (see above). If you are sure it is your own good
dump (the check re-reads each file up to five times; a PC with unstable memory, XMP/EXPO on, can fail it), you can try:
    bash build.sh $(printf '%q' "$game") --skip-hash-check
That build is unsupported: a damaged file then shows as crashes or wrong pictures in the game."
    fi
    printf '%s\n' "$mark" > "$check"
fi

exefs_ok() {   # the extracted program is the one this build is for
    [[ -n $skip_hash ]] || (cd "$root/work/game/exefs" 2> /dev/null && sha256sum --quiet --check <<< "$EXEFS_SHA256" > /dev/null 2>&1)
}

step "the game's program: read out of the .nup and translated to C (5 to 15 minutes)"
# (LF1: the lift's passes and their switches are in the key too, so GAME_LIFT_FAST or an A64_* change translates the game again)
lift_env=$(env | grep -E '^(GAME_LIFT_FAST|A64_[A-Z0-9_]+)=' | LC_ALL=C sort | tr '\n' ' ' || true)
lift_hash=$( (sha256sum recomp/lift.py recomp/game_patches.py recomp/split_hot.py ps5/profiles/hot_funcs_longshot_v4.txt \
    recomp/fastfp.py recomp/fastvec.py recomp/vecfp.py recomp/fpxkeep.py recomp/cmpflags.py recomp/guest_locals.py recomp/lift_fast.py \
    recomp/scalarfp.py recomp/chunks.py recomp/ran_funcs.txt recomp/game_shadow.py; printf '%s\n' "$lift_env") | sha256sum | cut -c1-16)
lift_mark="$nup_id $lift_hash"
lift_done=$(cat work/lift/.done 2> /dev/null || true)
if [[ -f work/lift/sa/gen/a64_table.c && -f work/lift/sa/image/image.bin && ( $lift_done == "$lift_mark" || ( $lift_done == "$nup_id "* && $lift_done == *" $lift_hash" ) ) ]]; then
    note "done already, from this file"
else
    rm -f work/lift/.done
    for attempt in 1 2 3; do
        rm -rf -- "$root/work/game"
        run game-extract "$python" -I -u -X utf8 recomp/nup.py "$game" --only exefs --extract "$root/work/game"
        exefs_ok && break
        note "the extracted program does not match its hash (attempt $attempt): extracting it again"
        (( attempt < 3 )) || die "the game's program never extracted right: not the game's version 1.1.1, or this PC's memory is unstable"
    done
    mkdir -p "$root/work/lift/image"
    GAME_WORK="$root/work/lift" A64_HOT_FUNCS="$root/ps5/profiles/hot_funcs_longshot_v4.txt" A64_HOT_CHUNK=1 \
        run game-lift "$python" -I -u -X utf8 recomp/lift.py --standalone --write --exefs "$root/work/game/exefs" --work "$root/work/lift"
    lift_fast_lc=$(printf '%s' "${GAME_LIFT_FAST:-}" | tr '[:upper:]' '[:lower:]')
    if [[ -n ${GAME_LIFT_FAST:-} && $lift_fast_lc != 0 && $lift_fast_lc != false && $lift_fast_lc != off && $lift_fast_lc != no ]]; then   # (LF1: every patch made again, recomp/lift_guard.py)
        "$python" -I recomp/lift_guard.py "$logs/game-lift.log" || die "the lift with GAME_LIFT_FAST lost a game patch (above): build with GAME_LIFT_FAST=0"
    fi
    run game-split-hot "$python" -I recomp/split_hot.py work/lift/sa/gen 16   # (TURBO10, GC1: 161 MB of C, in 16 pieces)
    run game-patches "$python" -s -E recomp/game_patches.py work/lift/sa/gen
    printf '%s\n' "$lift_mark" > work/lift/.done
fi

step "the game's shader list and button prompts, from its files (5 to 10 minutes)"
romfs="$root/work/romfs"
assets="$root/work/assets"
# (UPGRADE1: shader list, button prompts and loading icon each carry their own script stamp, so an upgrade that updates
# prompts or the loading icon regenerates only those in seconds instead of keeping stale 3.2.0 assets or re-extracting Shader/)
shader_hash=$(sha256sum recomp/shader_census.py | cut -c1-16)
assets_mark="$nup_id $shader_hash"
prompts_hash=$( (sha256sum recomp/prompt_assets.py recomp/prompt_faces.py recomp/prompt_draw.py recomp/prompt_keys.py host/prompts.c; \
    find recomp/prompt_faces -type f -name '*.png' 2> /dev/null | LC_ALL=C sort | while IFS= read -r f; do sha256sum "$f"; done) | sha256sum | cut -c1-16)
prompts_mark="$nup_id $prompts_hash"
icon_hash=$(sha256sum recomp/loading_icon.py | cut -c1-16)
icon_mark="$nup_id $icon_hash"
assets_done=$(cat "$assets/.done" 2> /dev/null || true)
if [[ -f $assets/longshot_shaders.bin && ( $assets_done == "$assets_mark" || ( $shader_hash == 330ff756fb5f6e19 && $assets_done == "$nup_id "* ) ) ]]; then
    note "shader list done already, from this file"
else
    rm -rf -- "$assets" "$romfs"
    mkdir -p "$assets"
    run game-romfs "$python" -I -u -X utf8 recomp/nup.py "$game" --only romfs --extract "$root/work/romfs-extract" \
        --romfs-parts "Shader/,Layout2Shader/,Lib/,Movie/Ndve/,Effect/,Pack/ZsDic.pack.zs,System/Resource/,UI/Layout2Archive/,Font2/"
    found=$(find "$root/work/romfs-extract" -maxdepth 3 -type d -name romfs | head -1)
    [[ -n $found ]] || die "the .nup's romfs was not extracted; the log: $logs/game-romfs.log"
    heads=$(find "$root/work/romfs-extract" -maxdepth 3 -name romfs_zstd_heads.txt | head -1)
    if [[ -n $heads ]] && (( $(wc -l < "$heads") > 1 )); then
        die "game files failed their hashes as they were extracted ($heads lists them): run again; if it repeats, this PC's memory is unstable"
    fi
    mv -- "$found" "$romfs"
    rm -rf -- "$root/work/romfs-extract"
    run shader-list "$python" -I -X utf8 recomp/shader_census.py "$romfs" --out "$assets/longshot_shaders.bin"
    # (without the prompts the game is built all the same and shows the Switch's icons)
    if "$python" -I -X utf8 recomp/prompt_assets.py --romfs "$romfs" --out "$assets/prompts" > "$logs/prompts.log" 2>&1; then
        printf '%s\n' "$prompts_mark" > "$assets/.prompts.done"
        note "button prompts made"
    else
        rm -rf -- "$assets/prompts" "$assets/.prompts.done"
        note "warning: the button prompts were not made (the log: $logs/prompts.log)"
    fi
    # (LOADICON2: the game's emblem loading icon for the minimal start-up screen, RX_VK_MINIMAL_LOADSCREEN=1; none: that
    # screen black alone)
    if "$python" -I -X utf8 recomp/loading_icon.py --romfs "$romfs" --out "$assets/loading_icon.bin" > "$logs/loading_icon.log" 2>&1; then
        printf '%s\n' "$icon_mark" > "$assets/.loading_icon.done"
    else
        rm -f -- "$assets/.loading_icon.done"
        note "warning: the loading icon was not made (the log: $logs/loading_icon.log)"
    fi
    rm -rf -- "$romfs"
    printf '%s\n' "$assets_mark" > "$assets/.done"
fi
if [[ ! -f $assets/prompts/External.bfotf || $(cat "$assets/.prompts.done" 2> /dev/null) != "$prompts_mark" ]]; then   # (UPGRADE1: prompts missing or scripts changed: extract only its files)
    rm -rf -- "$root/work/prompts-extract" "$assets/prompts" "$assets/.prompts.done"
    mkdir -p "$assets"
    if "$python" -I -u -X utf8 recomp/nup.py "$game" --only romfs --extract "$root/work/prompts-extract" \
        --romfs-parts "Pack/ZsDic.pack.zs,System/Resource/,UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs,UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.blarc.zs,Font2/Scalable/External.Nin_Ounce_NVN2.bfotf.zs,Font2/Scalable/ClarimoUDPE-DemiBold.Nin_Ounce_NVN2.bfotf.zs" > "$logs/prompts.log" 2>&1; then
        found=$(find "$root/work/prompts-extract" -maxdepth 3 -type d -name romfs | head -1)
        if [[ -n $found ]] && "$python" -I -X utf8 recomp/prompt_assets.py --romfs "$found" --out "$assets/prompts" >> "$logs/prompts.log" 2>&1; then
            printf '%s\n' "$prompts_mark" > "$assets/.prompts.done"
            note "button prompts made"
        else
            rm -rf -- "$assets/prompts"
            note "warning: the button prompts were not made (the log: $logs/prompts.log)"
        fi
    else
        note "warning: the button prompts were not made (the log: $logs/prompts.log)"
    fi
    rm -rf -- "$root/work/prompts-extract"
fi
if [[ ! -f $assets/loading_icon.bin || $(cat "$assets/.loading_icon.done" 2> /dev/null) != "$icon_mark" ]]; then   # (LOADICON2/UPGRADE1: its two files alone, a few seconds)
    rm -rf -- "$root/work/icon-extract" "$assets/.loading_icon.done"
    mkdir -p "$assets"
    if "$python" -I -u -X utf8 recomp/nup.py "$game" --only romfs --extract "$root/work/icon-extract" \
        --romfs-parts "Pack/ZsDic.pack.zs,UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs" > "$logs/loading_icon.log" 2>&1; then
        found=$(find "$root/work/icon-extract" -maxdepth 3 -type d -name romfs | head -1)
        if [[ -n $found ]] && "$python" -I -X utf8 recomp/loading_icon.py --romfs "$found" --out "$assets/loading_icon.bin" >> "$logs/loading_icon.log" 2>&1; then
            printf '%s\n' "$icon_mark" > "$assets/.loading_icon.done"
        fi
    fi
    [[ -f $assets/loading_icon.bin ]] && note "loading icon made" || note "warning: the loading icon was not made (the log: $logs/loading_icon.log)"
    rm -rf -- "$root/work/icon-extract"
fi

step "the title: the game, the runtime and the renderer compiled and linked (30 to 90 minutes the first time)"
# (2026-11-26) A failed compile is tried once more by itself: what compiled is kept, so the second run only does what is left. A
# compiler killed once (memory short, a PC's unstable memory) usually gets through the second time. PS5_VK_PGO set outside
# (a counting build, "gen", or another profile) is used instead of the shipped profile
# (2026-12-22, TURBO7) the renderer's own profile, beside the game's (ps5/profiles/vk.profdata, PS5_PGO above): a change of it does not make the
# game's hot files compile again
vk_pgo="$root/ps5/profiles/vk_render.profdata"
[[ -f $vk_pgo ]] || vk_pgo="$root/ps5/profiles/vk.profdata"
vk_pgo="${PS5_VK_PGO:-$vk_pgo}"
for attempt in 1 2; do
    if PS5_VK_PGO="$vk_pgo" PS5_VK_LTO=thin "$python" -I ps5/build.py --jobs "$jobs" 2>&1 | tee "$logs/title.log"; then
        break
    fi
    (( attempt < 2 )) || die "the title was not built twice; the whole log: $logs/title.log (if the compiler was killed for want of memory, use --jobs 2 or --jobs 1)"
    note "the title's build failed (the end of its log is above): trying once more, with what compiled kept"
done
title="$root/dist/$TITLE_ID"
[[ -f $title/eboot.bin && -f $title/image.bin ]] || die "no title at $title; the log: $logs/title.log"

step "the title folder"
cp -- "$assets/longshot_shaders.bin" "$title/"
# (SL1) The shipped pipeline list: Longshot's pipeline tour and its players' contributed lists (assets/pipeline_states, hashes,
# formats and draw state only, no game code), merged into the title's longshot_pipeline_states_shipped.bin. The first start builds
# those pipelines before the title, so what the game draws the first time is ready; an install with a cache builds only what a new
# list adds. The same sources always merge into the same bytes
rm -f -- "$title/longshot_pipeline_states_shipped.bin"
if [[ -d $root/assets/pipeline_states ]]; then
    if "$python" -I "$root/recomp/pipeline_states.py" merge --dir "$root/assets/pipeline_states" \
            --out "$title/longshot_pipeline_states_shipped.bin" > "$logs/pipeline_states.log" 2>&1; then
        note "shipped pipeline list: $(tail -n 1 "$logs/pipeline_states.log")"
    else
        rm -f -- "$title/longshot_pipeline_states_shipped.bin"
        note "no shipped pipeline list (see $logs/pipeline_states.log): pipelines are built when first drawn"
    fi
fi
rm -rf -- "$title/prompts" "$title/mods"
[[ -d $assets/prompts ]] && cp -r -- "$assets/prompts" "$title/prompts" || note "no button prompts (see $logs/prompts.log): the game shows the Switch's"
rm -f -- "$title/loading_icon.bin"
[[ -f $assets/loading_icon.bin ]] && cp -- "$assets/loading_icon.bin" "$title/loading_icon.bin"
cp -r -- "$root/title/mods" "$title/mods"
# (SF1, #63) a mod that is there on (<name>) and off (_<name>) at once: this version ships it off, the other is what an older version left in a
# folder this one was unzipped over (PerfShadow500, up to 1.2.0). That one stays out of the title
for off in "$title"/mods/_*/; do
    old=$(basename -- "$off"); old=${old#_}
    [[ -n $old && -d $title/mods/$old ]] || continue
    rm -rf -- "${title:?}/mods/$old"
    note "mods: $old left out: an older version's, this one ships it off (_$old)"
done
rm -rf -- "$title/fonts"   # (CJK1: Noto Sans CJK for the menu in Japanese, Korean and Chinese; OFL, its licence beside them)
[[ -d $root/title/fonts ]] && cp -r -- "$root/title/fonts" "$title/fonts"
# (2026-12-25) the options defaults are the shipped ones every build, the same way the env file is: before, an ini already in
# dist/ was kept (|| cp), so a build's new defaults (the native-60 profile: frame_generation=0, frame_rate_cap=0) never
# reached a rebuilt folder. One edited by hand is kept beside it as longshot_options.previous.ini
if [[ -f $title/longshot_options.ini ]] && ! cmp -s -- "$title/longshot_options.ini" "$root/title/longshot_options.ini"; then
    cp -- "$title/longshot_options.ini" "$title/longshot_options.previous.ini"
    note "longshot_options.ini replaced by the shipped one; the one there before: longshot_options.previous.ini"
fi
cp -- "$root/title/longshot_options.ini" "$title/"
# (2026-12-13) the env file is the shipped one every build, as win_build.py does: kept when it was already there, it stayed at
# 3.1.0's in dist/ and the build's new defaults and switches (RX_VK_TEX_MAX_DIM=1536, the opt-ins) never reached the console.
# One edited by hand is kept beside it as longshot_env.previous.txt
if [[ -f $title/longshot_env.txt ]] && ! cmp -s -- "$title/longshot_env.txt" "$root/title/longshot_env.txt"; then
    cp -- "$title/longshot_env.txt" "$title/longshot_env.previous.txt"
    note "longshot_env.txt replaced by the shipped one; the one there before: longshot_env.previous.txt"
fi
cp -- "$root/title/longshot_env.txt" "$title/"
if [[ -n $out ]]; then
    mkdir -p -- "$out"
    rm -rf -- "${out:?}/$TITLE_ID"
    cp -r -- "$title" "$out/$TITLE_ID"
    title="$out/$TITLE_ID"
fi

cat << EOF

Built: $title ($(du -sh -- "$title" | cut -f1))

On the console, with its homebrew environment running and an FTP server on:
  1. Copy the whole $TITLE_ID folder to /data/homebrew/$TITLE_ID.
  2. Copy your game file, named game.nup, to one of these (the first one there is used):
       /data/homebrew/$TITLE_ID/game.nup       in the title folder itself: everything in one folder
       or leave it in PS5_Lichii's rom folder, if it is there already
     or any path, set as HOS_PS5_NUP=<path> in longshot_env.txt.
  3. Start Longshot Oberon from the home screen (ShadowMountPlus puts it there) or your homebrew launcher.
The first start translates every shader into the title's cache/ folder (several hours, once); the title closes when
that is done: start it again to play. longshot_env.txt and longshot_options.ini in the folder are the settings.
eboot.bin, image.bin, longshot_shaders.bin and prompts/ are made from your game: keep them to yourself.
EOF
# (3.0.0) the first starts after shader preparation, set apart so it is seen
cat << 'EOF'

################################################################################################################
#  Warning
#  The first start or two after shader preparation can show a black title screen. Right after the cache is built,
#  the console reads it for the first time, and the game's title screen can finish loading before its background has loaded.
#  If it sits for a while with nothing appearing, press a button and the title menu should come up. If that doesn't help:
#  Close the title and start it again (it can take two or three tries). Once the cache has been read, the title
#  screen comes up normally and it doesn't happen again on later starts. Nothing needs to be deleted or rebuilt.
#  Loading a save on these first starts can also be slower than usual while the game finishes reading its shaders.
#  It's back to normal after that.
################################################################################################################

EOF
