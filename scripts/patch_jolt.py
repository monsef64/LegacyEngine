#!/usr/bin/env python3
"""Apply the pinned LegacyEngine Jolt fork, including offline source overrides.

No shell, network, external patch executable or Git checkout is required. Every
input/output is SHA256 checked; unrelated/local source edits fail closed.
"""
import hashlib
import json
import pathlib
import sys


def digest(data):
    return hashlib.sha256(data).hexdigest()


def apply(source):
    patch_dir = pathlib.Path(__file__).resolve().parents[1] / "patches" / "jolt"
    manifest = json.loads((patch_dir / "manifest.json").read_text())
    lines = (patch_dir / "0001-update-admission.patch").read_text().splitlines(True)
    replacements = {}
    i = 0
    while i < len(lines):
        if not lines[i].startswith("--- a/"):
            raise ValueError("Unexpected patch format")
        name = lines[i][6:].rstrip("\n")
        if name not in manifest or ".." in pathlib.PurePosixPath(name).parts:
            raise ValueError("Unexpected patch path")
        i += 1
        if lines[i] != "+++ b/" + name + "\n":
            raise ValueError("Renames are not supported")
        i += 1
        path = source / name
        raw = path.read_bytes()
        expected = manifest[name]
        state = digest(raw)
        if state not in (expected["upstream"], expected["patched"]):
            raise ValueError("Unsupported or locally modified Jolt source: " + name)
        old = raw.decode().splitlines(True)
        result = []
        cursor = 0
        import re
        while i < len(lines) and lines[i].startswith("@@"):
            match = re.match(r"@@ -(\d+)(?:,\d+)? \+\d+(?:,\d+)? @@", lines[i])
            if not match:
                raise ValueError("Invalid hunk")
            start = int(match[1]) - 1
            if state == expected["upstream"]:
                if start < cursor:
                    raise ValueError("Overlapping hunks")
                result.extend(old[cursor:start])
                cursor = start
            i += 1
            while i < len(lines) and not lines[i].startswith(("@@", "--- a/")):
                line = lines[i]
                if state == expected["upstream"]:
                    if line[0] in " -":
                        if cursor >= len(old) or old[cursor] != line[1:]:
                            raise ValueError("Hunk context mismatch: " + name)
                        cursor += 1
                    if line[0] in " +":
                        result.append(line[1:])
                i += 1
        if state == expected["upstream"]:
            result.extend(old[cursor:])
            output = "".join(result).encode()
            if digest(output) != expected["patched"]:
                raise ValueError("Patched hash mismatch: " + name)
            replacements[path] = output
    if len(manifest) != len(set(line[6:].rstrip("\n") for line in lines if line.startswith("--- a/"))):
        raise ValueError("Manifest/patch mismatch")
    # All inputs and output hashes validated before the first write. A process
    # interruption is recoverable: already-patched individual files are accepted.
    for path, data in replacements.items():
        temporary = path.with_name(path.name + ".legacy-patch-tmp")
        temporary.write_bytes(data)
        temporary.replace(path)
    print("JOLT_LEGACY_MEMORY_PATCH_OK revision=2 changed=" + str(len(replacements)))


if __name__ == "__main__":
    try:
        if len(sys.argv) != 2:
            raise ValueError("usage: patch_jolt.py JOLT_SOURCE_DIRECTORY")
        apply(pathlib.Path(sys.argv[1]).resolve())
    except (OSError, ValueError, KeyError, IndexError) as error:
        sys.exit("Jolt fork patch failed: " + str(error))
