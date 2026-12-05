# Folder to Markdown

## Intent

Provide a Python CLI in `tools/` that combines the readable text files from a folder into one Markdown document. It is intended for preparing source repositories or documentation trees for review or AI-assisted analysis.

## Goals

- Accept an input directory and an output Markdown path.
- Include regular text files recursively in a deterministic relative-path order.
- Render each file under a heading containing its relative path and a fenced code block.
- Skip common generated, VCS, binary, and output files.
- Use only the Python standard library.

## Non-goals

- Semantic summarization or rewriting of source content.
- Support for binary file formats.
- Reading files outside the selected input directory.

## Approaches

1. Shell tools plus a generated Markdown fragment: simple, but platform-dependent and weak at exclusions and text detection.
2. Python CLI with explicit traversal and testable helpers: portable, deterministic, and consistent with the repository's existing tools.

The Python CLI approach is selected.

## Constraints

- Python 3.14 project environment.
- CLI interface: `python tools/folder_to_markdown.py <folder> -o <output.md>`.
- Optional `--exclude` can be repeated to add directory or file glob patterns.
- Optional `--include` can be repeated to add individual files. Relative paths are resolved from the input directory; absolute paths are supported.
- Explicitly included text files bypass `--exclude` and the default directory exclusions, but binary files and paths that are not regular text files are rejected with a CLI error.
- Each included file is shown under a stable heading. Files inside the input directory use their input-relative path; files outside it use a workspace-relative path when possible, otherwise the absolute path.
- Default skipped directory names: `.git`, `.venv`, `__pycache__`, `node_modules`.
- Skip the output file, binary files, and unreadable text files.
- Preserve file contents byte-for-byte as text in Markdown code fences; use UTF-8 for decoding.
- If a file contains the selected fence string, add one or more backticks to make the closing fence unambiguous.
