import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

from ..common import DIRECTORY_PATHS, ExecutableName, get_executable_path


def warn_unless_release_build() -> None:
    """The C++ tools are only comparable with the Delphi tools in a Release build."""
    cache_path = DIRECTORY_PATHS.build / "CMakeCache.txt"
    if not cache_path.is_file():
        return
    match = re.search(
        r"^CMAKE_BUILD_TYPE:STRING=(.*)$", cache_path.read_text(), re.MULTILINE
    )
    build_type = match.group(1) if match is not None else ""
    if build_type != "Release":
        print(
            f"Warning: {DIRECTORY_PATHS.build} is not a Release build "
            f"(CMAKE_BUILD_TYPE={build_type!r}), so the C++ timings are too slow. "
            "Configure it with -DCMAKE_BUILD_TYPE=Release.\n",
            file=sys.stderr,
        )


def benchmark_executable(
    executable_name: ExecutableName,
    command: list[str | Path],
    working_directory: Path | None = None,
    result_name: str | None = None,
) -> None:
    executable_path = get_executable_path(executable_name)
    # hyperfine splits a command like a POSIX shell, so quote each word: a
    # backslash in a Windows path would escape the next character otherwise
    command_as_strings = [shlex.quote(str(element)) for element in command]
    result_path = DIRECTORY_PATHS.results / f"{result_name or executable_name}.md"

    full_command = [
        "hyperfine",
        "--shell=none",
        "--warmup",
        "5",
        "--ignore-failure",
        "--export-markdown",
        str(result_path),
        "--command-name",
        f"{executable_name} (C++)",
        " ".join([shlex.quote(str(executable_path)), *command_as_strings]),
        "--command-name",
        f"{executable_name} (Delphi)",
        " ".join([executable_name, *command_as_strings]),
    ]
    print(f"{' '.join(full_command)}\n")

    os.makedirs(DIRECTORY_PATHS.results, exist_ok=True)
    subprocess.run(full_command, check=True, cwd=working_directory)
