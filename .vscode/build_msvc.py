#!/usr/bin/env python3
"""Build OpenBGI for Windows using Visual Studio MSVC (cl.exe / rc.exe / link.exe)."""
import argparse
import os
import shutil
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

CORE_DIRS = [
    "src/base",
    "src/fs",
    "src/core",
    "src/asm",
    "src/scn",
    "src/bpc",
    "src/vm",
    "src/wait",
    "src/sys",
    "src/sysobj",
    "src/gfx",
    "src/snd",
    "src/dbg",
    "src/ui",
]

HOST_DIRS = [
    "src/host",
    "src/host/win32",
    "src/tools",
    "src/tools/dump",
]

TOOL_CMDS = {
    "bgidump": "dump",
    "bgipack": "pack",
    "bgiscn": "scn",
    "bpasm": "asm",
    "bpc": "bpc",
}

WIN32_LIBS = [
    "gdi32.lib",
    "user32.lib",
    "winmm.lib",
    "imm32.lib",
    "comctl32.lib",
    "ole32.lib",
    "oleaut32.lib",
    "shell32.lib",
    "advapi32.lib",
    "comdlg32.lib",
    "uuid.lib",
    "strmiids.lib",
]


def find_vs_vcvarsall():
    pf86 = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
    vswhere = os.path.join(pf86, "Microsoft Visual Studio", "Installer", "vswhere.exe")
    if os.path.isfile(vswhere):
        out = subprocess.check_output(
            [vswhere, "-latest", "-products", "*", "-requires",
             "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
             "-property", "installationPath"],
            text=True,
        ).strip()
        if out:
            cand = os.path.join(out, "VC", "Auxiliary", "Build", "vcvarsall.bat")
            if os.path.isfile(cand):
                return cand
    for cand in [
        r"D:\VisualStudio\18\Community\VC\Auxiliary\Build\vcvarsall.bat",
        r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat",
        r"C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat",
    ]:
        if os.path.isfile(cand):
            return cand
    sys.exit("openbgi: could not locate Visual Studio vcvarsall.bat")


def load_msvc_env(vcvars_arch):
    vcvars = find_vs_vcvarsall()
    cmd = f'call "{vcvars}" {vcvars_arch} >nul && set'
    out = subprocess.check_output(cmd, shell=True, text=True, encoding="mbcs", errors="replace")
    env = {k.upper(): v for k, v in os.environ.items()}
    for line in out.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            env[k.upper()] = v
    return env


def newest_header_mtime():
    newest = 0.0
    for base in ("include", "src"):
        for dirpath, _, filenames in os.walk(os.path.join(ROOT, base)):
            for fn in filenames:
                if fn.endswith((".h", ".inc")):
                    mt = os.path.getmtime(os.path.join(dirpath, fn))
                    if mt > newest:
                        newest = mt
    return newest


def collect_c_files(dirs, recursive):
    groups = []
    for rel in dirs:
        full = os.path.join(ROOT, rel)
        if recursive:
            for dirpath, _, filenames in os.walk(full):
                files = sorted(
                    os.path.join(dirpath, f)
                    for f in filenames
                    if f.endswith(".c") and f != "stb_vorbis.c"
                )
                if files:
                    groups.append((os.path.relpath(dirpath, os.path.join(ROOT, "src")), files))
        else:
            files = sorted(
                os.path.join(full, f)
                for f in os.listdir(full)
                if f.endswith(".c")
            )
            if files:
                groups.append((os.path.relpath(full, os.path.join(ROOT, "src")), files))
    return groups


def run_step(cmd, env):
    exe = shutil.which(cmd[0], path=env.get("PATH")) or cmd[0]
    res = subprocess.run([exe, *cmd[1:]], cwd=ROOT, env=env)
    if res.returncode != 0:
        sys.exit(res.returncode)


