"""Tests for gdx2veda.

Each case runs gdx2veda in an empty directory that holds the example GDX file,
the .vdd files from examples/vdd and an empty directory `out`. It compares the
exit code, stdout and every file written, byte for byte, with the golden files
in output/gdx2veda/<case>. The golden files come from the legacy Delphi
gdx2veda of a GAMS installation; regenerate them with
`python -m tests.gdx2veda_golden`.

On faulty .vdd files of the cases marked `legacy_aborts`, the Delphi gdx2veda
fails an assertion or reads outside of an array and aborts. The port stops with
an internal error and exit code 1 instead, so the golden files of these cases
come from the port. The golden script checks that both versions write the same
files and the same stdout up to the last line.
"""

import shutil
import subprocess
import tempfile
import unittest
from dataclasses import dataclass
from pathlib import Path

from .common import (
    DIRECTORY_PATHS,
    RUNNING_ON_WINDOWS,
    WINDOWS_LIBRARY_SEARCH_REASON,
    ExecutableName,
    check_gdx_library_load_error,
    get_executable_path,
    run_executable_without_gdx_library,
)
from .examples.veda_example import create_veda_example

GDX_FILE_NAME = "veda_example.gdx"
VDD_DIRECTORY_PATH = DIRECTORY_PATHS.examples / "vdd"
STDOUT_FILE_NAME = "stdout.txt"
OUTPUT_DIRECTORY_NAME = "out"

# Lines that differ between builds or platforms: the audit line, and the error
# messages of Windows, which the golden files don't have
IGNORED_LINE_PREFIXES = (
    ("GMS2VEDA ", "*** Msg: ") if RUNNING_ON_WINDOWS else ("GMS2VEDA ",)
)


@dataclass(frozen=True)
class Gdx2VedaCase:
    arguments: list[str]
    return_code: int = 0
    # A file of the working directory that gdx2veda reads from standard input
    stdin_file_name: str | None = None
    legacy_aborts: bool = False


CASES: dict[str, Gdx2VedaCase] = {
    "no_arguments": Gdx2VedaCase([]),
    "short_help": Gdx2VedaCase(["-h"]),
    "long_help": Gdx2VedaCase(["--help"]),
    "audit": Gdx2VedaCase(["audit"]),
    "gdx_dump": Gdx2VedaCase(["veda_example"]),
    "missing_gdx": Gdx2VedaCase(["nosuch"], return_code=1),
    "missing_vdd": Gdx2VedaCase(["veda_example", "nosuch.vdd"], return_code=1),
    "vdd_is_directory": Gdx2VedaCase(
        ["veda_example", OUTPUT_DIRECTORY_NAME], return_code=1
    ),
    "vdd_from_stdin": Gdx2VedaCase(["veda_example", ""], stdin_file_name="full.vdd"),
    "full": Gdx2VedaCase(["veda_example", "full.vdd", "veda_example", "full.dump"]),
    "full_run_name": Gdx2VedaCase([GDX_FILE_NAME, "full.vdd", "myrun"]),
    "full_csv_run_name": Gdx2VedaCase(["veda_example", "full.vdd", "myrun.csv"]),
    "run_name_in_directory": Gdx2VedaCase(
        ["veda_example", "full.vdd", f"{OUTPUT_DIRECTORY_NAME}/myrun"]
    ),
    "options": Gdx2VedaCase(
        ["veda_example", "options.vdd", "veda_example", "options.dump"]
    ),
    "options_order": Gdx2VedaCase(["veda_example", "options_order.vdd"], return_code=1),
    "parent": Gdx2VedaCase(
        ["veda_example", "parent.vdd", "veda_example", "parent.dump"]
    ),
    "parent_csv": Gdx2VedaCase(["veda_example", "parent_csv.vdd"]),
    "parent_csv_run_name": Gdx2VedaCase(["veda_example", "parent.vdd", "parent.csv"]),
    "parent_errors": Gdx2VedaCase(["veda_example", "parent_errors.vdd"], return_code=1),
    "errors": Gdx2VedaCase(
        ["veda_example", "errors.vdd", "veda_example", "errors.dump"], return_code=1
    ),
    "errors_crlf": Gdx2VedaCase(
        ["veda_example", "errors_crlf.vdd", "veda_example", "errors_crlf.dump"],
        return_code=1,
    ),
    "early_exit": Gdx2VedaCase(["veda_example", "early_exit.vdd"]),
    "csv": Gdx2VedaCase(["veda_example", "csv.vdd"]),
    "csv_csv_run_name": Gdx2VedaCase(["veda_example", "csv.vdd", "other.csv"]),
    "long_names": Gdx2VedaCase(
        ["veda_example", "long_names.vdd", "veda_example", "long_names.dump"]
    ),
    "dimension_text_parent": Gdx2VedaCase(
        ["veda_example", "dimension_text_parent.vdd"]
    ),
    "literals": Gdx2VedaCase(["veda_example", "literals.vdd"]),
    "too_many_literals": Gdx2VedaCase(
        ["veda_example", "too_many_literals.vdd", "veda_example", "literals.dump"],
        return_code=1,
    ),
    "assertion_dimension_text": Gdx2VedaCase(
        ["veda_example", "assertion_dimension_text.vdd"],
        return_code=1,
        legacy_aborts=True,
    ),
    "assertion_tab_member": Gdx2VedaCase(
        ["veda_example", "assertion_tab_member.vdd"],
        return_code=1,
        legacy_aborts=True,
    ),
    "too_many_members": Gdx2VedaCase(
        ["veda_example", "too_many_members.vdd"],
        return_code=1,
        legacy_aborts=True,
    ),
}


