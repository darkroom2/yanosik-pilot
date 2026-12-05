import argparse
import fnmatch
from pathlib import Path


DEFAULT_EXCLUDED_DIRECTORIES = {
    ".git",
    ".venv",
    "__pycache__",
    "node_modules",
    ".pio",
    "build_upload.ps1",
}

LANGUAGE_HINTS = {
    ".c": "c",
    ".cpp": "cpp",
    ".cs": "csharp",
    ".css": "css",
    ".go": "go",
    ".h": "c",
    ".hpp": "cpp",
    ".htm": "html",
    ".html": "html",
    ".ini": "ini",
    ".java": "java",
    ".js": "javascript",
    ".json": "json",
    ".jsx": "jsx",
    ".md": "markdown",
    ".ps1": "powershell",
    ".py": "python",
    ".rs": "rust",
    ".sh": "bash",
    ".toml": "toml",
    ".ts": "typescript",
    ".tsx": "tsx",
    ".txt": "text",
    ".xml": "xml",
    ".yaml": "yaml",
    ".yml": "yaml",
}


def is_text_file(path: Path) -> bool:
    try:
        text = path.read_bytes().decode("utf-8")
    except (OSError, UnicodeDecodeError):
        return False
    return "\x00" not in text


def matches_exclude(relative_path: str, patterns: tuple[str, ...]) -> bool:
    relative = Path(relative_path)
    return any(
        fnmatch.fnmatch(relative_path, pattern)
        or fnmatch.fnmatch(relative.name, pattern)
        or any(fnmatch.fnmatch(part, pattern) for part in relative.parts)
        for pattern in patterns
    )


def collect_text_files(
    input_dir: Path,
    output_file: Path | None = None,
    exclude_patterns: tuple[str, ...] = (),
    include_paths: tuple[str, ...] = (),
) -> list[tuple[str, Path]]:
    input_dir = input_dir.resolve()
    output_resolved = output_file.resolve() if output_file else None
    files: list[tuple[str, Path]] = []

    if not include_paths:
        for path in input_dir.rglob("*"):
            if not path.is_file():
                continue

            relative = path.relative_to(input_dir)
            try:
                resolved_relative = path.resolve().relative_to(input_dir)
                if resolved_relative.as_posix() != relative.as_posix():
                    continue
            except (OSError, RuntimeError, ValueError):
                continue
            if any(part in DEFAULT_EXCLUDED_DIRECTORIES for part in relative.parts):
                continue
            if output_resolved is not None and path.resolve() == output_resolved:
                continue
            if not is_text_file(path):
                continue

            relative_posix = relative.as_posix()
            if matches_exclude(relative_posix, exclude_patterns):
                continue

            files.append((relative_posix, path))

    for include_path in include_paths:
        candidate = Path(include_path)
        resolved = (
            candidate.resolve()
            if candidate.is_absolute()
            else (input_dir / candidate).resolve()
        )
        if output_resolved is not None and resolved == output_resolved:
            continue
        if not resolved.exists():
            raise FileNotFoundError(f"Included file not found: {include_path}")
        if not resolved.is_file():
            raise ValueError(f"Included path is not a file: {include_path}")
        if not is_text_file(resolved):
            raise ValueError(f"Included path is not a text file: {include_path}")

        try:
            relative = resolved.relative_to(input_dir)
            heading = relative.as_posix()
        except ValueError:
            try:
                heading = resolved.relative_to(Path.cwd()).as_posix()
            except ValueError:
                heading = resolved.as_posix()

        if any(existing.resolve() == resolved for _, existing in files):
            continue
        files.append((heading, resolved))

    files.sort(key=lambda item: item[0])
    return files


def markdown_fence(text: str) -> str:
    longest_run = 0
    current_run = 0
    for character in text:
        if character == "`":
            current_run += 1
            longest_run = max(longest_run, current_run)
        else:
            current_run = 0
    return "`" * max(3, longest_run + 1)


def language_hint(path: Path) -> str:
    return LANGUAGE_HINTS.get(path.suffix.lower(), "")


def render_markdown(files: list[tuple[str, Path]]) -> str:
    sections: list[str] = []
    for relative_path, path in files:
        text = path.read_bytes().decode("utf-8")
        fence = markdown_fence(text)
        hint = language_hint(path)
        sections.append(
            f"## {relative_path}\n\n"
            f"{fence}{hint}\n"
            f"{text}"
            f"{'' if text.endswith(('\\n', '\\r')) else chr(10)}"
            f"{fence}"
        )
    return "\n\n".join(sections) + ("\n" if sections else "")


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Combine text files from a folder into one Markdown document."
    )
    parser.add_argument("folder", type=Path, help="Input folder")
    parser.add_argument(
        "-o",
        "--output",
        type=Path,
        help="Output Markdown file (default: <folder-name>.md)",
    )
    parser.add_argument(
        "--exclude",
        action="append",
        default=[],
        help="Glob pattern to exclude; may be repeated",
    )
    parser.add_argument(
        "--include",
        action="append",
        default=[],
        help="Individual file to include; relative paths use the input folder",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    input_dir = args.folder.resolve()
    if not input_dir.exists():
        raise FileNotFoundError(f"Input folder not found: {input_dir}")
    if not input_dir.is_dir():
        raise NotADirectoryError(f"Input path is not a folder: {input_dir}")

    output_file = (
        args.output.resolve()
        if args.output
        else input_dir.with_name(f"{input_dir.name}.md")
    )
    output_file.parent.mkdir(parents=True, exist_ok=True)

    files = collect_text_files(
        input_dir,
        output_file=output_file,
        exclude_patterns=tuple(args.exclude),
        include_paths=tuple(args.include),
    )
    output_file.write_bytes(render_markdown(files).encode("utf-8"))
    print(output_file)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
