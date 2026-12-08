import os
from itertools import product
from pathlib import Path

from gams.transfer import Container, Parameter, Set, SpecialValues
from pandas import DataFrame

# Shaped like the results of a TIMES model: regions, processes, periods and
# time slices, with about a million activity records
REGIONS = [f"REG{number:02}" for number in range(1, 9)]
PROCESSES = [f"PRC{number:04}" for number in range(1, 601)]
PERIODS = [str(year) for year in range(2020, 2101, 5)]
TIME_SLICES = [
    f"{season}{daytime}"
    for season in ("WI", "SP", "SU", "FA")
    for daytime in ("D", "N", "P")
]


def value(index: int) -> float:
    return (index * 7919 % 100_000) / 100


def create_veda_large_example(file_path: Path) -> None:
    m = Container(system_directory=os.environ.get("GAMS_SYSTEM_DIRECTORY"))

    region = Set(
        m,
        "r",
        records=[(name, f"Region {name}") for name in REGIONS],
        description="regions",
    )
    process = Set(
        m,
        "p",
        records=[(name, f"Process {name}") for name in PROCESSES],
        description="processes",
    )
    period = Set(m, "t", records=PERIODS, description="periods")
    time_slice = Set(
        m,
        "s",
        records=[(name, f"Time slice {name}") for name in TIME_SLICES],
        description="time slices",
    )
    Set(
        m,
        "fossil",
        [process],
        records=PROCESSES[::3],
        description="fossil processes",
    )

    Parameter(
        m,
        "act",
        [region, process, period, time_slice],
        records=DataFrame(
            [
                (*key, value(index))
                for index, key in enumerate(
                    product(REGIONS, PROCESSES, PERIODS, TIME_SLICES)
                )
            ]
        ),
        description="activity",
    )
    Parameter(
        m,
        "cap",
        [region, process, period],
        records=DataFrame(
            [
                (*key, value(index))
                for index, key in enumerate(product(REGIONS, PROCESSES, PERIODS))
            ]
        ),
        description="capacity",
    )
    special_values = [SpecialValues.EPS, SpecialValues.NA, SpecialValues.POSINF]
    Parameter(
        m,
        "cost",
        [process, period],
        records=DataFrame(
            [
                (
                    *key,
                    special_values[index % 3] if index % 50 == 0 else value(index),
                )
                for index, key in enumerate(product(PROCESSES, PERIODS))
            ]
        ),
        description="cost",
    )

    m.write(file_path, eps_to_zero=False)