def prepare_inputs(working_directory: Path, gdx_file_path: Path) -> set[str]:
    """Copies the inputs into the working directory and returns their paths."""
    shutil.copy(gdx_file_path, working_directory / GDX_FILE_NAME)
    for vdd_file_path in VDD_DIRECTORY_PATH.glob("*.vdd"):
        shutil.copy(vdd_file_path, working_directory)
    (working_directory / OUTPUT_DIRECTORY_NAME).mkdir()

    # The same file with Windows line endings
    errors_vdd = (VDD_DIRECTORY_PATH / "errors.vdd").read_bytes()
    (working_directory / "errors_crlf.vdd").write_bytes(
        errors_vdd.replace(b"\n", b"\r\n")
    )
    # The parent dimension with the CSV format
    parent_vdd = (VDD_DIRECTORY_PATH / "parent.vdd").read_bytes()
    (working_directory / "parent_csv.vdd").write_bytes(parent_vdd + b"Format csv\n")
    # One literal more than the 100 the Delphi version has room for
    (working_directory / "too_many_literals.vdd").write_text(
        "[Dimensions]\nAttribute a\nProcess p\n[DataEntries]\n"
        + "".join(f"COST{number} cost /wind/\n" for number in range(1, 102)),
        newline="\n",
    )
    return set(read_files(working_directory))


def read_files(directory: Path) -> dict[str, bytes]:
    """Reads all files below the directory, keyed by their relative path."""
    return {
        path.relative_to(directory).as_posix(): path.read_bytes()
        for path in sorted(directory.rglob("*"))
        if path.is_file()
    }


def read_output_files(
    working_directory: Path, input_paths: set[str]
) -> dict[str, bytes]:
    """Reads the files gdx2veda wrote."""
    return {
        path: content
        for path, content in read_files(working_directory).items()
        if path not in input_paths
    }


def run_gdx2veda(
    executable_path: Path, case: Gdx2VedaCase, working_directory: Path
) -> subprocess.CompletedProcess[bytes]:
    stdin = (
        b""
        if case.stdin_file_name is None
        else (working_directory / case.stdin_file_name).read_bytes()
    )
    return subprocess.run(
        [str(executable_path), *case.arguments],
        input=stdin,
        capture_output=True,
        check=False,
        cwd=working_directory,
    )


def platform_line_endings(golden_content: bytes) -> bytes:
    """The golden files have LF line endings; text files on Windows have CRLF.

    A Windows checkout may have converted the golden files to CRLF already, so
    they are normalized to LF first. No golden file contains a CR otherwise.
    """
    content = golden_content.replace(b"\r\n", b"\n")
    return content.replace(b"\n", b"\r\n") if RUNNING_ON_WINDOWS else content


def lines(content: bytes) -> list[str]:
    """Splits at LF only, so that a CR stays visible at the end of a line."""
    return content.decode("latin-1").split("\n")


def comparable_lines(content: bytes) -> list[str]:
    return [
        line for line in lines(content) if not line.startswith(IGNORED_LINE_PREFIXES)
    ]