def generate_sources(gen_dir, env):
    os.makedirs(gen_dir, exist_ok=True)
    msg_h = os.path.join(ROOT, "src", "include", "bgi", "msg.h")
    if not os.path.isfile(msg_h):
        run_step([sys.executable, "tools/mkmsg.py"], env)

    embfonts_c = os.path.join(gen_dir, "embfonts.c")
    run_step([
        sys.executable, "tools/mkembfonts.py", embfonts_c,
        "gothic=fonts/BIZUDGothic-Regular.ttf",
        "pgothic=fonts/BIZUDPGothic-Regular.ttf",
        "mincho=fonts/BIZUDMincho-Regular.ttf",
        "pmincho=fonts/BIZUDPMincho-Regular.ttf",
    ], env)

    launcher_dir = os.path.join(ROOT, "launcher")
    launcher_srcs = ["launcher/launcher.bpc"] + sorted(
        f"launcher/{f}" for f in os.listdir(launcher_dir) if f.endswith(".inc")
    )
    launcher_c = os.path.join(gen_dir, "launcher.c")
    run_step([sys.executable, "tools/mkpack.py", launcher_c, "gOsLauncherSources", *launcher_srcs], env)

    shader_srcs = []
    shaders_root = os.path.join(ROOT, "shaders")
    for dirpath, _, filenames in os.walk(shaders_root):
        for fn in filenames:
            if fn.endswith(".glsl"):
                shader_srcs.append(os.path.relpath(os.path.join(dirpath, fn), ROOT).replace("\\", "/"))
    shader_srcs.sort()
    shaders_c = os.path.join(gen_dir, "shaders.c")
    run_step([sys.executable, "tools/mkpack.py", shaders_c, "gOsShaders", *shader_srcs], env)

    icon_c = os.path.join(gen_dir, "icon.c")
    run_step([sys.executable, "tools/mkicon.py", "--table", "icons/openbgi.ico", icon_c, "gOsIcon"], env)

    rc_path = os.path.join(gen_dir, "resource.rc")
    res_path = os.path.join(gen_dir, "resource.res")
    ico_abs = os.path.join(ROOT, "icons", "openbgi.ico").replace("\\", "/")
    rc_text = f'101 ICON "{ico_abs}"\n'
    old_rc = None
    if os.path.isfile(rc_path):
        with open(rc_path, "r", encoding="ascii") as f:
            old_rc = f.read()
    if old_rc != rc_text:
        with open(rc_path, "w", encoding="ascii") as f:
            f.write(rc_text)
    if (not os.path.isfile(res_path)
            or os.path.getmtime(rc_path) > os.path.getmtime(res_path)
            or os.path.getmtime(os.path.join(ROOT, "icons", "openbgi.ico")) > os.path.getmtime(res_path)):
        run_step(["rc", "/nologo", "/fo", res_path, rc_path], env)

    return [embfonts_c, launcher_c, shaders_c, icon_c], res_path


def needs_compile(src, obj, hdr_mtime):
    if not os.path.isfile(obj):
        return True
    obj_mt = os.path.getmtime(obj)
    return os.path.getmtime(src) > obj_mt or hdr_mtime > obj_mt


