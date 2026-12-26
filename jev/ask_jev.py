"""Ask Jev, a decision model by TypeSafe, which option is the same person as the target.

    export OPENROUTER_API_KEY=...
    python jev/ask_jev.py

It sends the target and the options to OpenRouter, which passes them on to TypeSafe. The people below are invented. Do not send
real people unless you may. The question is in ``question.json``. One call has the whole list, so the details are paid only once.
"""

from __future__ import annotations

import json
import os
import urllib.request
from pathlib import Path

URL, MODEL = "https://openrouter.ai/api/alpha/decisions", "typesafe/jev-1.16"
ELSE = "somebody_else"

TARGET = {"name": "Erica J. Smith", "addresses": ["Dayton, OH"], "keywords": ["Cardiology"]}
OPTIONS = [
    {"name": "Eric Smith", "addresses": ["Dayton, OH"], "keywords": ["Podiatry"]},
    {"name": "Smith EJ", "addresses": ["40 N Main St, Dayton, OH 45402"], "keywords": ["Cardiology"]},
    {"name": "Erica Smithson", "addresses": ["Tampa, FL"]},
]  # fmt: skip


def body(target: dict, options: list[dict], question: dict, model: str = MODEL) -> dict:
    """The request. Fields: name, addresses, affiliations, keywords, coauthors. Only the name is required."""
    keys = [f"option_{n + 1}" for n in range(len(options))]
    bare = [{k: v for k, v in o.items() if k != "id"} for o in options]
    criteria = {k: question["option"].replace("{key}", k) for k in keys}
    if ELSE in question:
        criteria[ELSE] = question[ELSE]
    questions = {"who": {"type": "choice", "instructions": question["instructions"], "criteria": criteria}}  # fmt: skip
    if "listed" in question:
        questions["listed"] = {"type": "noul", "instructions": question["listed"]}
    return {"model": model, "state": {"target": target, "options": dict(zip(keys, bare, strict=True))}, "questions": questions}  # fmt: skip


def two_scores(answers: dict, n: int) -> list[tuple[float, float]]:
    """For every option: the probability among the listed people, and the confidence, which also counts somebody who is not listed."""
    found = answers["who"]["probabilities"]
    each = [float(found.get(f"option_{i + 1}", 0)) for i in range(n)]
    total = sum(each)
    among = [p / total for p in each] if total else [1 / n] * n
    listed = float(answers["listed"]["noul"]) if "listed" in answers else min(total, 1.0)
    return [(p, p * listed) for p in among]


def ask(request: dict) -> dict:
    headers = {"Authorization": f"Bearer {os.environ['OPENROUTER_API_KEY']}", "Content-Type": "application/json"}  # fmt: skip
    with urllib.request.urlopen(urllib.request.Request(URL, json.dumps(request).encode(), headers), timeout=60) as reply:  # fmt: skip
        return json.load(reply)


if __name__ == "__main__":
    question = json.loads(Path(__file__).with_name("question.json").read_text("utf-8"))
    reply = ask(body(TARGET, OPTIONS, question))
    print("probability  confidence")
    for option, (probability, confidence) in zip(OPTIONS, two_scores(reply["answers"], len(OPTIONS)), strict=True):  # fmt: skip
        print(f"{probability:11.1%}{confidence:12.1%}  {option['name']}")
