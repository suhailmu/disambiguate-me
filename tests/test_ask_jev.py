"""The example for Jev, without a call: the question, the request and the two scores."""

import importlib.util
import json
from pathlib import Path

import pytest

FOLDER = Path(__file__).parents[1] / "jev"
SPEC = importlib.util.spec_from_file_location("ask_jev", FOLDER / "ask_jev.py")
jev = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(jev)
QUESTION = json.loads((FOLDER / "question.json").read_text("utf-8"))


def test_the_request_has_everybody_once_and_somebody_who_is_not_listed():
    request = jev.body(jev.TARGET, jev.OPTIONS, QUESTION)
    who = request["questions"]["who"]
    assert list(request["state"]["options"]) == ["option_1", "option_2", "option_3"]
    assert list(who["criteria"]) == ["option_1", "option_2", "option_3", jev.ELSE]
    assert "options.option_2" in who["criteria"]["option_2"]
    assert who["instructions"] == QUESTION["instructions"]


def test_the_two_scores():
    answers = {"who": {"probabilities": {"option_1": 0.2, "option_2": 0.6, jev.ELSE: 0.2}}}
    first, second = jev.two_scores(answers, 2)
    assert first == pytest.approx((0.25, 0.2))
    assert second == pytest.approx((0.75, 0.6))
