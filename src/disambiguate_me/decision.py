"""Turns the points of every option into probabilities."""

from __future__ import annotations

import math
from collections.abc import Mapping

from .contract import Calibration


def _weigh(
    log_odds: Mapping[str, float], calibration: Calibration
) -> tuple[dict[str, float], dict[str, float], float]:
    """The log-weight and the probability of every option, and the probability of
    somebody who is not listed, whose log-weight is 0."""
    log_prior = math.log(calibration.option_prior_odds)
    if log_odds:
        log_prior -= calibration.crowding * math.log(len(log_odds))
    weights = {id: (log_prior + odds) / calibration.temperature for id, odds in log_odds.items()}
    # Subtracting the largest log-weight keeps exp() finite.
    shift = max(*weights.values(), 0.0)
    total = math.fsum([math.exp(-shift), *(math.exp(w - shift) for w in weights.values())])
    probability = {id: math.exp(w - shift) / total for id, w in weights.items()}
    return weights, probability, math.exp(-shift) / total


def probabilities(
    log_odds: Mapping[str, float], calibration: Calibration
) -> dict[str | None, float]:
    """For every option, and under None for somebody who is not listed. They add up to 1."""
    _, probability, none = _weigh(log_odds, calibration)
    return {**probability, None: none}


def among_listed(log_odds: Mapping[str, float], calibration: Calibration) -> dict[str, float]:
    """The probability of every option if the target is one of them. They add up to 1.

    Prior and crowding move all options alike, so only the temperature counts. Not computed from ``probabilities``: there two very
    poor options are both 0."""
    shift = max(log_odds.values())
    raised = {id: math.exp((x - shift) / calibration.temperature) for id, x in log_odds.items()}
    total = math.fsum(raised.values())
    return {id: x / total for id, x in raised.items()}
