"""Produce a portable x64 ZIP with one copy of the two helpers' self-contained runtime."""
import argparse
from copy import copy
import json
from pathlib import Path
import re
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile


def build_package(source, output):
    if output.exists():
        raise FileExistsError(output)
    with ZipFile(source) as original, tempfile.TemporaryDirectory(dir=output.parent) as temp:
        entries = [e.filename for e in original.infolist() if not e.is_dir()]
        roots = {name.partition("/")[0] for name in entries}
        if len(roots) != 1 or len(set(entries)) != len(entries):
            raise ValueError("Expected one release directory with unique file entries")
        root = roots.pop() + "/"
        importer = root + "map-import/"
        shared = root + "mcp-http/"
        launcher = importer + "Gams.MapImport.exe"
        assembly = importer + "Gams.MapImport.dll"

        versions = []
        for prefix, name in [(importer, "Gams.MapImport"), (shared, "Gams.McpHost")]:
            deps = json.loads(original.read(prefix + name + ".deps.json"))
            if not deps["runtimeTarget"]["name"].endswith("/win-x64"):
                raise ValueError(f"{name} is not a win-x64 self-contained publish")
            config = json.loads(original.read(prefix + name + ".runtimeconfig.json"))
            frameworks = config["runtimeOptions"]["includedFrameworks"]
            versions.append(next(f["version"] for f in frameworks if f["name"] == "Microsoft.NETCore.App"))
            for file in [name + ".exe", name + ".dll", "coreclr.dll", "hostfxr.dll", "hostpolicy.dll"]:
                original.getinfo(prefix + file)
        if versions[0] != versions[1] or not re.fullmatch(r"\d+\.\d+\.\d+", versions[0]):
            raise ValueError(f"Incompatible .NET runtime versions: {versions}")

        # Resolve every destination before writing. Equal names alone do not prove compatibility.
        paths = {}
        destinations = {}
        for name in sorted(entries, key=lambda p: p.startswith(importer)):
            target = name
            if name.startswith(importer) and name != launcher and name != importer + "LICENSE-Sledge.txt":
                target = shared + name[len(importer):]
            existing = destinations.get(target.casefold())
            if existing is not None:
                if original.read(existing) != original.read(name):
                    raise ValueError(f"Conflicting dependencies: {existing} and {name}")
                continue
            paths[name] = target
            destinations[target.casefold()] = name

        stage = Path(temp).resolve()
        dll = stage / "Gams.MapImport.dll"
        exe = stage / "Gams.MapImport.exe"
        dll.write_bytes(original.read(assembly))
        subprocess.run(["dotnet", "msbuild", str(Path(__file__).with_name("import_apphost.proj").resolve()),
                        "-nologo", "-t:BindImporter", f"-p:HostPackVersion={versions[0]}",
                        f"-p:HostOutput={exe}", f"-p:ImportAssembly={dll}"], cwd=stage, check=True)

        candidate = stage / "candidate.zip"
        with ZipFile(candidate, "x", ZIP_DEFLATED, compresslevel=6) as packed:
            for name in entries:
                if name in paths:
                    info = copy(original.getinfo(name))
                    info.filename = paths[name]
                    packed.writestr(info, exe.read_bytes() if name == launcher else original.read(name),
                                    compress_type=ZIP_DEFLATED, compresslevel=6)
        with ZipFile(candidate) as packed:
            if packed.testzip() is not None:
                raise ValueError("ZIP integrity check failed")
        candidate.rename(output)
        print(f"{len(entries)} -> {len(paths)} files, {source.stat().st_size:,} -> {output.stat().st_size:,} bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    build_package(args.source, args.output)
