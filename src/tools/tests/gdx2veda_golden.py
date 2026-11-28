"""Writes the golden files of the gdx2veda tests.

Runs the legacy Delphi gdx2veda of a GAMS installation on every case in
tests/gdx2veda.py and stores its stdout and output files in
output/gdx2veda/<case>. The legacy gdx2veda is taken from
GAMS_SYSTEM_DIRECTORY, or else from PATH:

    UV_PROJECT_ENVIRONMENT=$PWD/.venv uv run --no-dev --directory src/tools \\
      -m tests.gdx2veda_golden

Run it on Linux or macOS: the tests expect golden files with LF line endings.

For the cases marked `legacy_aborts`, the legacy gdx2veda must abort with a
failed assertion. Their golden files come from the C++ port in the build
directory, after checking that it writes the same files and the same stdout,
except for its internal error message instead of the assertion message.
"""

import os
import shutil
import sys
import tempfile
from pathlib import Path

from .common import DIRECTORY_PATHS, RUNNING_ON_WINDOWS, get_executable_path
from .examples.veda_example import create_veda_example
from .gdx2veda import (
    CASES,
    GDX_FILE_NAME,
    STDOUT_FILE_NAME,
    Gdx2VedaCase,
    comparable_lines,
    prepare_inputs,
    read_output_files,
    run_gdx2veda,
)

LEGACY_ASSERTION_PREFIX = "P3 Standard Exception Handler: Assertion failure"
PORT_INTERNAL_ERROR_PREFIX = "*** Internal error: "

type Result = tuple[int, bytes, dict[str, bytes]]


def find_legacy_gdx2veda() -> Path | None:
    executable_name = "gdx2veda.exe" if RUNNING_ON_WINDOWS else "gdx2veda"
    system_directory = os.environ.get("GAMS_SYSTEM_DIRECTORY")
    if system_directory is not None:
        executable_path = Path(system_directory) / executable_name
        return executable_path if executable_path.is_file() else None
    executable = shutil.which(executable_name)
    return Path(executable) if executable is not None else None


def run_case(executable_path: Path, case: Gdx2VedaCase, gdx_file_path: Path) -> Result:
    with tempfile.TemporaryDirectory() as working_directory_name:
        working_directory = Path(working_directory_name)
        input_paths = prepare_inputs(working_directory, gdx_file_path)
        output = run_gdx2veda(executable_path, case, working_directory)
        return (
            output.returncode,
            output.stdout,
            read_output_files(working_directory, input_paths),
        )


def without_last_line(stdout: bytes, prefix: str) -> list[str] | None:
    """The lines before the last one, if the last nonempty line starts with prefix."""
    lines = comparable_lines(stdout)
    while lines and lines[-1] == "":
        lines.pop()
    if not lines or not lines[-1].startswith(prefix):
        return None
    return lines[:-1]


def check_legacy_abort(legacy: Result, port: Result, case: Gdx2VedaCase) -> str | None:
    """Returns why the port's result can't stand in for the aborting legacy one."""
    legacy_lines = without_last_line(legacy[1], LEGACY_ASSERTION_PREFIX)
    if legacy[0] == 0 or legacy_lines is None:
        return "the legacy gdx2veda did not abort with a failed assertion"
    if port[0] != case.return_code:
        return f"the port exited with {port[0]}, expected {case.return_code}"
    if without_last_line(port[1], PORT_INTERNAL_ERROR_PREFIX) != legacy_lines:
        return "the stdout of the port differs before its internal error"
    if port[2] != legacy[2]:
        return "the port wrote other files"
    return None


def main() -> int:
    legacy_executable_path = find_legacy_gdx2veda()
    if legacy_executable_path is None:
        print("Could not find the legacy gdx2veda", file=sys.stderr)
        return 1
    print(f"Writing golden files with {legacy_executable_path}")

    with tempfile.TemporaryDirectory() as temporary_directory_name:
        gdx_file_path = Path(temporary_directory_name) / GDX_FILE_NAME
        create_veda_example(gdx_file_path)

        for case_name, case in CASES.items():
            result = run_case(legacy_executable_path, case, gdx_file_path)
            if case.legacy_aborts:
                port = run_case(get_executable_path("gdx2veda"), case, gdx_file_path)
                problem = check_legacy_abort(result, port, case)
                if problem is not None:
                    print(f"{case_name}: {problem}", file=sys.stderr)
                    return 1
                result = port
            elif result[0] != case.return_code:
                print(
                    f"{case_name}: exit code {result[0]}, expected {case.return_code}",
                    file=sys.stderr,
                )
                return 1

            golden_directory_path = DIRECTORY_PATHS.output.gdx2veda / case_name
            shutil.rmtree(golden_directory_path, ignore_errors=True)
            golden_directory_path.mkdir(parents=True)
            files = {STDOUT_FILE_NAME: result[1], **result[2]}
            for path, content in files.items():
                golden_file_path = golden_directory_path / path
                golden_file_path.parent.mkdir(parents=True, exist_ok=True)
                golden_file_path.write_bytes(content)
            source = "port" if case.legacy_aborts else "legacy"
            print(f"{case_name} ({source}): {', '.join(sorted(files))}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
