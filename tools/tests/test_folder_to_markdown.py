import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import folder_to_markdown


class FolderToMarkdownHelpers(unittest.TestCase):
    def test_is_text_file_rejects_binary_bytes(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            text_file = Path(temp_dir) / "text.txt"
            binary_file = Path(temp_dir) / "binary.bin"
            text_file.write_text("hello\n", encoding="utf-8")
            binary_file.write_bytes(b"\x00\x01\x02")

            self.assertTrue(folder_to_markdown.is_text_file(text_file))
            self.assertFalse(folder_to_markdown.is_text_file(binary_file))

    def test_collect_text_files_is_sorted_and_skips_defaults(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            (root / "b.py").write_text("print('b')\n", encoding="utf-8")
            (root / "a.txt").write_text("a\n", encoding="utf-8")
            (root / ".git").mkdir()
            (root / ".git" / "ignored.txt").write_text("ignored\n", encoding="utf-8")
            (root / ".venv").mkdir()
            (root / ".venv" / "ignored.txt").write_text("ignored\n", encoding="utf-8")

            files = folder_to_markdown.collect_text_files(root)

            self.assertEqual(
                [relative_path for relative_path, _ in files],
                ["a.txt", "b.py"],
            )

    def test_markdown_fence_grows_for_backtick_runs(self):
        self.assertEqual(folder_to_markdown.markdown_fence("plain"), "```")
        self.assertEqual(
            folder_to_markdown.markdown_fence("before\n```\nafter"),
            "````",
        )

    def test_render_markdown_uses_relative_paths_and_language_hints(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            source = root / "src" / "main.py"
            source.parent.mkdir()
            source.write_text("print('hello')\n", encoding="utf-8")

            markdown = folder_to_markdown.render_markdown(
                [("src/main.py", source)]
            )

            self.assertIn("## src/main.py", markdown)
            self.assertIn("```python", markdown)
            self.assertIn("print('hello')", markdown)

    def test_collect_text_files_accepts_custom_glob_excludes(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            (root / "keep.txt").write_text("keep\n", encoding="utf-8")
            (root / "skip.log").write_text("skip\n", encoding="utf-8")

            files = folder_to_markdown.collect_text_files(
                root,
                exclude_patterns=("*.log",),
            )

            self.assertEqual(
                [relative_path for relative_path, _ in files],
                ["keep.txt"],
            )

    def test_collect_text_files_includes_explicit_relative_file(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            (root / "excluded").mkdir()
            source = root / "excluded" / "included.txt"
            source.write_text("included\n", encoding="utf-8")

            files = folder_to_markdown.collect_text_files(
                root,
                include_paths=("excluded/included.txt",),
            )

            self.assertEqual(
                [relative_path for relative_path, _ in files],
                ["excluded/included.txt"],
            )

    def test_collect_text_files_explicit_include_bypasses_exclude(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            source = root / "included.log"
            source.write_text("included\n", encoding="utf-8")
            (root / "unlisted.txt").write_text("unlisted\n", encoding="utf-8")

            files = folder_to_markdown.collect_text_files(
                root,
                exclude_patterns=("*.log",),
                include_paths=("included.log",),
            )

            self.assertEqual(
                [relative_path for relative_path, _ in files],
                ["included.log"],
            )

    def test_collect_text_files_accepts_external_include(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            temp = Path(temp_dir)
            root = temp / "input"
            root.mkdir()
            outside = temp / "outside.txt"
            outside.write_text("outside\n", encoding="utf-8")

            files = folder_to_markdown.collect_text_files(
                root,
                include_paths=(str(outside),),
            )

            self.assertEqual(len(files), 1)
            self.assertEqual(files[0][1], outside.resolve())

    def test_collect_text_files_deduplicates_includes(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            source = root / "included.txt"
            source.write_text("included\n", encoding="utf-8")

            files = folder_to_markdown.collect_text_files(
                root,
                include_paths=("included.txt", "./included.txt"),
            )

            self.assertEqual(len(files), 1)

    def test_collect_text_files_rejects_invalid_include(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            binary = root / "binary.bin"
            binary.write_bytes(b"\x00\x01")

            with self.assertRaisesRegex(ValueError, "text file"):
                folder_to_markdown.collect_text_files(
                    root,
                    include_paths=("binary.bin",),
                )

    def test_collect_text_files_excludes_directory_name(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            (root / "keep.txt").write_text("keep\n", encoding="utf-8")
            (root / "vendor").mkdir()
            (root / "vendor" / "skip.txt").write_text("skip\n", encoding="utf-8")

            files = folder_to_markdown.collect_text_files(
                root,
                exclude_patterns=("vendor",),
            )

            self.assertEqual(
                [relative_path for relative_path, _ in files],
                ["keep.txt"],
            )

    def test_render_markdown_preserves_text_and_line_endings(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            source = Path(temp_dir) / "sample.txt"
            source.write_bytes(b"first\r\nsecond\r\n")

            markdown = folder_to_markdown.render_markdown(
                [("sample.txt", source)]
            )

            self.assertIn("first\r\nsecond\r\n", markdown)

    def test_collect_text_files_rejects_symlinks_outside_input(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir) / "input"
            root.mkdir()
            outside = Path(temp_dir) / "outside.txt"
            outside.write_text("secret\n", encoding="utf-8")
            link = root / "link.txt"
            try:
                link.symlink_to(outside)
            except OSError:
                self.skipTest("Symlinks are not available")

            files = folder_to_markdown.collect_text_files(root)

            self.assertEqual(files, [])

    def test_missing_input_directory_is_rejected(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            missing = Path(temp_dir) / "missing"
            with self.assertRaisesRegex(FileNotFoundError, "not found"):
                folder_to_markdown.main([
                    str(missing),
                    "-o",
                    str(Path(temp_dir) / "output.md"),
                ])

    def test_main_writes_markdown_and_excludes_output(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir) / "input"
            root.mkdir()
            (root / "hello.txt").write_text("hello\n", encoding="utf-8")
            output = root / "combined.md"

            result = folder_to_markdown.main([
                str(root),
                "-o",
                str(output),
            ])

            self.assertEqual(result, 0)
            self.assertIn("## hello.txt", output.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