class TestGdx2Veda(unittest.TestCase):
    EXECUTABLE_NAME: ExecutableName = "gdx2veda"

    temporary_directory: tempfile.TemporaryDirectory[str]
    gdx_file_path: Path

    @classmethod
    def setUpClass(cls) -> None:
        cls.temporary_directory = tempfile.TemporaryDirectory()
        cls.gdx_file_path = Path(cls.temporary_directory.name) / GDX_FILE_NAME
        create_veda_example(cls.gdx_file_path)

    @classmethod
    def tearDownClass(cls) -> None:
        cls.temporary_directory.cleanup()

    def check_case(self, case_name: str) -> None:
        case = CASES[case_name]
        golden_directory_path = DIRECTORY_PATHS.output.gdx2veda / case_name

        with tempfile.TemporaryDirectory() as working_directory_name:
            working_directory = Path(working_directory_name)
            input_paths = prepare_inputs(working_directory, self.gdx_file_path)
            output = run_gdx2veda(
                get_executable_path(self.EXECUTABLE_NAME), case, working_directory
            )
            output_files = read_output_files(working_directory, input_paths)

        self.assertEqual(output.returncode, case.return_code)
        self.assertEqual(output.stderr, b"")

        golden_files = read_files(golden_directory_path)
        golden_stdout = platform_line_endings(golden_files.pop(STDOUT_FILE_NAME))
        self.assertEqual(
            comparable_lines(output.stdout), comparable_lines(golden_stdout)
        )

        self.assertEqual(sorted(output_files), sorted(golden_files))
        for path, golden_content in golden_files.items():
            with self.subTest(path=path):
                self.assertEqual(
                    lines(output_files[path]),
                    lines(platform_line_endings(golden_content)),
                )

    def test_no_arguments(self) -> None:
        self.check_case("no_arguments")

    def test_short_help(self) -> None:
        self.check_case("short_help")

    def test_long_help(self) -> None:
        self.check_case("long_help")

    def test_audit(self) -> None:
        self.check_case("audit")

    def test_gdx_dump(self) -> None:
        self.check_case("gdx_dump")

    def test_missing_gdx(self) -> None:
        self.check_case("missing_gdx")

    def test_missing_vdd(self) -> None:
        self.check_case("missing_vdd")

    def test_vdd_is_directory(self) -> None:
        self.check_case("vdd_is_directory")

    def test_vdd_from_stdin(self) -> None:
        self.check_case("vdd_from_stdin")

    def test_full(self) -> None:
        self.check_case("full")

    def test_full_run_name(self) -> None:
        self.check_case("full_run_name")

    def test_full_csv_run_name(self) -> None:
        self.check_case("full_csv_run_name")

    def test_run_name_in_directory(self) -> None:
        self.check_case("run_name_in_directory")

    def test_options(self) -> None:
        self.check_case("options")

    def test_options_order(self) -> None:
        self.check_case("options_order")

    def test_parent(self) -> None:
        self.check_case("parent")

    def test_parent_csv(self) -> None:
        self.check_case("parent_csv")

    def test_parent_csv_run_name(self) -> None:
        self.check_case("parent_csv_run_name")

    def test_parent_errors(self) -> None:
        self.check_case("parent_errors")

    def test_errors(self) -> None:
        self.check_case("errors")

    def test_errors_crlf(self) -> None:
        self.check_case("errors_crlf")

    def test_early_exit(self) -> None:
        self.check_case("early_exit")

    def test_csv(self) -> None:
        self.check_case("csv")

    def test_csv_csv_run_name(self) -> None:
        self.check_case("csv_csv_run_name")

    def test_long_names(self) -> None:
        self.check_case("long_names")

    def test_dimension_text_parent(self) -> None:
        self.check_case("dimension_text_parent")

    def test_literals(self) -> None:
        self.check_case("literals")

    def test_too_many_literals(self) -> None:
        self.check_case("too_many_literals")

    def test_assertion_dimension_text(self) -> None:
        self.check_case("assertion_dimension_text")

    def test_assertion_tab_member(self) -> None:
        self.check_case("assertion_tab_member")

    def test_too_many_members(self) -> None:
        self.check_case("too_many_members")

    @unittest.skipIf(RUNNING_ON_WINDOWS, WINDOWS_LIBRARY_SEARCH_REASON)
    def test_gdx_library_not_loadable(self) -> None:
        output = run_executable_without_gdx_library(
            self.EXECUTABLE_NAME, [self.gdx_file_path]
        )
        check_gdx_library_load_error(
            self, output, return_code=1, message_prefix="*** Msg: "
        )

    def test_all_cases_have_a_test(self) -> None:
        test_names = {name for name in dir(self) if name.startswith("test_")}
        for case_name in CASES:
            with self.subTest(case_name=case_name):
                self.assertIn(f"test_{case_name}", test_names)
