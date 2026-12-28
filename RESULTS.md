# Results

Measured in December 2026. The question is always the same: how often is the right person first? Only lists with the right person
and at least two options count, and options with equal scores share the point. The numbers in brackets are 95% intervals.

## Real people

| | Voters, ten years apart (7,903 lists) | Voters with common names (4,018) | Authors of medical papers (20,553) | US clinicians (800) |
|---|---|---|---|---|
| **Disambiguate Me** | **97.3%** [97.0, 97.7] | **94.4%** [93.7, 95.1] | **88.4%** [87.3, 89.5] | **98.4%** [97.5, 99.2] |
| Second model, with the text reader | 97.4% [97.0, 97.7] | not listed | 89.5% [88.5, 90.6] | 98.6% [97.7, 99.3] |
| Jaro-Winkler on every field, trained | not tested | not tested | 83.9% [83.0, 84.9] | 95.1% [93.6, 96.5] |
| Jaro-Winkler on the name | 91.8% [91.3, 92.4] | 84.5% [83.5, 85.5] | 62.1% [59.7, 64.6] | 78.1% [75.3, 81.0] |

- **Voters:** public records of North Carolina. The target is a person's record of 1 January 2016, and the right answer is the record of 1 January 2026.
  The others have the same surname and first letter, or live at the old address.
- **Authors and clinicians:** from the same sources as the training lists, but without the people that the training lists look for.
- **A last check, 28 December 2026.** The model was trained again without a group of authors whose lists had never been scored, and then tested on them once, with the rules written down
  before. Right person first in 19,830 lists: 88.5% [87.3, 89.7], against 83.8% [82.9, 84.8] for Jaro-Winkler on every field, trained on the same lists. Over all 60,000 lists, also those
  without the right person, the confidence was 65.5% on average and the named person was right in 66.2%.
- **Is the confidence honest?** For the voters it was 78.2% on average, and the named person was right in 78.3% of all lists, including those without the right person.

## Invented people

| | Consumers (4,387 lists) | Medicine (4,054 lists) |
|---|---|---|
| **Disambiguate Me** | **97.5%** [97.0, 97.9] | **98.3%** [97.9, 98.7] |
| Second model, with the text reader | 97.6% [97.1, 98.0] | 98.3% [97.9, 98.7] |
| Jaro-Winkler on the name | 82.5% [81.3, 83.6] | 82.2% [81.1, 83.4] |

A language model invented the people, and a program wrote their names in 15 to 17 ways. The lists were repaired
after scores had been seen, and their nicknames come from a public list that the model also has. Without that list it had 97.1% and 97.9%.

## S2AND, a public test for author names

All papers of one author must be put together ([paper](https://arxiv.org/abs/2103.07534)). B-cubed F1, mean of four datasets: Disambiguate Me 0.927, the second model
0.914, Jaro-Winkler 0.776 on every field and 0.749 on the name. The paper reports 0.945 for its own model, which also reads abstracts and references.

## Jev, a decision model

Jev 1.16 (TypeSafe, 16 December 2026) saw the same lists with the same details. Neither model clearly put the right person first more often.

| | Lists | Disambiguate Me | Jev 1.16 |
|---|---|---|---|
| Invented consumers | 1,300 | 97.8% | 98.2% |
| Invented people in medicine | 1,300 | 98.4% | 98.4% |
| Authors of medical papers | 800 | 89.9% | 90.7% |
| US clinicians | 800 | 98.4% | 97.9% |

Four of the 800 author lists look for a person from the training lists. Without them: 90.1% and 90.8%.

**The scores.** For the invented people there were also 300 lists of each kind without the right person. The Brier mark rewards the right answer and an honest confidence together (1 is perfect).

| | Lists | Disambiguate Me | Jev 1.16 | |
|---|---|---|---|---|
| Brier mark, consumers | 1,600 | 0.927 | 0.940 | Jev is better |
| Brier mark, medicine | 1,600 | 0.943 | 0.950 | too close to call |
| Confidence in a wrong person when the right one is missing, consumers | 300 | 17.5% | 29.6% | lower is better |
| The same, medicine | 300 | 15.0% | 24.0% | lower is better |

Jev is surer in general: also where it is right.

**The question** is in [jev/question.json](jev/question.json). The first table was made with other words for its last answer, the second table with the words in the file. On 3,200 lists that
made no clear difference (98.2% and 98.1% for consumers, 98.4% and 98.3% for medicine). We also let DSPy write five longer questions. On other invented lists none was better than this one, and two were clearly worse.

## Speed and size

On one core of a Mac with an M5 Max chip: a million lists with 4.3 people each took 66 seconds. The first answer comes after 0.06 seconds, and the program uses 83 MB of memory.
The model file has 23 MB, that of the second model 33 MB.

## Limits

- It was not tested on patient records.
- A voter with a common name who took another surname was first in only 46% of 138 lists.
- For voters with a common name and only a town, the confidence was 6 points too high.
- Lists of authors who work in East Asia are more difficult.
- The lists of real people were built from records, and some doubtful cases were left out. Real search results can be more difficult.
- Two people with the same common name and no other details cannot be told apart, and the confidence can still be high.
