import os
import shutil
import sys
import tempfile
from pathlib import Path

from ..common import DIRECTORY_PATHS, ExecutableName
from ..examples.full_example import create_full_example
from ..examples.small_example import create_small_example
from ..examples.veda_example import create_veda_example
from ..examples.veda_large_example import create_veda_large_example
from .common import benchmark_executable, warn_unless_release_build

FILE_NAMES = [
    "small_example",
    "full_example",
    "diff_file",
    "merge_file",
]
FILE_PATHS = {
    file_name: DIRECTORY_PATHS.examples / f"{file_name}.gdx" for file_name in FILE_NAMES
}

BENCHMARKS_DIRECTORY_PATH = Path(__file__).resolve().parent


def benchmark_gdx2veda(working_directory: Path) -> None:
    """Benchmarks gdx2veda in a directory of its own, since it writes its files there."""
    create_veda_example(working_directory / "veda_example.gdx")
    shutil.copy(DIRECTORY_PATHS.examples / "vdd" / "full.vdd", working_directory)
    benchmark_executable(
        "gdx2veda", ["veda_example", "full.vdd"], working_directory=working_directory
    )
    print("\n")

    create_veda_large_example(working_directory / "veda_large.gdx")
    shutil.copy(BENCHMARKS_DIRECTORY_PATH / "veda_large.vdd", working_directory)
    benchmark_executable(
        "gdx2veda",
        ["veda_large", "veda_large.vdd"],
        working_directory=working_directory,
        result_name="gdx2veda_large",
    )


def main() -> int:
    warn_unless_release_build()
    create_small_example(FILE_PATHS["small_example"])
    create_full_example(FILE_PATHS["full_example"])

    commands: dict[ExecutableName, list[str | Path]] = {
        "gdxdump": [
            FILE_PATHS["full_example"],
        ],
        "gdxdiff": [
            FILE_PATHS["small_example"],
            FILE_PATHS["full_example"],
            FILE_PATHS["diff_file"],
        ],
        "gdxmerge": [
            FILE_PATHS["small_example"],
            FILE_PATHS["full_example"],
            f"Output={FILE_PATHS['merge_file']}",
        ],
    }
    for executable_name, command in commands.items():
        benchmark_executable(executable_name, command)
        print("\n")

    with tempfile.TemporaryDirectory() as working_directory_name:
        benchmark_gdx2veda(Path(working_directory_name))

    for file_path in FILE_PATHS.values():
        os.remove(file_path)

    return 0


if __name__ == "__main__":
    sys.exit(main())
