"""Package HypnoEndfield Windows x64 runtime and optional local playable assets."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import struct
import zipfile

ROOT = Path(__file__).resolve().parents[2]


def check_pe_x64(path: Path, label: str) -> bytes:
    if not path.is_file() or path.is_symlink():
        raise SystemExit(f"Missing or symlink {label}: {path}")
    data = path.read_bytes()
    if len(data) < 64 or data[:2] != b"MZ":
        raise SystemExit(f"Not a Windows PE binary ({label}): {path}")
    pe = struct.unpack_from("<I", data, 60)[0]
    if pe + 6 > len(data) or data[pe:pe + 6] != b"PE\0\0\x64\x86":
        raise SystemExit(f"Expected Windows x64 PE ({label}): {path}")
    return data


def add_tree(files: dict[str, Path], base: Path, dest_prefix: str, skip_pycache: bool = False) -> int:
    count = 0
    if not base.is_dir():
        return 0
    for path in sorted(base.rglob("*")):
        if not path.is_file() or path.is_symlink():
            continue
        if skip_pycache and ("__pycache__" in path.parts or path.suffix.lower() == ".pyc"):
            continue
        if path.suffix.lower() == ".log":
            continue
        rel = path.relative_to(base).as_posix()
        arc = f"{dest_prefix}/{rel}" if dest_prefix else rel
        files[arc] = path
        count += 1
    return count


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin-dir", type=Path, required=True, help="Directory with compiled HypnoEndfield binaries")
    parser.add_argument("--eml-runtime", type=Path, required=True, help="Directory with compiled EModLoader.* binaries")
    parser.add_argument("--assets-root", type=Path, default=None, help="Optional folder containing local playable assets (animations, pairs, mod, npc_body)")
    parser.add_argument("--output-dir", type=Path, default=None, help="Output directory for release ZIP")
    parser.add_argument("--sync-dir", type=Path, default=None, help="Optional local folder to sync assembled files into")
    parser.add_argument("--skip-version-check", action="store_true", help="Skip checking version string inside DLL")
    args = parser.parse_args()

    if not args.output_dir and not args.sync_dir:
        raise SystemExit("Specify --output-dir and/or --sync-dir")

    manifest_path = ROOT / "module.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    version = manifest["version"]
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:-[A-Za-z0-9]+(?:[.-][A-Za-z0-9]+)*)?", version):
        raise SystemExit(f"Invalid module version: {version}")

    gh_ref = os.environ.get("GITHUB_REF", "")
    if gh_ref.startswith("refs/tags/") and gh_ref != f"refs/tags/v{version}":
        raise SystemExit(f"Tag {gh_ref} does not match module.json version v{version}")

    bin_dir = args.bin_dir.resolve()
    dll = bin_dir / "HypnoEndfield.Interaction.dll"
    check_pe_x64(dll, "HypnoEndfield.Interaction.dll")

    # Core compiled executables at package root (matching artifact/HypnoEndfield layout)
    files: dict[str, Path] = {
        "module.json": manifest_path,
        "native/windows-x64/HypnoEndfield.Interaction.dll": dll,
    }
    for exe_name in ("HE.Launcher.exe", "HE.OfflineHost.exe", "HE.AnimationImport.exe"):
        exe_path = bin_dir / exe_name
        check_pe_x64(exe_path, exe_name)
        files[exe_name] = exe_path

    # Native runtime dependencies tracked in repo
    openxr = ROOT / "native/windows-x64/openxr_loader.dll"
    check_pe_x64(openxr, "openxr_loader.dll")
    files["native/windows-x64/openxr_loader.dll"] = openxr
    add_tree(files, ROOT / "native/windows-x64/audio", "native/windows-x64/audio")
    add_tree(files, ROOT / "native/windows-x64/motions", "native/windows-x64/motions")

    # EML runtime binaries (compiled from third_party/eml/src/native or provided via --eml-runtime)
    eml_dir = args.eml_runtime.resolve()
    for name in ("EModLoader.Launcher.exe", "EModLoader.Host.dll", "EModLoader.OfflineHost.exe", "EModLoader.XInputProxy.dll"):
        p = eml_dir / name
        check_pe_x64(p, name)
        files[f"runtime/{name}"] = p

    # Bundled EFMI runtime
    add_tree(files, ROOT / "third_party/efmi", "runtime/efmi", skip_pycache=True)

    # Tracked data, examples, tools, and licenses (pure native UI; old html ui/ is excluded)
    add_tree(files, ROOT / "data", "hypnosis_data")
    add_tree(files, ROOT / "examples", "examples")
    add_tree(files, ROOT / "tools", "tools", skip_pycache=True)

    license_map = {
        "BETTER-ENDFIELD-LICENSE.txt": ROOT / "third_party/better-endfield/LICENSE",
        "EML-LICENSE-AGPL-3.0.txt": ROOT / "third_party/eml/LICENSE",
        "EML-NOTICE.txt": ROOT / "third_party/eml/NOTICE.txt",
        "NLOHMANN-LICENSE.MIT": ROOT / "NLOHMANN-LICENSE.MIT",
        "OPENXR-LICENSE.txt": ROOT / "OPENXR-LICENSE.txt",
        "SECONDARY-BODYPHYSICS-LICENSE.txt": ROOT / "third_party/secondary-bodyphysics/LICENSE",
        "UFBX-LICENSE.txt": ROOT / "third_party/ufbx/LICENSE",
    }
    for arc_name, src in license_map.items():
        if src.is_file():
            files[arc_name] = src

    # Optional local playable content (never committed to Git: copyright / size)
    # Looks in --assets-root first, falling back to repo root if placed locally.
    optional_dirs = ("animations", "pairs", "mod/Ryu Endmin EFMI", "npc_body")
    included_packs: list[str] = []
    missing_packs: list[str] = []
    for rel_dir in optional_dirs:
        candidates = []
        if args.assets_root:
            candidates.append(args.assets_root.resolve() / rel_dir)
        candidates.append(ROOT / rel_dir)
        chosen = next((c for c in candidates if c.is_dir() and any(c.rglob("*"))), None)
        if chosen:
            n = add_tree(files, chosen, rel_dir, skip_pycache=True)
            included_packs.append(f"{rel_dir} ({n} files)")
        else:
            missing_packs.append(rel_dir)

    print(f"HypnoEndfield {version}: prepared {len(files)} files")
    print("Included local packs:", ", ".join(included_packs) if included_packs else "none")
    if missing_packs:
        print("Omitted optional local packs (not present):", ", ".join(missing_packs))

    if args.sync_dir:
        sync_dir = args.sync_dir.resolve()
        for arc_name, src in files.items():
            dst = sync_dir / arc_name
            dst.parent.mkdir(parents=True, exist_ok=True)
            if dst.resolve() != src.resolve():
                shutil.copy2(src, dst)
        print(f"Synced {len(files)} files to {sync_dir}")

    if args.output_dir:
        out_dir = args.output_dir.resolve()
        out_dir.mkdir(parents=True, exist_ok=True)
        filename = f"HypnoEndfield-{version}-win-x64.zip"
        archive = out_dir / filename
        with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
            for arc_name in sorted(files):
                zf.write(files[arc_name], arcname=f"HypnoEndfield/{arc_name}")
        size_mb = archive.stat().st_size / (1024 * 1024)
        print(f"Created {archive} ({size_mb:.2f} MB)")

        gh_output = os.environ.get("GITHUB_OUTPUT")
        if gh_output:
            with open(gh_output, "a", encoding="utf-8") as fh:
                fh.write(f"version={version}\n")
                fh.write(f"filename={filename}\n")
                fh.write(f"archive={archive}\n")
                fh.write(f"prerelease={'true' if '-' in version else 'false'}\n")


if __name__ == "__main__":
    main()
