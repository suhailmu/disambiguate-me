"""The same answers on every computer: 400 lists of invented people with spoilt names, as answered on the Mac that made the models."""

import gzip
import json
from pathlib import Path

import pytest

from disambiguate_me import MODEL, SECOND, Request, predict

LISTS = json.loads(gzip.decompress(Path(__file__).with_name("answers.json.gz").read_bytes()))


@pytest.mark.parametrize(("place", "model"), [(0, MODEL), (1, SECOND)], ids=["first", "second"])
def test_the_same_answers(place, model):
    widest = 0.0
    for item in LISTS:
        found = predict(Request.model_validate(item["request"]), model).confidences
        known = item["confidences"][place]
        assert found.keys() == known.keys()
        widest = max(widest, *(abs(found[k] - known[k]) for k in known))
    assert len(LISTS) == 400
    assert widest < 1e-9
