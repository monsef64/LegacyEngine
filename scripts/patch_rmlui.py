#!/usr/bin/env python3
"""Apply the pinned RmlUi framebuffer patch independent of checkout line endings."""
import pathlib
import re
import sys


DIFF_RE = re.compile(r"^diff --git a/(\S+) b/(\S+)$")
HEADER_RE = re.compile(r"^(---|\+\+\+) [ab]/(.+)$")
HUNK_RE = re.compile(
    r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@(?:.*)$"
)


def _safe_patch_path(value):
    path = pathlib.PurePosixPath(value)
    if path.is_absolute() or ".." in path.parts or "\\" in value:
        raise ValueError("unsafe patch path: " + value)
    return path


def _read_patch(path):
    text = path.read_bytes().replace(b"\r\n", b"\n").decode("utf-8")
    lines = text.splitlines(keepends=True)
    files = []
    index = 0
    while index < len(lines):
        diff = DIFF_RE.match(lines[index].rstrip("\n"))
        if not diff:
            index += 1
            continue
        old_path, new_path = diff.groups()
        if old_path != new_path:
            raise ValueError("renames are not supported")
        relative_path = _safe_patch_path(old_path)
        index += 1

        # Ignore optional Git metadata such as an index line.
        while index < len(lines) and not lines[index].startswith("--- "):
            if lines[index].startswith("diff --git "):
                raise ValueError("patch is missing its file headers")
            index += 1
        if index >= len(lines):
            raise ValueError("patch is missing its file headers")
        old_header = HEADER_RE.match(lines[index].rstrip("\n"))
        index += 1
        if not old_header or old_header.group(1) != "---":
            raise ValueError("invalid old-file header")
        if index >= len(lines):
            raise ValueError("patch is missing its new-file header")
        new_header = HEADER_RE.match(lines[index].rstrip("\n"))
        index += 1
        if not new_header or new_header.group(1) != "+++":
            raise ValueError("invalid new-file header")
        if old_header.group(2) != old_path or new_header.group(2) != new_path:
            raise ValueError("Git and unified patch paths do not match")

        hunks = []
        while index < len(lines) and not lines[index].startswith("diff --git "):
            match = HUNK_RE.match(lines[index].rstrip("\n"))
            if not match:
                index += 1
                continue
            old_start, old_count, new_start, new_count = match.groups()
            old_count = int(old_count) if old_count is not None else 1
            new_count = int(new_count) if new_count is not None else 1
            index += 1
            body = []
            while index < len(lines) and not lines[index].startswith(
                ("@@", "diff --git ")
            ):
                line = lines[index]
                if line.startswith("\\"):
                    # Unified-diff marker: the preceding source line has no LF.
                    index += 1
                    continue
                if not line or line[0] not in " +-":
                    raise ValueError("invalid unified-diff hunk line")
                body.append((line[0], line[1:]))
                index += 1
            actual_old = sum(operation in " -" for operation, _ in body)
            actual_new = sum(operation in " +" for operation, _ in body)
            if (actual_old, actual_new) != (old_count, new_count):
                raise ValueError("unified-diff hunk line counts do not match")
            hunks.append((int(old_start), int(new_start), body))
        if not hunks:
            raise ValueError("patch contains no hunks for " + old_path)
        files.append((relative_path, hunks))
    if not files:
        raise ValueError("patch contains no files")
    return files


def _apply_hunks(source_lines, hunks, reverse=False):
    result = []
    cursor = 0
    for old_start, new_start, body in hunks:
        start_line = new_start if reverse else old_start
        start = max(0, start_line - 1)
        if start < cursor or start > len(source_lines):
            raise ValueError("hunk starts outside the source file")
        result.extend(source_lines[cursor:start])
        cursor = start
        for operation, line in body:
            if reverse:
                operation = {" ": " ", "+": "-", "-": "+"}[operation]
            if operation in " -":
                if cursor >= len(source_lines) or source_lines[cursor] != line:
                    raise ValueError("hunk context does not match source")
                cursor += 1
            if operation in " +":
                result.append(line)
    result.extend(source_lines[cursor:])
    return result


def apply(source_root, patch_path):
    source_root = pathlib.Path(source_root).resolve()
    changes = {}
    already_applied = 0
    for relative_path, hunks in _read_patch(patch_path):
        path = source_root.joinpath(*relative_path.parts)
        raw = path.read_bytes()
        newline = b"\r\n" if b"\r\n" in raw else b"\n"
        normalized = raw.replace(b"\r\n", b"\n")
        source_lines = normalized.decode("utf-8").splitlines(keepends=True)
        try:
            result_lines = _apply_hunks(source_lines, hunks)
        except ValueError as apply_error:
            try:
                reverse_lines = _apply_hunks(source_lines, hunks, reverse=True)
                if _apply_hunks(reverse_lines, hunks) != source_lines:
                    raise ValueError("reverse patch did not round-trip")
            except ValueError as reverse_error:
                raise ValueError(
                    f"cannot apply patch to {relative_path}: {apply_error}; "
                    f"it is not already applied: {reverse_error}"
                ) from apply_error
            already_applied += 1
            continue
        if result_lines != source_lines:
            output = "".join(result_lines).encode("utf-8")
            if newline == b"\r\n":
                output = output.replace(b"\n", b"\r\n")
            changes[path] = output

    # Validate every file before changing any of them.
    for path, output in changes.items():
        temporary = path.with_name(path.name + ".legacy-patch-tmp")
        temporary.write_bytes(output)
        temporary.replace(path)
    print(
        "RMLUI_GAMEPLAY_FRAMEBUFFER_PATCH_OK "
        f"changed={len(changes)} already_applied={already_applied}"
    )


if __name__ == "__main__":
    try:
        if len(sys.argv) != 2:
            raise ValueError("usage: patch_rmlui.py RMLUI_SOURCE_DIRECTORY")
        repo_root = pathlib.Path(__file__).resolve().parents[1]
        patch_file = repo_root / "patches/rmlui-6.2-gameplay-framebuffer.patch"
        apply(sys.argv[1], patch_file)
    except (OSError, UnicodeError, ValueError) as error:
        sys.exit("RmlUi framebuffer patch failed: " + str(error))
