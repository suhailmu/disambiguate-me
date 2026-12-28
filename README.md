# Disambiguate Me

A machine learning model to find the right person among similar names. You give it a target and a list of options. It names
the closest person and says how sure it is. It runs on your own computer, so the names never leave it.

```
pip install disambiguate-me
```

```python
from disambiguate_me import Option, Person, Request, predict

request = Request(
    target=Person(
        name="Wei Chen",
        affiliations=["Department of Cardiology, Emory University, Atlanta, GA, USA"],
        keywords=["Heart Failure", "Echocardiography"],
        coauthors=["Nora Feld", "Amit Rao"],
    ),
    options=[
        Option(id="1", name="W Chen", affiliations=["Zhejiang University, Hangzhou, China"]),
        Option(id="2", name="Chen W", affiliations=["Emory University School of Medicine"]),
        Option(id="3", name="Wei Cheng", affiliations=["Emory University, Atlanta"]),
    ],
)
answer = predict(request)
print(answer.prediction, f"{answer.probability:.1%}", f"{answer.confidence:.1%}")
# 2 99.6% 99.1%
```

## Two scores

- **Probability** compares only the people in the list. It adds up to 100%.
- **Confidence** also counts the chance that the right person is not in the list. Look at this one before you trust an answer.

The model always names the closest person. If the right person is not in the list, the confidence is low. It does not say which confidence is high enough,
because that depends on the cost of an error. `answer.probabilities` and `answer.confidences` have both scores for every option.

## What to put in

Only the name is required. Every detail helps.

| Field | What belongs there |
|---|---|
| `name` | The name as you have it: `Holt, Ada B`, `HOLT AB` and `Ada Holt` all work |
| `addresses` | A street address, or only a town or a state |
| `affiliations` | Employers or institutions. For papers, paste the whole affiliation and do not shorten it |
| `keywords` | Topics, MeSH headings or a job title, one entry for each |
| `coauthors` | One entry for each person |
| `email_domain` | The part behind the @ |

- Send people with similar names, as a name search gives them. Above 100 options there is a warning, because the confidence falls as the list grows.
- `predict(request, SECOND)` uses a second model that also reads the text of places and topics. It is a little better on authors of papers and takes twice as long.
- `predict(request, latin=True)` turns names in other scripts into Latin letters first. It needs `pip install "disambiguate-me[latin]"`.

## How good it is

How often the right person is first, in lists with the right person and at least one other. All tests and their limits are in [RESULTS.md](https://github.com/suhailmu/disambiguate-me/blob/main/RESULTS.md).

| Test | Lists | Disambiguate Me | Jaro-Winkler on the name | Jaro-Winkler on all fields, trained |
|---|---|---|---|---|
| Voters, ten years apart | 7,903 | **97.3%** | 91.8% | not tested |
| Voters with common names | 4,018 | **94.4%** | 84.5% | not tested |
| Invented consumers | 4,387 | **97.5%** | 82.5% | not tested |
| Invented people in medicine | 4,054 | **98.3%** | 82.2% | not tested |
| Authors of medical papers | 20,553 | **88.4%** | 62.1% | 83.9% |
| US clinicians | 800 | **98.4%** | 78.1% | 95.1% |

It was not tested on patient records. Test it on your own data before you rely on it.

## Two lists to test with

[lists/consumer](https://github.com/suhailmu/disambiguate-me/tree/main/lists/consumer) has 10,052 invented lists and [lists/medical](https://github.com/suhailmu/disambiguate-me/tree/main/lists/medical) has 9,948, with the answers and a small scorer. You can test
any program with them. Each folder has a page that says how the lists were made and what their limits are.

## Asking Jev instead

[Jev](https://typesafe.ai) by TypeSafe is a decision model. In our tests neither model clearly put the right person first more often. If your data may leave your computer, [jev/ask_jev.py](https://github.com/suhailmu/disambiguate-me/blob/main/jev/ask_jev.py)
sends one list to Jev through OpenRouter and prints the same two scores. The tested question is in [jev/question.json](https://github.com/suhailmu/disambiguate-me/blob/main/jev/question.json). The people in the example are invented.

```
export OPENROUTER_API_KEY=...
python jev/ask_jev.py
```

## How it works

The model compares the target with each option on 99 facts, for example whether one first name is a short form of the other, how
rare the surname is, or whether the street is the same. 1,000 small decision trees (gradient boosting) turn the facts into points, and
the points become the two scores. It learned from about 2.3 million lists with known answers, made from PubMed and from public records
of US clinicians. The core is in C++. It needs no graphics card and no network.

## License

Apache License 2.0. The sources of the data are in [NOTICE](https://github.com/suhailmu/disambiguate-me/blob/main/NOTICE), and the licenses of other projects' parts in [THIRD_PARTY.md](https://github.com/suhailmu/disambiguate-me/blob/main/THIRD_PARTY.md).
