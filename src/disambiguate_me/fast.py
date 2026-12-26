"""The compiled core. ``predict`` is the easy way in; this is for many people at once.

core = load()
target = core.prepare("Tamsin R. Thornbury")   # or a Person
options = [core.prepare("Thornbury TR")]
core.log_odds_of(target, options)              # one number for every option, above 0 speaks for a match
"""

from __future__ import annotations

from collections.abc import Iterable
from functools import cache
from pathlib import Path

from .disambiguate_cpp import Core

MODEL = Path(__file__).with_name("model.bin")
SECOND = MODEL.with_name("model-reader.bin")  # the same, with the text reader


@cache
def load(path: Path = MODEL) -> Core:
    return Core(path.read_bytes())


def matrix(core: Core, targets: Iterable, options: Iterable):
    """Log-odds of every target with every option, as a numpy array of 32-bit floats."""
    import numpy as np

    rows, columns = core.prepare_all(targets), core.prepare_all(options)
    values = np.frombuffer(core.matrix(rows, columns), np.float32)
    return values.reshape(len(rows), len(columns))
