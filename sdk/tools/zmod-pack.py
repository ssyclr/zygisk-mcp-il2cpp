#!/usr/bin/env python3
"""Package a ZMod directory into a deterministic .zmod archive with SHA-256 checksums."""

import argparse
import hashlib
import json
import os
import re
import struct
import sys
import tempfile
import zipfile
from pathlib import Path


REQUIRED_FIELDS = ("schema_version", "id", "name", "version", "api_version")


MAX_MANIFEST = 128 * 1024
MAX_BINARY = 64 * 1024 * 1024
MOD_ID = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]{1,95}")
TERM = re.compile(r"(?:<=|>=|[=<>^~])?v?([0-9]+(?:\.[0-9]+){0,2})")


def valid_range(value):
    if not isinstance(value, str) or not value.isascii() or len(value) > 128:
        return False
    for group in value.split("||"):
        if not group.strip():
            return False
        for term in group.split():
            if term == "*":
                continue
            match = TERM.fullmatch(term)
            if not match or any(int(n) > 0xffffffff for n in match[1].split(".")):
                return False
    return True


def dependencies(manifest, field):
    value = manifest.get(field, {})
    if isinstance(value, list) and all(isinstance(item, str) for item in value):
        value = dict.fromkeys(value, "*")
    if not isinstance(value, dict) or len(value) > 128:
        raise SystemExit(f"Invalid {field}: expected up to 128 dependency IDs")
    for key, constraint in value.items():
        if not MOD_ID.fullmatch(key) or not valid_range(constraint):
            raise SystemExit(f"Invalid {field} entry: {key} {constraint!r}")
    return set(value)


def json_object(pairs):
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise SystemExit(f"Duplicate JSON field: {key}")
        obj[key] = value
    return obj


def invalid_number(token):
    raise ValueError(f"Invalid JSON number {token}")


def read_object(path):
    try:
        value = json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=json_object,
                           parse_constant=invalid_number)
    except (ValueError, RecursionError) as exc:
        raise SystemExit(f"Invalid JSON in {path}: {exc}") from exc
    if not isinstance(value, dict):
        raise SystemExit(f"Expected a JSON object in {path}")
    return value


def zip_entry(name):
    # Explicit metadata keeps paths, permissions and dates independent of the build machine.
    entry = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
    entry.create_system = 3
    entry.external_attr = 0o100644 << 16
    entry.compress_type = zipfile.ZIP_DEFLATED
    return entry


PAGE_CAPS = {"webui.pages", "webui.worker", "resources"}
ROOT_CAPS = {"root.native", "bootstrap.root"}


def check_shared_library(path, side):
    """Check ELF structure only. Never execute or dlopen the mod while packaging."""
    error = f"sides.{side} requires a compiled ELF shared library (.so): {path}"
    size = path.stat().st_size
    with path.open("rb") as f:
        header = f.read(64)
        if (len(header) < 52 or header[:4] != b"\x7fELF" or header[4] not in (1, 2)
                or header[5:7] != b"\x01\x01"):
            raise SystemExit(error)
        is64 = header[4] == 2
        if len(header) < (64 if is64 else 52):
            raise SystemExit(error)
        kind, machine, version = struct.unpack_from("<HHI", header, 16)
        phoff, = struct.unpack_from("<Q" if is64 else "<I", header, 32 if is64 else 28)
        step, count = struct.unpack_from("<HH", header, 54 if is64 else 42)
        if (kind != 3 or not machine or version != 1 or step != (56 if is64 else 32)
                or not count or phoff + count * step > size):
            raise SystemExit(error)
        f.seek(phoff)
        table = f.read(count * step)
        segments = {struct.unpack_from("<I", table, pos)[0] for pos in range(0, len(table), step)}
        # Shared libraries contain PT_LOAD and PT_DYNAMIC but no executable interpreter.
        if not {1, 2} <= segments or 3 in segments:
            raise SystemExit(error)


