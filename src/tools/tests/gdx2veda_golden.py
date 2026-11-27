"""Writes the golden files of the gdx2veda tests.

Runs the legacy Delphi gdx2veda of a GAMS installation on every case in
tests/gdx2veda.py and stores its stdout and output files in
output/gdx2veda/<case>. The legacy gdx2veda is taken from
GAMS_SYSTEM_DIRECTORY, or else from PATH:

    UV_PROJECT_ENVIRONMENT=$PWD/.venv uv run --no-dev --directory src/tools \\
      -m tests.gdx2veda_golden
"""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from .common import DIRECTORY_PATHS, RUNNING_ON_WINDOWS
from .examples.veda_example import create_veda_example
from .gdx2veda import (
    CASES,
    GDX_FILE_NAME,
    STDOUT_FILE_NAME,
    prepare_inputs,
    read_output_files,
)


def find_legacy_gdx2veda() -> Path | None:
    executable_name = "gdx2veda.exe" if RUNNING_ON_WINDOWS else "gdx2veda"
    system_directory = os.environ.get("GAMS_SYSTEM_DIRECTORY")
    if system_directory is not None:
        executable_path = Path(system_directory) / executable_name
        return executable_path if executable_path.is_file() else None
    executable = shutil.which(executable_name)
    return Path(executable) if executable is not None else None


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
            golden_directory_path = DIRECTORY_PATHS.output.gdx2veda / case_name
            shutil.rmtree(golden_directory_path, ignore_errors=True)
            golden_directory_path.mkdir(parents=True)

            with tempfile.TemporaryDirectory() as working_directory_name:
                working_directory = Path(working_directory_name)
                input_file_names = prepare_inputs(working_directory, gdx_file_path)
                output = subprocess.run(
                    [str(legacy_executable_path), *case.arguments],
                    capture_output=True,
                    text=True,
                    cwd=working_directory,
                )
                output_files = read_output_files(working_directory, input_file_names)

            if output.returncode != case.return_code:
                print(
                    f"{case_name}: exit code {output.returncode}, "
                    f"expected {case.return_code}",
                    file=sys.stderr,
                )
                return 1

            files = {STDOUT_FILE_NAME: output.stdout, **output_files}
            for file_name, content in files.items():
                (golden_directory_path / file_name).write_text(
                    content, encoding="latin-1", newline="\n"
                )
            print(f"{case_name}: {', '.join(sorted(files))}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
