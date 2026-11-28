import os
from pathlib import Path

from gams.transfer import (  # type: ignore
    Container,
    Equation,
    Parameter,
    Set,
    SpecialValues,
    Variable,
)
from pandas import DataFrame

# More than 96 years, so that UEL numbers reach the byte values of lowercase
# letters. The legacy gdx2veda sorts tuples by comparing the bytes of their UEL
# numbers case-insensitively, which these numbers exercise.
YEARS = [str(year) for year in range(2000, 2121)]


def create_veda_example(file_path: Path) -> None:
    m = Container(system_directory=os.environ.get("GAMS_SYSTEM_DIRECTORY"))

    Set(
        m,
        "scenario",
        records=[
            ("base", "Base scenario"),
            ("veda_example", "Scenario named after the GDX file"),
        ],
        description="scenarios",
    )
    region = Set(
        m,
        "r",
        records=[("north", "Northern region"), ("south", ""), ("east", "Eastern")],
        description="regions",
    )
    process = Set(
        m,
        "p",
        records=[
            ("wind", "Wind turbines"),
            ("coal", "Coal plant"),
            ("gas", ""),
            ("solar", 'Solar "PV" panels'),
        ],
        description="processes",
    )
    commodity = Set(
        m,
        "c",
        records=[("elc", "Electricity"), ("co2", "CO2 emissions"), ("ngas", "")],
        description="commodities",
    )
    period = Set(m, "t", records=["2030", "2020", "2025"], description="periods")
    year = Set(m, "y", records=YEARS, description="")
    season = Set(
        m,
        "s",
        records=[("summer", "Summer"), ("winter", "Winter")],
        description="seasons",
    )
    daytime = Set(
        m,
        "d",
        records=[("day", "Daytime"), ("night", "")],
        description="time of day",
    )
    Set(
        m,
        "sd",
        [season, daytime],
        records=[
            ("summer", "day", "Summer day"),
            ("summer", "night", ""),
            ("winter", "day", "Winter day"),
        ],
        description="time slices",
    )
    Set(
        m,
        "fossil",
        [process],
        records=[("gas", ""), ("coal", "")],
        description="fossil processes",
    )
    Set(m, "renew", [process], records=["wind", "solar"])
    Set(m, "summer", [season], records=["summer"], description="summer only")
    Set(
        m,
        "rp",
        [region, process],
        records=[
            ("north", "wind", "Wind in the north"),
            ("north", "coal", ""),
            ("south", "solar", "Solar in the south"),
            ("east", "gas", "Gas in the east"),
        ],
        description="processes per region",
    )
    Set(
        m,
        "pr",
        [process, region],
        records=[("coal", "south", "Coal in the south"), ("wind", "east", "")],
        description="regions per process",
    )
    Set(
        m,
        "attr",
        records=[
            ("CAP", "Installed capacity"),
            ("ACT", "Activity"),
            ("COST", "Cost"),
        ],
        description="attributes",
    )
    Set(
        m,
        "pc",
        [process, commodity],
        records=[("coal", "co2", "Coal emissions"), ("gas", "elc", "")],
        description="process commodities",
    )
    Set(m, "notext", records=["a", "b"])
    Set(
        m,
        "milestone",
        [year],
        records=[YEARS[index] for index in range(len(YEARS) - 1, -1, -7)],
        description="milestone years",
    )

    Parameter(
        m,
        "cap",
        [region, process, period],
        records=DataFrame(
            [
                ("north", "wind", "2020", 10.5),
                ("north", "wind", "2030", 0),
                ("north", "coal", "2020", SpecialValues.EPS),
                ("south", "solar", "2025", SpecialValues.NA),
                ("south", "gas", "2030", SpecialValues.POSINF),
                ("east", "gas", "2020", SpecialValues.NEGINF),
                ("east", "coal", "2025", SpecialValues.UNDEF),
                ("east", "wind", "2030", 1.234567890123e-5),
            ]
        ),
        description="capacity",
    )
    Parameter(
        m,
        "cost",
        [process],
        records=DataFrame([("wind", 3.0), ("coal", 1e20), ("solar", -0.5)]),
        description="cost",
    )
    Parameter(
        m,
        "flow",
        [region, process, commodity, season, daytime],
        records=DataFrame(
            [
                ("north", "coal", "elc", "summer", "day", 1),
                ("north", "coal", "co2", "winter", "night", 2),
                ("south", "gas", "elc", "summer", "night", 3),
                ("east", "wind", "elc", "winter", "day", 4),
            ]
        ),
        description="flows",
    )
    Parameter(
        m,
        "growth",
        [region, year],
        records=DataFrame(
            [
                (region_name, year_name, 1 + index / 100)
                for index, year_name in enumerate(reversed(YEARS))
                for region_name in ["south", "north"]
                if index % 3 != 1
            ]
        ),
        description="growth per year",
    )
    Parameter(m, "rate", records=0.05, description="discount rate")

    Variable(
        m,
        "act",
        "positive",
        [region, process, period],
        records=DataFrame(
            [
                ("north", "wind", "2020", 5.0, 0.0, 0.0, 10.0, 1.0),
                ("north", "coal", "2030", 0.0, 2.5, 0.0, SpecialValues.POSINF, 1.0),
                ("east", "gas", "2025", 7.5, SpecialValues.EPS, 1.0, 9.0, 2.0),
            ],
            columns=["r", "p", "t", "level", "marginal", "lower", "upper", "scale"],
        ),
        description="activity",
    )
    Variable(m, "z", "free", records=DataFrame([(42.0,)], columns=["level"]))
    Equation(
        m,
        "bal",
        "geq",
        [region, commodity, period],
        records=DataFrame(
            [
                ("north", "elc", "2020", 1.0, 0.25, 1.0, SpecialValues.POSINF, 1.0),
                ("south", "co2", "2025", 0.0, SpecialValues.EPS, 0.0, 0.0, 1.0),
            ],
            columns=["r", "c", "t", "level", "marginal", "lower", "upper", "scale"],
        ),
        description="balance",
    )
    # A name longer than the columns of the symbol table and the dump file
    Parameter(
        m,
        "capacity_by_region_process",
        [region, process],
        records=DataFrame([("north", "wind", 1.5), ("south", "gas", 2.5)]),
        description="symbol with a long name",
    )

    m.write(file_path, eps_to_zero=False)  # pyright: ignore