def pack_mod(mod_dir: Path, output_path, *, app=None, root=None) -> None:
    manifest_path = mod_dir / "mod.json"
    if manifest_path.is_symlink() or not manifest_path.is_file():
        raise SystemExit(f"Missing mod.json in {mod_dir}")

    manifest = read_object(manifest_path)
    for field in REQUIRED_FIELDS:
        if field not in manifest:
            raise SystemExit(f"mod.json missing required field: {field}")

    for field in ("schema_version", "api_version"):
        if type(manifest[field]) is not int or manifest[field] != 1:
            raise SystemExit(f"Unsupported {field}: {manifest[field]}")
    if not isinstance(manifest["id"], str) or not MOD_ID.fullmatch(manifest["id"]):
        raise SystemExit("Invalid mod ID")
    version = manifest["version"]
    if not isinstance(version, str) or not 1 <= len(version.encode("utf-8")) <= 64:
        raise SystemExit("Invalid mod version")
    if not isinstance(manifest["name"], str) or not manifest["name"].strip():
        raise SystemExit("Invalid mod name")

    if "host_version" in manifest and not valid_range(manifest["host_version"]):
        raise SystemExit("Invalid host_version range")
    duplicate = dependencies(manifest, "depends") & dependencies(manifest, "optional_depends")
    if duplicate:
        raise SystemExit(f"Required and optional dependencies overlap: {sorted(duplicate)}")

    sides = manifest.get("sides", {})
    caps = manifest.get("capabilities", [])
    if not isinstance(caps, list) or not all(isinstance(c,str) and c for c in caps):
        raise SystemExit("Expected a list of capabilities")
    worker = manifest.get("isolation") == "worker"
    if manifest.get("isolation", "native") not in ("native","worker"):
        raise SystemExit("Invalid isolation mode")
    supplied = {"app": app, "root": root}
    if not isinstance(sides, dict) or sides.keys() - supplied.keys():
        raise SystemExit("Expected sides.app and/or sides.root")
    if worker:
        if sides or set(caps) - PAGE_CAPS or any(v is not None for v in supplied.values()):
            raise SystemExit("Worker mods cannot declare native sides or native capabilities")
    elif not sides:
        raise SystemExit("Native mods require sides.app or sides.root; use worker only for pages or resources")
    if bool(set(caps) & ROOT_CAPS) != ("root" in sides):
        raise SystemExit("Root capabilities require sides.root and vice versa")
    if "app" not in sides and set(caps) - ROOT_CAPS - PAGE_CAPS:
        raise SystemExit("App capabilities require sides.app")
    for side, binary in supplied.items():
        if binary is not None and side not in sides:
            raise SystemExit(f"--{side} requires sides.{side}")
    files = {}
    reserved = {"mod.json", "config.json", "config.schema.json", "README.md"}

    for side_key, rel in sides.items():
        if (not isinstance(rel, str) or not rel.endswith(".so") or len(rel) > 256 or not re.fullmatch(r"[A-Za-z0-9_./-]+", rel)
                or ".." in rel or Path(rel).as_posix() != rel or rel.startswith("/") or rel in reserved):
            raise SystemExit(f"Invalid sides.{side_key} path: expected a relative .so path")
        external = supplied[side_key] is not None
        binary_path = supplied[side_key] if external else mod_dir / rel
        if not external and binary_path.resolve() != (mod_dir.resolve() / rel):
            raise SystemExit("Linked binary path")
        if binary_path.is_symlink() or not binary_path.is_file() or not binary_path.stat().st_size:
            raise SystemExit(f"Declared {side_key} binary missing, linked or empty: {binary_path}")
        if binary_path.stat().st_size > MAX_BINARY:
            raise SystemExit(f"{side_key} binary exceeds 64 MiB: {binary_path}")
        if rel in files:
            raise SystemExit(f"Duplicate binary path: {rel}")
        check_shared_library(binary_path, side_key)
        files[rel] = binary_path

    binary_names = set(files)

    def add_asset(rel, limit):
        path = mod_dir / rel
        if (path.is_symlink() or path.parent.is_symlink() or not path.is_file()
                or not 0 < path.stat().st_size <= limit):
            raise SystemExit(f"Missing, linked or oversized asset: {rel}")
        if rel in binary_names:
            raise SystemExit(f"Asset conflicts with binary: {rel}")
        files[rel] = path

    assets = manifest.get("resources", {})
    if not isinstance(assets, dict) or len(assets) > 128 or ("resources" in manifest and "resources" not in caps):
        raise SystemExit("Expected up to 128 named resources and resources capability")
    for key, rel in assets.items():
        if (not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{1,95}", key)
                or not isinstance(rel, str) or not re.fullmatch(r"assets/[A-Za-z0-9_-]{1,96}\.(?:png|jpg|webp|woff2|ttf|json|css|txt)",rel)):
            raise SystemExit("Invalid resource name or path")
        add_asset(rel, 2 * 1024 * 1024)
    webui = manifest.get("webui", {})
    if not isinstance(webui, dict):
        raise SystemExit("Invalid webui section")
    pages = webui.get("pages", [])
    if not isinstance(pages, list) or len(pages) > 8:
        raise SystemExit("Expected up to eight webui.pages entries")
    if worker and not pages and not assets:
        raise SystemExit("Worker mods require at least one page or resource")
    if pages and "webui.pages" not in manifest.get("capabilities", []):
        raise SystemExit("Custom pages require webui.pages")
    page_ids = set()
    for page in pages:
        if not isinstance(page, dict):
            raise SystemExit("Invalid page descriptor")
        key, title, rel = (page.get(k) for k in ("id", "title", "file"))
        if (not isinstance(key, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,48}", key)
                or key in page_ids or not isinstance(title, str) or not title.strip() or len(title) > 80
                or not isinstance(rel, str) or not re.fullmatch(r"webui/[A-Za-z0-9_-]{1,64}\.html", rel)):
            raise SystemExit("Invalid webui page ID, title or file path")
        page_ids.add(key)
        calls = page.get("calls", [])
        refs = page.get("resources", [])
        if (not isinstance(refs,list) or len(refs) > 16 or any(not isinstance(x,str) or x not in assets for x in refs)
                or sum((mod_dir/assets[x]).stat().st_size for x in refs) > 512*1024):
            raise SystemExit("Invalid or oversized page resources")
        if (not isinstance(calls,list) or len(calls) > 32 or (calls and ("webui.api" not in caps or not page.get("worker")))
                or any(not isinstance(x,str) or not re.fullmatch(r"[\w.-]{1,64}@[1-9]\d{0,9}/[\w.-]{1,64}",x,re.ASCII) for x in calls)):
            raise SystemExit("Invalid page API allowlist")
        if "worker" in page:
            script = page["worker"]
            if ("webui.worker" not in caps or not isinstance(script,str)
                    or not re.fullmatch(r"webui/[A-Za-z0-9_-]{1,64}\.js",script)):
                raise SystemExit("Invalid WebUI worker or missing capability")
            add_asset(script, 131072)
            (mod_dir/script).read_text(encoding="utf-8")
        add_asset(rel, 131072)
        (mod_dir/rel).read_text(encoding="utf-8")

    for extra_name in ("config.json", "config.schema.json", "README.md"):
        extra = mod_dir / extra_name
        if extra.is_symlink():
            raise SystemExit(f"Linked extra file: {extra_name}")
        if extra.is_file():
            if extra_name.endswith(".json"):
                if extra_name == "config.json" and extra.stat().st_size > MAX_MANIFEST:
                    raise SystemExit("config.json exceeds 128 KiB")
                read_object(extra)
            files[extra_name] = extra

    # Include the exact cost of SHA-256 fields in both validation and packing.
    def render(checksums):
        manifest["sha256"] = checksums
        return json.dumps(manifest, indent=2, ensure_ascii=False, allow_nan=False).encode("utf-8")

    if len(render({name: "0" * 64 for name in files if name not in reserved})) > MAX_MANIFEST:
        raise SystemExit("Packed mod.json exceeds 128 KiB")
    if output_path is None:
        print(f"Checked {manifest['id']} v{version} ({len(files)} files)")
        return
    if output_path.is_symlink() or output_path.resolve() in {f.resolve() for f in [manifest_path, *files.values()]}:
        raise SystemExit("Output must not overwrite an input or a symlink")

    output_path.parent.mkdir(parents=True, exist_ok=True)
    checksums = {}
    with tempfile.TemporaryDirectory(dir=output_path.parent) as work:
        tmp = Path(work) / "package.zip"
        with zipfile.ZipFile(tmp, "w") as zf:
            for name, src in sorted(files.items()):
                digest = hashlib.sha256()
                with src.open("rb") as stream, zf.open(zip_entry(name), "w") as dst:
                    for chunk in iter(lambda: stream.read(65536), b""):
                        dst.write(chunk)
                        if name not in reserved:
                            digest.update(chunk)
                if name not in reserved:
                    checksums[name] = digest.hexdigest()
            zf.writestr(zip_entry("mod.json"), render(checksums))
        os.replace(tmp, output_path)

    print(f"Packed {manifest['id']} v{manifest['version']} -> {output_path}")
    for rel, digest in checksums.items():
        print(f"  sha256({rel}) = {digest}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Package a ZMod into a .zmod archive")
    parser.add_argument("mod_dir", type=Path, help="Directory containing mod.json and compiled binaries")
    parser.add_argument("--app", type=Path, help="Use this compiled file for sides.app without copying it into the source tree")
    parser.add_argument("--root", type=Path, help="Use this compiled file for sides.root")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("-o", "--output", type=Path, help="Output .zmod file path")
    mode.add_argument("--check", action="store_true", help="Check manifest and input files without writing an archive")
    args = parser.parse_args()
    try:
        pack_mod(args.mod_dir, args.output, app=args.app, root=args.root)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    return 0


if __name__ == "__main__":
    sys.exit(main())
