# Folder to Markdown Include Priority Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make `--include` an allowlist: when present, only explicitly included text files are written.

**Architecture:** Change `collect_text_files` so traversal is skipped whenever `include_paths` is non-empty. Resolve, validate, deduplicate, and sort the explicit file list exactly as before.

**Tech Stack:** Python 3.14, standard library, unittest/pytest.

**Spec:** Approved conversational design in this session.

## Global Constraints

- Without `--include`, retain recursive traversal and `--exclude` behavior.
- With `--include`, do not add any traversed files.
- Relative includes resolve from the input directory; absolute includes remain absolute.
- Skip the output file and reject missing, directory, binary, or unreadable includes.
- Preserve deterministic heading and sorting behavior.

## Review Focus

- Include plus exclude: included file is selected regardless of exclude, but unlisted files are absent.
- Include only: traversal must not run, even for a populated folder.
- Duplicate include: resolved duplicate appears once.
- Empty include list: existing traversal behavior remains unchanged.
- Invalid include: missing, directory, binary, and output paths are handled as before.

---

### Task 1: Make include an allowlist

**Files:**
- Modify: `tools/folder_to_markdown.py`
- Modify: `tools/tests/test_folder_to_markdown.py`
- Modify: `README.md`

**Interfaces:**
- Consumes: `collect_text_files(input_dir, output_file=None, exclude_patterns=(), include_paths=())`
- Produces: only explicit include entries when `include_paths` is non-empty; otherwise existing traversal entries.

- [ ] **Step 1: Add failing tests**

Add `test_collect_text_files_include_is_allowlist` asserting two files in the input plus one included file returns only that included file.
Update `test_collect_text_files_explicit_include_bypasses_exclude` to assert only the included file is returned despite another traversable file.

- [ ] **Step 2: Run the focused tests and confirm RED**

Run: `uv run pytest tools/tests/test_folder_to_markdown.py`
Expected: the allowlist test fails because unrelated files are still collected.

- [ ] **Step 3: Implement traversal gating**

In `collect_text_files`, when `include_paths` is non-empty, skip the `input_dir.rglob("*")` traversal loop.
Resolve and process only `include_paths`, then preserve deduplication and sorting.
When `include_paths` is empty, leave the existing traversal loop unchanged.

- [ ] **Step 4: Run focused tests and confirm GREEN**

Run: `uv run pytest tools/tests/test_folder_to_markdown.py`
Expected: all folder-to-Markdown tests pass.

- [ ] **Step 5: Update README**

State that with `--include`, only listed files are included and `--exclude` does not add other files.

- [ ] **Step 6: Run full verification**

Run: `uv run pytest`
Expected: all repository Python tests pass.
