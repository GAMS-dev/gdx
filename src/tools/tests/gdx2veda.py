"""Tests for gdx2veda.

Each case runs gdx2veda in an empty directory that holds the example GDX file
and the .vdd files from examples/vdd, then compares the exit code, stdout and
every file written with the golden files in output/gdx2veda/<case>. The golden
files come from the legacy Delphi gdx2veda of a GAMS installation; regenerate
them with `python -m tests.gdx2veda_golden`.
"""

import shutil
import tempfile
import unittest
from dataclasses import dataclass
from pathlib import Path

from .common import DIRECTORY_PATHS, ExecutableName, run_executable
from .examples.veda_example import create_veda_example

GDX_FILE_NAME = "veda_example.gdx"
VDD_DIRECTORY_PATH = DIRECTORY_PATHS.examples / "vdd"
STDOUT_FILE_NAME = "stdout.txt"

# Lines that differ between builds or platforms: the audit line and the
# operating system's error messages
IGNORED_LINE_PREFIXES = ("GMS2VEDA ", "*** Msg: ")


@dataclass(frozen=True)
class Gdx2VedaCase:
    arguments: list[str]
    return_code: int = 0


CASES: dict[str, Gdx2VedaCase] = {
    "no_arguments": Gdx2VedaCase([]),
    "short_help": Gdx2VedaCase(["-h"]),
    "long_help": Gdx2VedaCase(["--help"]),
    "audit": Gdx2VedaCase(["audit"]),
    "gdx_dump": Gdx2VedaCase(["veda_example"]),
    "missing_gdx": Gdx2VedaCase(["nosuch"], return_code=1),
    "missing_vdd": Gdx2VedaCase(["veda_example", "nosuch.vdd"], return_code=1),
    "full": Gdx2VedaCase(["veda_example", "full.vdd", "veda_example", "full.dump"]),
    "full_run_name": Gdx2VedaCase([GDX_FILE_NAME, "full.vdd", "myrun"]),
    "full_csv_run_name": Gdx2VedaCase(["veda_example", "full.vdd", "myrun.csv"]),
    "options": Gdx2VedaCase(
        ["veda_example", "options.vdd", "veda_example", "options.dump"]
    ),
    "options_order": Gdx2VedaCase(["veda_example", "options_order.vdd"], return_code=1),
    "parent": Gdx2VedaCase(
        ["veda_example", "parent.vdd", "veda_example", "parent.dump"]
    ),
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
}


def prepare_inputs(working_directory: Path, gdx_file_path: Path) -> set[str]:
    """Copies the inputs into the working directory and returns their names."""
    shutil.copy(gdx_file_path, working_directory / GDX_FILE_NAME)
    for vdd_file_path in VDD_DIRECTORY_PATH.glob("*.vdd"):
        shutil.copy(vdd_file_path, working_directory)
    # The same file with Windows line endings
    errors_vdd = (VDD_DIRECTORY_PATH / "errors.vdd").read_bytes()
    (working_directory / "errors_crlf.vdd").write_bytes(
        errors_vdd.replace(b"\n", b"\r\n")
    )
    return {path.name for path in working_directory.iterdir()}


def read_output_files(
    working_directory: Path, input_file_names: set[str]
) -> dict[str, str]:
    """Reads the files gdx2veda wrote, with line endings normalized."""
    return {
        path.name: path.read_text(encoding="latin-1")
        for path in sorted(working_directory.iterdir())
        if path.name not in input_file_names
    }


def comparable_lines(text: str) -> list[str]:
    return [
        line for line in text.split("\n") if not line.startswith(IGNORED_LINE_PREFIXES)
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
            input_file_names = prepare_inputs(working_directory, self.gdx_file_path)

            output = run_executable(
                self.EXECUTABLE_NAME, list(case.arguments), working_directory
            )
            output_files = read_output_files(working_directory, input_file_names)

        self.assertEqual(output.returncode, case.return_code)
        self.assertEqual(output.stderr, "")

        golden_stdout = (golden_directory_path / STDOUT_FILE_NAME).read_text(
            encoding="latin-1"
        )
        self.assertEqual(
            comparable_lines(output.stdout), comparable_lines(golden_stdout)
        )

        golden_files = read_output_files(golden_directory_path, {STDOUT_FILE_NAME})
        self.assertEqual(sorted(output_files), sorted(golden_files))
        for file_name, golden_content in golden_files.items():
            with self.subTest(file_name=file_name):
                self.assertEqual(
                    output_files[file_name].split("\n"), golden_content.split("\n")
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

    def test_full(self) -> None:
        self.check_case("full")

    def test_full_run_name(self) -> None:
        self.check_case("full_run_name")

    def test_full_csv_run_name(self) -> None:
        self.check_case("full_csv_run_name")

    def test_options(self) -> None:
        self.check_case("options")

    def test_options_order(self) -> None:
        self.check_case("options_order")

    def test_parent(self) -> None:
        self.check_case("parent")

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

    def test_all_cases_have_a_test(self) -> None:
        test_names = {name for name in dir(self) if name.startswith("test_")}
        for case_name in CASES:
            with self.subTest(case_name=case_name):
                self.assertIn(f"test_{case_name}", test_names)
