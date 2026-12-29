"""Longshot Oberon: build.sh's steps in Python, for the Windows builder (build.cmd): the PS5 title folder PPSA93339 from your own
game file, with the Windows tools build.cmd bundles (LLVM 18.1.8 for Windows, Python 3.12, a64emit.dll, zbic.dll and
ps5-native-tool.exe), no WSL.

    python -I -u ps5/win_build.py <your game.nup> --tools <the tools folder> [--jobs N] [--out DIR] [--skip-hash-check]

Every step is build.sh's, with its checks, its marks (a step that is done is not done again) and its logs in work/logs; the
compile and the link are ps5/build.py's (which runs ps5/tools/link.py in link.sh's place on Windows). From the same release zip
and the same .nup it makes the same eboot.bin as build.sh on Linux or WSL: compare the sha256 both print at the end.
"""
import argparse
import ctypes
import glob
import hashlib
import os
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TITLE_ID = "PPSA93339"
VERSION = "4.6.0"
EXEFS_SHA256 = {
    "main": "2591fb99008d0814f8056c3f36b36790048ed857ff0ae2bb3a4c1e37b960a4de",
    "main.npdm": "94c154d83cbaca00d092958cc2b3a0494d7308fe49de8cb33ece7e9e67303ea7",
    "rtld": "219f25ef4a64a704e86dacfeb25d9e8977045f2145e629268b94baf34d5e0bbe",
    "sdk": "3ae3cd4cf340d72bdaba9e6f66016a74c1eae13737a5f7299375ed6654b9b1c5",
    "subsdk0": "0d32c4bdbcfcfa1c4110c37eff18eaf70061a55090b7fedc741a2e37224065ba",
}
ROMFS_PARTS = "Shader/,Layout2Shader/,Lib/,Movie/Ndve/,Effect/,Pack/ZsDic.pack.zs,System/Resource/,UI/Layout2Archive/,Font2/"
PROMPT_ROMFS_PARTS = ("Pack/ZsDic.pack.zs,System/Resource/,"
                      "UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs,"
                      "UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.blarc.zs,"
                      "Font2/Scalable/External.Nin_Ounce_NVN2.bfotf.zs,"
                      "Font2/Scalable/ClarimoUDPE-DemiBold.Nin_Ounce_NVN2.bfotf.zs")
T0 = time.time()


def die(msg):
    print("\nbuild: %s" % msg, file=sys.stderr, flush=True)
    sys.exit(1)


def step(msg):
    print("\n==> %s" % msg, flush=True)


def note(msg):
    print("    %s" % msg, flush=True)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def run(log_name, cmd, env=None):
    """quiet while it works (a dot a minute), the end of its log when it fails"""
    log = os.path.join(ROOT, "work", "logs", log_name + ".log")
    start = time.time()
    with open(log, "w", newline="\n") as f:
        p = subprocess.Popen(cmd, stdout=f, stderr=subprocess.STDOUT, cwd=ROOT, env=env)
        while p.poll() is None:
            time.sleep(1)
            if int(time.time() - start) % 60 == 0 and time.time() - start > 1:
                note("... still working (%d min)" % ((time.time() - start) // 60))
                time.sleep(1)
    if p.returncode:
        with open(log, encoding="utf-8", errors="replace") as f:
            print("".join(f.readlines()[-40:]), file=sys.stderr)
        die("that step failed; the whole log: " + log)
    note("done in %d s" % (time.time() - start))


def rmtree(path):
    if os.path.isdir(path):
        shutil.rmtree(path, ignore_errors=False, onerror=lambda f, p, e: (os.chmod(p, 0o700), f(p)))
    elif os.path.exists(path):
        os.remove(path)


def mem_gb():
    if os.name == "nt":
        class MS(ctypes.Structure):
            _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong), ("ullTotalPhys", ctypes.c_ulonglong),
                        ("ullAvailPhys", ctypes.c_ulonglong), ("ullTotalPageFile", ctypes.c_ulonglong),
                        ("ullAvailPageFile", ctypes.c_ulonglong), ("ullTotalVirtual", ctypes.c_ulonglong),
                        ("ullAvailVirtual", ctypes.c_ulonglong), ("sullAvailExtendedVirtual", ctypes.c_ulonglong)]
        m = MS()
        m.dwLength = ctypes.sizeof(MS)
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m))
        return m.ullTotalPhys // (1 << 30)
    return os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") // (1 << 30)