def compile_group(cl_flags, out_dir, srcs, hdr_mtime, env, extra_flags=()):
    os.makedirs(out_dir, exist_ok=True)
    objs = []
    dirty = []
    for s in srcs:
        obj = os.path.join(out_dir, os.path.splitext(os.path.basename(s))[0] + ".obj")
        objs.append(obj)
        if needs_compile(s, obj, hdr_mtime):
            dirty.append(s)
    if dirty:
        pdb = os.path.join(out_dir, "vc.pdb")
        cmd = ["cl", *cl_flags, *extra_flags, f"/Fo{out_dir}\\", f"/Fd{pdb}", *dirty]
        run_step(cmd, env)
    return objs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--arch", choices=("x64", "x86"), default="x64")
    ap.add_argument("--config", choices=("Release", "Debug"), default="Release")
    ap.add_argument("--clean", action="store_true")
    args = ap.parse_args()

    out_arch = "x86_64" if args.arch == "x64" else "x86"
    vcvars_arch = "amd64" if args.arch == "x64" else "x86"
    cfg_suffix = "-debug" if args.config == "Debug" else ""

    obj_dir = os.path.join(ROOT, "obj", f"msvc-{out_arch}{cfg_suffix}")
    gen_dir = os.path.join(obj_dir, "gen")
    bin_dir = os.path.join(ROOT, "bin", "windows")

    if args.clean:
        for d in (
            os.path.join(ROOT, "obj", f"msvc-{out_arch}"),
            os.path.join(ROOT, "obj", f"msvc-{out_arch}-debug"),
        ):
            if os.path.isdir(d):
                shutil.rmtree(d)
                print(f"Removed {os.path.relpath(d, ROOT)}")
        return

    env = load_msvc_env(vcvars_arch)
    os.makedirs(bin_dir, exist_ok=True)

    gen_srcs, res_path = generate_sources(gen_dir, env)
    hdr_mtime = newest_header_mtime()

    opt_flags = ["/Od", "/RTC1"] if args.config == "Debug" else ["/O2"]
    base_flags = [
        "/nologo", "/c", "/MP", *opt_flags, "/Zi", "/std:c11", "/utf-8",
        "/D_CRT_SECURE_NO_WARNINGS",
        "/DBGI_WIN32", "/DBGI_USE_STB_VORBIS", "/DBGI_LAUNCHER",
        "/DBGI_GL", "/DBGI_SHADERS", "/DBGI_ICON", "/DBGI_TOOLS",
        "/Iinclude", "/Isrc/include",
    ]

    all_objs = []
    for rel, files in collect_c_files(CORE_DIRS, recursive=True):
        all_objs.extend(compile_group(base_flags, os.path.join(obj_dir, rel), files, hdr_mtime, env, ["/W3"]))

    for rel, files in collect_c_files(HOST_DIRS, recursive=False):
        all_objs.extend(compile_group(base_flags, os.path.join(obj_dir, rel), files, hdr_mtime, env, ["/W3", "/Isrc"]))

    gen_and_3p = [*gen_srcs, os.path.join(ROOT, "src", "snd", "stb_vorbis.c")]
    all_objs.extend(compile_group(base_flags, gen_dir, gen_and_3p, hdr_mtime, env, ["/w"]))
    all_objs.append(res_path)

    rsp_path = os.path.join(obj_dir, "link.rsp")
    with open(rsp_path, "w", encoding="utf-8") as f:
        for o in all_objs:
            f.write(f'"{o}"\n')

    exe_path = os.path.join(bin_dir, f"openbgi-{out_arch}.exe")
    com_path = os.path.join(bin_dir, f"openbgi-{out_arch}.com")
    newest_obj = max(os.path.getmtime(o) for o in all_objs)

    for target, subsys_flags in (
        (exe_path, ["/SUBSYSTEM:WINDOWS"]),
        (com_path, ["/SUBSYSTEM:CONSOLE", "/ENTRY:WinMainCRTStartup"]),
    ):
        if not os.path.isfile(target) or newest_obj > os.path.getmtime(target):
            print(f"Linking {os.path.relpath(target, ROOT)}...")
            run_step(["link", "/nologo", "/DEBUG", *subsys_flags, f"/OUT:{target}", f"@{rsp_path}", *WIN32_LIBS], env)

    com_name = os.path.basename(com_path)
    for tool, subcmd in TOOL_CMDS.items():
        cmd_file = os.path.join(bin_dir, f"{tool}-{out_arch}.cmd")
        content = f'@"%~dp0{com_name}" {subcmd} %*\r\n'
        old = None
        if os.path.isfile(cmd_file):
            with open(cmd_file, "r", encoding="ascii") as f:
                old = f.read()
        if old != content:
            with open(cmd_file, "w", encoding="ascii") as f:
                f.write(content)

    print(f"Build succeeded: {os.path.relpath(exe_path, ROOT)}")


if __name__ == "__main__":
    main()
