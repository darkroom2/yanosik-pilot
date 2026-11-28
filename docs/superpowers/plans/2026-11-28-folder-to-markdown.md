# Folder to Markdown Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a standard-library Python CLI that writes a repository folder's text files into one deterministic Markdown document.

**Architecture:** `tools/folder_to_markdown.py` will expose small helpers for binary/text detection, file traversal, Markdown rendering, argument parsing, and the CLI entry point. `tools/tests/test_folder_to_markdown.py` will verify traversal and rendering behavior before implementation.

**Tech Stack:** Python 3.14, argparse, pathlib, pytest/unittest, Markdown fenced code blocks.

**Spec:** `docs/superpowers/specs/2026-11-28-folder-to-markdown-design.md`

## Global Constraints

- Use only the Python standard library.
- CLI interface: `python tools/folder_to_markdown.py <folder> -o <output.md>`.
- Skip `.git`, `.venv`, `__pycache__`, and `node_modules` directories by default.
- Skip binary files and unreadable text files.
- Never include the resolved output file.
- Paths in Markdown headings must be POSIX-style relative paths.

## Review Focus

- Empty and missing input directories: missing input must fail; an existing empty directory must produce a valid Markdown document. Test `main` or `collect_text_files`.
- Binary content: detect NUL-containing decoded/undecodable files and exclude them. Test `is_text_file`.
- Fence collisions: choose a fence length longer than every run of backticks in a file. Test `markdown_fence`.
- Custom excludes: repeated `--exclude` patterns must exclude matching relative paths. Test `matches_exclude`.
- Output stability: identical input produces identical relative headings and byte-for-byte file text. Test `render_markdown`.

---

### Task 1: Add text collection and Markdown rendering tests

**Files:**
- Create: `tools/tests/test_folder_to_markdown.py`
- No production files in this task.

**Interfaces:**
- Test-only imports: `is_text_file`, `collect_text_files`, `markdown_fence`, `render_markdown`, `main`.

- [ ] **Step 1: Write failing tests for binary detection and text collection**

```python
def test_is_text_file_rejects_binary_bytes(self):
    ...

def test_collect_text_files_is_sorted_and_skips_defaults(self):
    ...
```

- [ ] **Step 2: Write failing tests for Markdown rendering and custom excludes**

```python
def test_markdown_fence_grows_for_long_backtick_runs(self):
    ...

def test_render_markdown_uses_relative_paths_and_language_hints(self):
    ...

def test_collect_text_files_accepts_custom_glob_excludes(self):
    ...
```

- [ ] **Step 3: Write a failing CLI test**

Verify `main(["input", "-o", "input/result.md"])` creates a Markdown file and prints the output path. Verify missing input raises `SystemExit` or a clear `FileNotFoundError`.

- [ ] **Step 4: Run the test file and confirm it fails**

Run: `uv run pytest tools/tests/test_folder_to_markdown.py`
Expected: FAIL because `folder_to_markdown` is not implemented.

### Task 2: Implement the folder-to-Markdown CLI

**Files:**
- Create: `tools/folder_to_markdown.py`

**Interfaces:**
- `is_text_file(path: Path) -> bool`
- `matches_exclude(relative_path: str, patterns: tuple[str, ...]) -> bool`
- `collect_text_files(input_dir: Path, output_file: Path | None = None, exclude_patterns: tuple[str, ...] = ()) -> list[tuple[str, Path]]`
- `markdown_fence(text: str) -> str`
- `language_hint(path: Path) -> str`
- `render_markdown(files: list[tuple[str, Path]]) -> str`
- `parse_args(argv: list[str] | None = None) -> argparse.Namespace`
- `main(argv: list[str] | None = None) -> int`

- [ ] **Step 1: Implement UTF-8 text detection and default/custom exclusions**

Use `path.read_text(encoding="utf-8")`; exclude NUL-containing or decode-failing files. Reject symlinks that resolve outside the input directory.

- [ ] **Step 2: Implement deterministic traversal and Markdown rendering**

Sort relative POSIX paths case-sensitively; use `## {relative_path}` headings and language hints for common source extensions.

- [ ] **Step 3: Implement argparse and the CLI entry point**

Positional `folder`; `-o/--output` default `folder.md`; repeatable `--exclude`. Create no parent directory outside the input? Parent directories may be created for the output.

- [ ] **Step 4: Run focused tests**

Run: `uv run pytest tools/tests/test_folder_to_markdown.py`
Expected: PASS.

- [ ] **Step 5: Run the repository Python test suite**

Run: `uv run pytest`
Expected: PASS.

### Task 3: Document CLI usage

**Files:**
- Modify: `README.md`
- Modify: `TODO.md` only if follow-up hardware or open work is found; otherwise leave unchanged.

- [ ] **Step 1: Add a concise tools usage section**

Document positional folder, `-o`, repeatable `--exclude`, default exclusions, and a concrete example.

- [ ] **Step 2: Verify the command on a small temporary folder**

Run: `python tools/folder_to_markdown.py tools/tests -o .tmp-tools-tests.md`
Then inspect the generated file and remove it.

- [ ] **Step 3: Run the focused tests once more**

Run: `uv run pytest tools/tests/test_folder_to_markdown.py`
Expected: PASS.