def loading_icon(romfs, assets, env, append=False):
    """(LOADICON2) the game's emblem loading icon for the minimal start-up screen (RX_VK_MINIMAL_LOADSCREEN=1), from the
    extracted romfs into work/assets/loading_icon.bin; none: that screen black alone"""
    with open(os.path.join(ROOT, "work", "logs", "loading_icon.log"), "a" if append else "w", newline="\n") as f:
        r = subprocess.run([sys.executable, "-I", "-X", "utf8", "recomp/loading_icon.py", "--romfs", romfs, "--out",
                            os.path.join(assets, "loading_icon.bin")], stdout=f, stderr=subprocess.STDOUT, env=env)
    note("loading icon made" if r.returncode == 0 else "warning: the loading icon was not made (the log: work/logs/loading_icon.log)")
    return r.returncode == 0


def prompt_scripts_hash():
    """(UPGRADE1) short digest of every prompt generator script and PNG override so an update regenerates prompts/"""
    files = ["recomp/prompt_assets.py", "recomp/prompt_faces.py", "recomp/prompt_draw.py", "recomp/prompt_keys.py", "host/prompts.c"]
    faces_dir = os.path.join(ROOT, "recomp", "prompt_faces")
    if os.path.isdir(faces_dir):
        for base, _, names in sorted(os.walk(faces_dir)):
            for n in sorted(names):
                if n.endswith(".png"):
                    files.append(os.path.relpath(os.path.join(base, n), ROOT).replace(os.sep, "/"))
    return hashlib.sha256("".join(sha256(os.path.join(ROOT, *f.split("/"))) + "  " + f + "\n"
                                  for f in files).encode()).hexdigest()[:16]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("game")
    ap.add_argument("--tools", required=True)
    ap.add_argument("--jobs", type=int)
    ap.add_argument("--out")
    ap.add_argument("--skip-hash-check", action="store_true")
    ap.add_argument("--log", help="also write everything printed to this file (build.cmd: build.log)")
    a = ap.parse_args()
    if a.log:
        class Tee:
            def __init__(self, a_, b_):
                self.a, self.b = a_, b_
            def write(self, t):
                self.a.write(t)
                self.a.flush()
                self.b.write(t)
                self.b.flush()
            def flush(self):
                self.a.flush()
                self.b.flush()
        logf = open(a.log, "a", encoding="utf-8", newline="\n")
        logf.write("\n---- %s ----\n" % time.strftime("%Y-%m-%d %H:%M:%S"))
        sys.stdout, sys.stderr = Tee(sys.stdout, logf), Tee(sys.stderr, logf)
    game = os.path.abspath(a.game)
    if not os.path.isfile(game):
        die("no such file: " + game)
    tools = os.path.abspath(a.tools)
    deps = os.path.join(ROOT, "deps")
    os.chdir(ROOT)
    os.makedirs(os.path.join(ROOT, "work", "logs"), exist_ok=True)

    step("this PC")
    exe = ".exe" if os.name == "nt" else ""
    llvm = os.path.join(tools, "llvm", "bin")
    python = sys.executable
    for need in (os.path.join(llvm, "clang" + exe), os.path.join(llvm, "ld.lld" + exe), os.path.join(tools, "bin", "a64emit.dll"),
                 os.path.join(tools, "bin", "zbic.dll"), os.path.join(tools, "bin", "ps5-native-tool" + exe),
                 os.path.join(deps, "ps5-payload-sdk"), os.path.join(deps, "PS5_Vulkan")):
        if not os.path.exists(need):
            die("missing %s: the builder's tools folder or the release's deps/ is incomplete" % need)
    try:
        import capstone, unicorn, numpy, zstandard, lz4  # noqa: F401
    except ImportError as e:
        die("the bundled Python is missing a package: %s" % e)
    if subprocess.run([os.path.join(llvm, "clang" + exe), "--version"], capture_output=True).returncode:
        die("the bundled clang does not run")
    # (the prebuilt helpers in the places the lift and the .nup reader look: a64emit's with build_emit.py's stamp, so it is used
    # as it is and not built again)
    lift_dir = os.path.join(ROOT, "third_party", "a64-kit", "lift")
    shutil.copyfile(os.path.join(tools, "bin", "a64emit.dll"), os.path.join(lift_dir, "a64emit.dll"))
    key = hashlib.sha1(b"".join(open(os.path.join(lift_dir, f), "rb").read()
                                for f in ("a64emit.cpp", os.path.join("suyu", "arm64_to_c.h")))).hexdigest()
    with open(os.path.join(lift_dir, "a64emit.dll.sha1"), "w") as f:
        f.write(key)
    shutil.copyfile(os.path.join(tools, "bin", "zbic.dll"), os.path.join(ROOT, "third_party", "zbic", "zbic.dll"))
    env = dict(os.environ)
    env["PATH"] = llvm + os.pathsep + os.path.dirname(python) + os.pathsep + env.get("PATH", "")
    env.update(PS5_CLANG=os.path.join(llvm, "clang" + exe), LLVM_CONFIG=os.path.join(llvm, "llvm-config" + exe),
               PS5_PAYLOAD_SDK=os.path.join(deps, "ps5-payload-sdk"), PS5_VULKAN=os.path.join(deps, "PS5_Vulkan"),
               PS5_DEPS=deps, LONGSHOT_VERSION="oberon-" + VERSION,
               PS5_NATIVE_TOOL=os.path.join(tools, "bin", "ps5-native-tool" + exe), PYTHONUTF8="1")
    for k in ("PYTHONPATH", "PYTHONHOME"):
        env.pop(k, None)
    os.environ.update(env)
    gb = mem_gb()
    jobs = a.jobs or max(1, min(os.cpu_count() or 1, gb // 4))
    note("ok: %d cores, %d GB of memory, %d files at once (--jobs)" % (os.cpu_count() or 1, gb, jobs))
    for k in ("RX_FP_NATIVE", "PS5_PGO", "PS5_VK_PGO", "PS5_GAME_OPT", "PS5_HOT_OPT", "RX_MARK_BITMAP", "PS5_NATIVE_TLS"):
        if os.environ.get(k):
            note("%s=%s" % (k, os.environ[k]))

    step("your game file")
    check = os.path.join(ROOT, "work", ".nup-checked")
    st = os.stat(game)
    # (UPGRADE1: nup_id omits the file path so reusing work/ after moving or unzipping a new release does not re-extract)
    nup_id = "%d %d" % (st.st_size, int(st.st_mtime))
    mark = "%s %s" % (nup_id, game)
    if a.skip_hash_check:
        note("not checked (--skip-hash-check)")
    elif os.path.exists(check) and open(check).read().strip() == mark:
        note("checked already")
    else:
        note("(if this check fails on a dump you know is good, run the same command again with --skip-hash-check at the end)")
        r = subprocess.run([python, "-I", "-X", "utf8", os.path.join(ROOT, "ps5", "tools", "check_nup.py"), game], env=env)
        if r.returncode:
            die("%s is not a good .nup of the game's version 1.1.1 (see above). If you are sure it is your own good dump, run "
                "build.cmd again with --skip-hash-check (unsupported)" % os.path.basename(game))
        with open(check, "w") as f:
            f.write(mark + "\n")

    def exefs_ok():
        if a.skip_hash_check:
            return True
        d = os.path.join(ROOT, "work", "game", "exefs")
        return all(os.path.isfile(os.path.join(d, n)) and sha256(os.path.join(d, n)) == h for n, h in EXEFS_SHA256.items())

    step("the game's program: read out of the .nup and translated to C (5 to 15 minutes)")
    lift_files = ("recomp/lift.py", "recomp/game_patches.py", "recomp/split_hot.py", "ps5/profiles/hot_funcs_longshot_v4.txt",
                  "recomp/fastfp.py", "recomp/fastvec.py", "recomp/vecfp.py", "recomp/fpxkeep.py", "recomp/cmpflags.py", "recomp/guest_locals.py",
                  "recomp/lift_fast.py", "recomp/scalarfp.py", "recomp/chunks.py", "recomp/ran_funcs.txt",   # (TURBO6: as build.sh)
                  "recomp/game_shadow.py")   # (4.0.0: as build.sh: the shadow hook goes in at the lift)
    lift_env = "".join("%s=%s " % (k, v) for k, v in sorted(env.items()) if k == "GAME_LIFT_FAST" or k.startswith("A64_"))
    lift_hash = hashlib.sha256(("".join(sha256(os.path.join(ROOT, *f.split("/"))) + "  " + f + "\n"
                                        for f in lift_files) + lift_env).encode()).hexdigest()[:16]
    lift_mark = nup_id + " " + lift_hash
    done_file = os.path.join(ROOT, "work", "lift", ".done")
    lift_done = open(done_file).read().strip() if os.path.exists(done_file) else ""
    if os.path.isfile(os.path.join(ROOT, "work", "lift", "sa", "gen", "a64_table.c")) and \
            os.path.isfile(os.path.join(ROOT, "work", "lift", "sa", "image", "image.bin")) and \
            (lift_done == lift_mark or (lift_done.startswith(nup_id + " ") and lift_done.endswith(" " + lift_hash))):
        note("done already, from this file")
    else:
        if os.path.exists(done_file):
            os.remove(done_file)
        for attempt in (1, 2, 3):
            rmtree(os.path.join(ROOT, "work", "game"))
            run("game-extract", [python, "-I", "-u", "-X", "utf8", "recomp/nup.py", game, "--only", "exefs", "--extract",
                                 os.path.join(ROOT, "work", "game")], env)
            if exefs_ok():
                break
            note("the extracted program does not match its hash (attempt %d): extracting it again" % attempt)
            if attempt == 3:
                die("the game's program never extracted right: not the game's version 1.1.1, or this PC's memory is unstable")
        os.makedirs(os.path.join(ROOT, "work", "lift", "image"), exist_ok=True)
        lenv = dict(env, GAME_WORK=os.path.join(ROOT, "work", "lift"),
                    A64_HOT_FUNCS=os.path.join(ROOT, "ps5", "profiles", "hot_funcs_longshot_v4.txt"), A64_HOT_CHUNK="1")
        run("game-lift", [python, "-I", "-u", "-X", "utf8", "recomp/lift.py", "--standalone", "--write", "--exefs",
                          os.path.join(ROOT, "work", "game", "exefs"), "--work", os.path.join(ROOT, "work", "lift")], lenv)
        if env.get("GAME_LIFT_FAST", "0").strip().lower() not in ("", "0", "false", "off", "no"):   # (every patch made again: build.sh)
            run("lift-guard", [python, "-I", "recomp/lift_guard.py", os.path.join(ROOT, "work", "logs", "game-lift.log")], env)
        run("game-split-hot", [python, "-I", "recomp/split_hot.py", "work/lift/sa/gen", "16"], env)   # (as build.sh)
        run("game-patches", [python, "-s", "-E", "recomp/game_patches.py", "work/lift/sa/gen"], env)
        with open(done_file, "w") as f:
            f.write(lift_mark + "\n")

    step("the game's shader list and button prompts, from its files (5 to 10 minutes)")
    romfs = os.path.join(ROOT, "work", "romfs")
    assets = os.path.join(ROOT, "work", "assets")
    adone = os.path.join(assets, ".done")
    pdone = os.path.join(assets, ".prompts.done")
    idone = os.path.join(assets, ".loading_icon.done")
    # (UPGRADE1: shader list, button prompts and loading icon each carry their own script stamp, so an upgrade that updates
    # prompts or the loading icon regenerates only those in seconds instead of keeping stale assets or re-extracting Shader/)
    shader_hash = sha256(os.path.join(ROOT, "recomp", "shader_census.py"))[:16]
    assets_mark = nup_id + " " + shader_hash
    prompts_mark = nup_id + " " + prompt_scripts_hash()
    icon_mark = nup_id + " " + sha256(os.path.join(ROOT, "recomp", "loading_icon.py"))[:16]
    assets_done = open(adone).read().strip() if os.path.exists(adone) else ""
    if os.path.isfile(os.path.join(assets, "longshot_shaders.bin")) and \
            (assets_done == assets_mark or (shader_hash == "330ff756fb5f6e19" and assets_done.startswith(nup_id + " "))):
        note("shader list done already, from this file")
    else:
        rmtree(assets)
        rmtree(romfs)
        os.makedirs(assets)
        extract = os.path.join(ROOT, "work", "romfs-extract")
        run("game-romfs", [python, "-I", "-u", "-X", "utf8", "recomp/nup.py", game, "--only", "romfs", "--extract", extract,
                           "--romfs-parts", ROMFS_PARTS], env)
        found = heads = None
        for base, dirs, files in os.walk(extract):
            depth = os.path.relpath(base, extract).count(os.sep) + 1
            if depth > 3:
                dirs[:] = []
                continue
            if found is None and "romfs" in dirs and depth <= 2:
                found = os.path.join(base, "romfs")
            if heads is None and "romfs_zstd_heads.txt" in files:
                heads = os.path.join(base, "romfs_zstd_heads.txt")
        if not found:
            die("the .nup's romfs was not extracted; the log: work/logs/game-romfs.log")
        if heads and len(open(heads).readlines()) > 1:
            die("game files failed their hashes as they were extracted (%s lists them): run again" % heads)
        shutil.move(found, romfs)
        rmtree(extract)
        run("shader-list", [python, "-I", "-X", "utf8", "recomp/shader_census.py", romfs, "--out",
                            os.path.join(assets, "longshot_shaders.bin")], env)
        with open(os.path.join(ROOT, "work", "logs", "prompts.log"), "w", newline="\n") as f:
            r = subprocess.run([python, "-I", "-X", "utf8", "recomp/prompt_assets.py", "--romfs", romfs, "--out",
                                os.path.join(assets, "prompts")], stdout=f, stderr=subprocess.STDOUT, env=env)
        if r.returncode == 0:
            with open(pdone, "w") as f:
                f.write(prompts_mark + "\n")
            note("button prompts made")
        else:
            rmtree(os.path.join(assets, "prompts"))
            rmtree(pdone)
            note("warning: the button prompts were not made (the log: work/logs/prompts.log)")
        if loading_icon(romfs, assets, env):   # (LOADICON2)
            with open(idone, "w") as f:
                f.write(icon_mark + "\n")
        else:
            rmtree(idone)
        rmtree(romfs)
        with open(adone, "w") as f:
            f.write(assets_mark + "\n")
    prompts_done = open(pdone).read().strip() if os.path.exists(pdone) else ""
    if not os.path.isfile(os.path.join(assets, "prompts", "External.bfotf")) or prompts_done != prompts_mark:   # (UPGRADE1)
        extract = os.path.join(ROOT, "work", "prompts-extract")
        rmtree(extract)
        rmtree(os.path.join(assets, "prompts"))
        rmtree(pdone)
        os.makedirs(assets, exist_ok=True)
        with open(os.path.join(ROOT, "work", "logs", "prompts.log"), "w", newline="\n") as f:
            r = subprocess.run([python, "-I", "-u", "-X", "utf8", "recomp/nup.py", game, "--only", "romfs", "--extract", extract,
                                "--romfs-parts", PROMPT_ROMFS_PARTS], stdout=f, stderr=subprocess.STDOUT, env=env)
        found = next((os.path.join(b, "romfs") for b, d, _ in os.walk(extract) if "romfs" in d), None) if r.returncode == 0 else None
        if found:
            with open(os.path.join(ROOT, "work", "logs", "prompts.log"), "a", newline="\n") as f:
                r = subprocess.run([python, "-I", "-X", "utf8", "recomp/prompt_assets.py", "--romfs", found, "--out",
                                    os.path.join(assets, "prompts")], stdout=f, stderr=subprocess.STDOUT, env=env)
            if r.returncode == 0:
                with open(pdone, "w") as f:
                    f.write(prompts_mark + "\n")
                note("button prompts made")
            else:
                rmtree(os.path.join(assets, "prompts"))
                note("warning: the button prompts were not made (the log: work/logs/prompts.log)")
        else:
            note("warning: the button prompts were not made (the log: work/logs/prompts.log)")
        rmtree(extract)
    icon_done = open(idone).read().strip() if os.path.exists(idone) else ""
    if not os.path.isfile(os.path.join(assets, "loading_icon.bin")) or icon_done != icon_mark:   # (LOADICON2/UPGRADE1)
        extract = os.path.join(ROOT, "work", "icon-extract")
        rmtree(extract)
        rmtree(idone)
        os.makedirs(assets, exist_ok=True)
        with open(os.path.join(ROOT, "work", "logs", "loading_icon.log"), "w", newline="\n") as f:
            r = subprocess.run([python, "-I", "-u", "-X", "utf8", "recomp/nup.py", game, "--only", "romfs", "--extract", extract,
                                "--romfs-parts", "Pack/ZsDic.pack.zs,UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs"],
                               stdout=f, stderr=subprocess.STDOUT, env=env)
        found = next((os.path.join(b, "romfs") for b, d, _ in os.walk(extract) if "romfs" in d), None) if r.returncode == 0 else None
        if found:
            if loading_icon(found, assets, env, append=True):
                with open(idone, "w") as f:
                    f.write(icon_mark + "\n")
        else:
            note("warning: the loading icon was not made (the log: work/logs/loading_icon.log)")
        rmtree(extract)

    step("the title: the game, the runtime and the renderer compiled and linked (30 to 90 minutes the first time)")
    # (2026-12-22, TURBO7: the renderer's own profile, as build.sh)
    vk_pgo = os.path.join(ROOT, "ps5", "profiles", "vk_render.profdata")
    if not os.path.isfile(vk_pgo):
        vk_pgo = os.path.join(ROOT, "ps5", "profiles", "vk.profdata")
    tenv = dict(env, PS5_VK_PGO=os.environ.get("PS5_VK_PGO") or vk_pgo,
                PS5_VK_LTO="thin")
    for attempt in (1, 2):
        log = os.path.join(ROOT, "work", "logs", "title.log")
        with open(log, "w", newline="\n") as f:
            p = subprocess.Popen([python, "-I", "-u", "ps5/build.py", "--jobs", str(jobs)], stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, env=tenv, cwd=ROOT, text=True, encoding="utf-8", errors="replace")
            for line in p.stdout:   # (tee)
                sys.stdout.write(line)
                sys.stdout.flush()
                f.write(line)
            p.wait()
        if p.returncode == 0:
            break
        if attempt == 2:
            die("the title was not built twice; the whole log: %s (if the compiler was killed for want of memory, use "
                "--jobs 2 or --jobs 1)" % log)
        note("the title's build failed (the end of its log is above): trying once more, with what compiled kept")
    title = os.path.join(ROOT, "dist", TITLE_ID)
    if not (os.path.isfile(os.path.join(title, "eboot.bin")) and os.path.isfile(os.path.join(title, "image.bin"))):
        die("no title at %s; the log: work/logs/title.log" % title)

    step("the title folder")
    shutil.copyfile(os.path.join(assets, "longshot_shaders.bin"), os.path.join(title, "longshot_shaders.bin"))
    shipped = os.path.join(title, "longshot_pipeline_states_shipped.bin")
    if os.path.exists(shipped):
        os.remove(shipped)
    if os.path.isdir(os.path.join(ROOT, "assets", "pipeline_states")):
        with open(os.path.join(ROOT, "work", "logs", "pipeline_states.log"), "w", newline="\n") as f:
            r = subprocess.run([python, "-I", os.path.join(ROOT, "recomp", "pipeline_states.py"), "merge", "--dir",
                                os.path.join(ROOT, "assets", "pipeline_states"), "--out", shipped], stdout=f,
                               stderr=subprocess.STDOUT, env=env)
        if r.returncode == 0:
            last = open(os.path.join(ROOT, "work", "logs", "pipeline_states.log")).read().strip().splitlines()
            note("shipped pipeline list: " + (last[-1] if last else ""))
        else:
            if os.path.exists(shipped):
                os.remove(shipped)
            note("no shipped pipeline list (see work/logs/pipeline_states.log): pipelines are built when first drawn")
    rmtree(os.path.join(title, "prompts"))
    rmtree(os.path.join(title, "mods"))
    rmtree(os.path.join(title, "framegen"))
    if os.path.isdir(os.path.join(assets, "prompts")):
        shutil.copytree(os.path.join(assets, "prompts"), os.path.join(title, "prompts"))
    else:
        note("no button prompts (see work/logs/prompts.log): the game shows the Switch's")
    if os.path.exists(os.path.join(title, "loading_icon.bin")):
        os.remove(os.path.join(title, "loading_icon.bin"))
    if os.path.isfile(os.path.join(assets, "loading_icon.bin")):   # (LOADICON2)
        shutil.copyfile(os.path.join(assets, "loading_icon.bin"), os.path.join(title, "loading_icon.bin"))
    shutil.copytree(os.path.join(ROOT, "title", "mods"), os.path.join(title, "mods"))
    for off in sorted(os.listdir(os.path.join(title, "mods"))):   # (SF1, #63: as build.sh: a mod an older version left on and this one ships off)
        if off.startswith("_") and os.path.isdir(os.path.join(title, "mods", off[1:])) and off[1:]:
            rmtree(os.path.join(title, "mods", off[1:]))
            note("mods: %s left out: an older version's, this one ships it off (%s)" % (off[1:], off))
    rmtree(os.path.join(title, "fonts"))   # (CJK1: Noto Sans CJK for the menu in Japanese, Korean and Chinese; OFL)
    if os.path.isdir(os.path.join(ROOT, "title", "fonts")):
        shutil.copytree(os.path.join(ROOT, "title", "fonts"), os.path.join(title, "fonts"))
    # (2026-12-25) the options defaults are the shipped ones every build, the same way the env file is (before, an ini already
    # in dist/ was kept, so a build's new defaults never reached a rebuilt folder); a hand-edited one is kept beside it
    dst_ini = os.path.join(title, "longshot_options.ini")
    src_ini = os.path.join(ROOT, "title", "longshot_options.ini")
    if os.path.isfile(dst_ini) and open(dst_ini, "rb").read() != open(src_ini, "rb").read():
        shutil.copyfile(dst_ini, os.path.join(title, "longshot_options.previous.ini"))
        note("longshot_options.ini replaced by the shipped one; the one there before: longshot_options.previous.ini")
    shutil.copyfile(src_ini, dst_ini)
    dst_env = os.path.join(title, "longshot_env.txt")
    src_env = os.path.join(ROOT, "title", "longshot_env.txt")
    if os.path.isfile(dst_env) and open(dst_env, "rb").read() != open(src_env, "rb").read():
        shutil.copyfile(dst_env, os.path.join(title, "longshot_env.previous.txt"))
        note("longshot_env.txt replaced by the shipped one; the one there before: longshot_env.previous.txt")
    shutil.copyfile(src_env, dst_env)
    if a.out:
        out = os.path.join(os.path.abspath(a.out), TITLE_ID)
        rmtree(out)
        shutil.copytree(title, out)
        title = out
    eboot = os.path.join(title, "eboot.bin")
    print("\nBuilt: %s in %d min\neboot.bin sha256 %s\n" % (title, (time.time() - T0) // 60, sha256(eboot)), flush=True)
    print("On the console, with its homebrew environment running and an FTP server on:\n"
          "  1. Copy the whole %s folder to /data/homebrew/%s.\n"
          "  2. Copy your game file, named game.nup, to one of these (the first one there is used):\n"
          "       /data/homebrew/%s/game.nup       in the title folder itself: everything in one folder\n"
          "       or leave it in PS5_Lichii's rom folder, if it is there already\n"
          "       (its older folder is found too)\n"
          "     or any path, set as HOS_PS5_NUP=<path> in longshot_env.txt.\n"
          "  3. Start Longshot Oberon from the home screen (ShadowMountPlus puts it there) or your homebrew launcher.\n"
          "eboot.bin, image.bin, longshot_shaders.bin and prompts/ are made from your game: keep them to yourself." % (TITLE_ID, TITLE_ID, TITLE_ID),
          flush=True)


if __name__ == "__main__":
    main()
