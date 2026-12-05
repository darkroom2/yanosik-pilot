# Folder to Markdown Include Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add repeatable `--include` file arguments that can add explicit text files even outside normal traversal or exclusion rules.

**Architecture:** Extend argument parsing and collection with a small include resolver. Traverse files as before, then append explicitly requested text files with stable headings and deduplicate resolved paths.

**Tech Stack:** Python 3.14, standard library, unittest/pytest.

**Spec:** `docs/superpowers/specs/2026-11-28-folder-to-markdown-design.md`

## Global Constraints

- Preserve UTF-8 text decoding and deterministic sorted traversal.
- Keep `--exclude` behavior unchanged for files discovered by traversal.
- Do not add dependencies.
- Reject missing, directory, binary, or unreadable included paths.
- Never include the resolved output file.

## Review Focus

- Include and exclude overlap: explicit include must win over exclusion for the owning test.
- Relative include: resolution must be based on input directory.
- External include: heading must remain deterministic and never expose symlinks outside through traversal.
- Duplicate include/traversal: same file must appear once.
- Output file include: must not render the destination file.

---

### Task 1: Add include collection behavior and CLI

**Files:**
- Modify: `tools/folder_to_markdown.py`
- Modify: `tools/tests/test_folder_to_markdown.py`
- Modify: `README.md`

**Interfaces:**
- Consumes: `input_dir: Path`, `include_paths: tuple[str, ...]`, `exclude_patterns: tuple[str, ...]`
- Produces: `collect_text_files(input_dir, output_file=None, exclude_patterns=(), include_paths=()) -> list[tuple[str, Path]]`
- CLI: repeatable `--include PATH`

- [ ] **Step 1: Add failing tests for relative include, exclusion override, external file, duplicates, invalid files, and output exclusion**

Test names and assertions:
- `test_collect_text_files_includes_explicit_relative_file`
- `test_collect_text_files_explicit_include_bypasses_exclude`
- `test_collect_text_files_accepts_external_include`
- `test_collect_text_files_deduplicates_includes`
- `test_collect_text_files_rejects_invalid_include`
- `test_main_accepts_repeated_includes`

Cover missing, directory, binary, and output includes with `ValueError` or `FileNotFoundError`.

- [ ] **Step 2: Run `uv run pytest tools/tests/test_folder_to_markdown.py` and confirm new tests fail**

- [ ] **Step 3: Implement `--include` parsing and include resolution**

Add `--include` to `parse_args` with `action="append"` and default `[]`.
Pass `tuple(args.include)` to `collect_text_files` via `include_paths`.
Resolve relative include paths against `input_dir.resolve()` and absolute paths directly.
For a file inside input_dir, heading is relative POSIX path.
For a file outside input_dir, heading is its resolved POSIX path relative to the process current working directory if inside it, otherwise its absolute POSIX path.
Reject symlinks that resolve outside input_dir only when discovered by traversal; explicitly included files may be outside input_dir.
Reject the resolved output file, directories, missing files, binary files, and unreadable text as `ValueError` or `FileNotFoundError`.
Merge include entries with traversal results, deduplicate by resolved path, and sort all entries by heading.

- [ ] **Step 4: Run focused tests**

Run: `uv run pytest tools/tests/test_folder_to_markdown.py`
Expected: PASS.

- [ ] **Step 5: Update README usage**

Document repeated `--include` and explain it can override exclusions for explicitly named files.

- [ ] **Step 6: Run full Python test suite**

Run: `uv run pytest`
Expected: PASS.
