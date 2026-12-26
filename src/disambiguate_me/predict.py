"""The whole model in one call: a target and its options in, a prediction and its two scores out."""

from __future__ import annotations

import warnings
from collections.abc import Mapping
from pathlib import Path

from pydantic import BaseModel, ConfigDict

from .contract import Calibration, Request
from .decision import among_listed, probabilities
from .fast import MODEL, SECOND, load
from .latin import in_latin

__all__ = ["MODEL", "SECOND", "LongList", "Prediction", "predict"]

MANY = 100  # options; more than this gets a warning and an answer


class LongList(UserWarning):
    """More than 100 options. To turn it off: ``warnings.filterwarnings("ignore", category=LongList)``."""


class Prediction(BaseModel):
    """The closest person, always, and two scores. Show them together:

    * ``probability``: how likely it is this one, if the target is in the list. Over all options it adds up to 1.
    * ``confidence``: how likely the named person really is the target. It also counts the chance that the target is not in the list.

    The probability compares only the listed people. It is always 100% with one option and can be high even when the target is not there. The
    confidence is made to be low then, but it is an estimate too: somebody else with the same name and no other details can get a high one.
    confidence = probability x the estimated chance that the target is in the list.

    Send look-alikes only, as a name search gives them. The confidence falls with the length of the list, so strangers lower it for no good reason.
    Above 100 options there is a warning, and still an answer: there is no limit.

    The model does not say what to do with it: whether 88% is enough is for the caller to decide."""

    model_config = ConfigDict(frozen=True)

    prediction: str
    probability: float
    confidence: float
    probabilities: Mapping[str, float]
    confidences: Mapping[str, float]


def predict(
    request: Request, model: Path = MODEL, *, latin: bool = False, basic_latin: bool = False
) -> Prediction:
    """With the compiled core. ``model`` is MODEL, or SECOND for the one that also reads places and topics.

    ``latin``: turn names in other scripts into plain Latin letters first, 王伟 into "Wang, Wei". Off unless asked for. Accents are
    understood without it. ``basic_latin``: also without accents and umlauts, "Müller" into "Muller". Then the model no longer knows that it is
    also "Mueller", so take it only if you need the letters of English. Both need ``pip install "disambiguate-me[latin]"``; their limits are in ``latin.py``."""
    _warn_if_long(request)
    request = _turned(request, latin, basic_latin)
    core = load(model)
    options = [core.prepare(option) for option in request.options]
    log_odds = core.log_odds_of(core.prepare(request.target), options)
    fitted = Calibration(
        option_prior_odds=core.option_prior_odds,
        temperature=core.temperature,
        crowding=core.crowding,
    )
    return _prediction(dict(zip((o.id for o in request.options), log_odds, strict=True)), fitted)


def _warn_if_long(request: Request) -> None:
    if (n := len(request.options)) > MANY:
        warnings.warn(
            f"{n} options: the confidence gets lower the longer the list is, also when the prediction is right. "
            f"Send the closest {MANY} or fewer.",
            LongList,
            stacklevel=3,  # the line that called predict
        )


def _turned(request: Request, latin: bool, basic_latin: bool) -> Request:
    return in_latin(request, basic=basic_latin) if latin or basic_latin else request


def _prediction(log_odds: Mapping[str, float], calibration: Calibration) -> Prediction:
    listed, sure = among_listed(log_odds, calibration), probabilities(log_odds, calibration)
    del sure[None]  # the chance that it is somebody else: the caller sees it as a low confidence
    best = max(listed, key=lambda id: (listed[id], id))  # equal options: not by their order
    return Prediction(
        prediction=best,
        probability=listed[best],
        confidence=sure[best],
        probabilities=listed,
        confidences=sure,
    )
