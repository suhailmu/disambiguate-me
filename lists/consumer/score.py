"""Marks for your answers. It needs nothing but Python 3.9 or newer.

    python score.py lists.jsonl answers.jsonl          the test part
    python score.py lists.jsonl answers.jsonl all      practice and test together

One line of answers.jsonl for each list, with the id of the closest person. Always name one, with a low confidence if the right person seems not to be there:

    {"id": "3f2a...", "answer": "3f2a...-1", "confidence": 0.93}

Two scores:

* On top: how often you name the right person, in the lists where that person is there and there are two options or more.
* Honest confidence: your mean confidence against the share of right names, in all lists. In a list without the right person every name is
  wrong. "confidence" is optional.

A list without an answer counts as wrong. The lists of one batch come from one call of the language model and are alike, so the 95% interval
draws whole batches. The class "new surname" is shown, but it is not in the scores of all lists.
"""

import json
import random
import sys

NOT_COUNTED = "new surname"


def is_right(item, answer):
    return float(answer.get("answer") == item["truth"])


def a_choice(item):
    return item["truth"] is not None and len(item["request"]["options"]) > 1


def marks(lists, answers):
    """The two scores for all lists, and the first one for every class."""
    known = {i["id"]: {o["id"] for o in i["request"]["options"]} for i in lists}
    for name, given in answers.items():
        if name not in known:
            raise ValueError(f"there is no list {name}")
        if given.get("answer") is None:
            raise ValueError(
                f"list {name}: name the closest person, with a low confidence if the right person seems not to be there"
            )
        if given["answer"] not in known[name]:
            raise ValueError(f"list {name} has no option {given['answer']}")
    right = {i["id"]: is_right(i, answers[i["id"]]) if i["id"] in answers else 0.0 for i in lists}
    counted = [i for i in lists if i["classes"].get("name change") != NOT_COUNTED]
    choice = [i for i in lists if a_choice(i)]
    main = [i for i in counted if a_choice(i)]
    out = {"all": {**_share(main, right), "interval": _interval(main, right)}}
    said = [i for i in counted if answers.get(i["id"], {}).get("confidence") is not None]
    if said:
        out["all"]["says"] = sum(answers[i["id"]]["confidence"] for i in said) / len(said)
        out["all"]["is right"] = sum(right[i["id"]] for i in said) / len(said)
    out["missing"] = sum(i["id"] not in answers for i in lists)
    for field in lists[0]["classes"]:
        for name in dict.fromkeys(i["classes"][field] for i in choice):
            out[f"{field}: {name}"] = _share(
                [i for i in choice if i["classes"][field] == name], right
            )
    return out


def _share(items, right):
    return {"lists": len(items), "on top": sum(right[i["id"]] for i in items) / max(1, len(items))}


def _interval(items, right, draws=1000):
    batches = {}
    for i in items:
        batches.setdefault(i["batch"], []).append(right[i["id"]])
    groups = [(sum(v), len(v)) for v in batches.values()]
    rng, means = random.Random(0), []
    for _ in range(draws):
        drawn = rng.choices(groups, k=len(groups))
        means.append(sum(s for s, _ in drawn) / sum(n for _, n in drawn))
    means.sort()
    return [means[round(0.025 * draws)], means[round(0.975 * draws) - 1]]


def read(path):
    with open(path, encoding="utf-8") as file:
        return [json.loads(line) for line in file if line.strip()]


def main(lists, answers, part="test"):
    rows = [
        {**r, "truth": r["answer"], "request": {"options": r["options"]}}
        for r in read(lists)
        if part == "all" or r["part"] == part
    ]
    names = {r["id"] for r in rows}
    found = marks(rows, {a["id"]: a for a in read(answers) if part == "all" or a["id"] in names})
    every = found.pop("all")
    low, high = every["interval"]
    print(
        f"{every['lists']:,} lists with a choice: the right person is on top in {every['on top']:.1%}, 95% interval {low:.1%} to {high:.1%}"
    )
    if "says" in every:
        print(
            f"all lists: your confidence is {every['says']:.1%} on average, and you are right in {every['is right']:.1%}"
        )
    if missing := found.pop("missing"):
        print(f"{missing:,} lists have no answer and count as wrong")
    for name, row in found.items():
        print(f"  {name:70s}{row['lists']:7,} lists {row['on top']:7.1%}")


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    main(*sys.argv[1:])
