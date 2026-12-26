# Which one is the same person? Made-up medical lists

9,948 lists with 39,872 options, all invented, with the answers. Each list has a target (a name, mostly with an address, an employer, a job or
the details of a paper) and up to 20 options. In three of four lists one option is the target, written in another way.

**Use it to test, not to train.** 1,997 lists are marked `practice`: use those to choose a setting. Give your scores on the rest (`test`).

**Always name the closest person, with a confidence.** There are two scores: how often the right person is on top (where that person is there and there is a choice),
and your mean confidence against how often you are right (all lists). If the right person is not in the list, a low confidence is the good answer.

```
python score.py lists.jsonl answers.jsonl
```

## A line of `lists.jsonl`

| Field | What it is |
|---|---|
| `target`, `options` | `name`, and where known `addresses`, `affiliations` (employer), `keywords` (job or topics), `coauthors` |
| `answer` | the `id` of the right option, or `null` when the right person is not in the list |
| `classes` | which kind of case this is, in seven ways |
| `part` | `practice` or `test` |
| `batch` | lists of one batch come from one call of the language model and are alike. Keep them together |

## How the lists were made

A language model that runs on one computer (Qwen 4 35B) invented the people. A program wrote the name of the right one in one of the planned ways and gave the
details: the same, written differently, moved, or missing. Addresses come from the language model and from three Python libraries (Faker, mimesis,
random-address). One written rule then judged every option. Where the rule and the plan did not agree, or a careful reader could not be sure, the
option or the list was left out. No matching program had a part in the answers.

## The classes

| What varies | Class | Lists |
|---|---|---|
| Right answer | there | 7,504 |
| Right answer | not in the list | 2,444 |
| Name of the right one | not in the list | 2,444 |
| Name of the right one | capitals | 465 |
| Name of the right one | first initial | 464 |
| Name of the right one | double surname | 462 |
| Name of the right one | same | 460 |
| Name of the right one | surname first | 460 |
| Name of the right one | Holt RJ | 459 |
| Name of the right one | with a degree | 458 |
| Name of the right one | goes by the middle name | 453 |
| Name of the right one | typing mistake | 452 |
| Name of the right one | two changes | 449 |
| Name of the right one | both initials | 447 |
| Name of the right one | middle name | 436 |
| Name of the right one | Jr. or Sr. | 426 |
| Name of the right one | nickname | 408 |
| Name of the right one | new surname | 404 |
| Name of the right one | accents | 401 |
| Name of the right one | one word or two | 400 |
| Hardest wrong person | no wrong person | 2,102 |
| Hardest wrong person | name fits, details differ | 1,164 |
| Hardest wrong person | same surname and first letter | 1,106 |
| Hardest wrong person | no similar name | 1,016 |
| Hardest wrong person | same surname | 997 |
| Hardest wrong person | same name, other middle name or Jr. | 963 |
| Hardest wrong person | same surname, name of the other sex | 735 |
| Hardest wrong person | same first name, similar surname | 699 |
| Hardest wrong person | same surname and first letter, same place | 609 |
| Hardest wrong person | same surname, same place | 557 |
| Kind of details | paper | 2,880 |
| Kind of details | practice | 2,753 |
| Kind of details | none | 2,260 |
| Kind of details | specialty | 2,055 |
| Details of the right one | not in the list | 2,444 |
| Details of the right one | no details | 1,693 |
| Details of the right one | word for word | 1,387 |
| Details of the right one | only one side has them | 1,321 |
| Details of the right one | written differently | 1,218 |
| Details of the right one | moved, one thing agrees | 1,023 |
| Details of the right one | only the state | 862 |
| Length of the list | 2 to 3 | 3,499 |
| Length of the list | 4 to 7 | 2,809 |
| Length of the list | 1 | 2,624 |
| Length of the list | 8 to 20 | 1,016 |
| Origin of the name, as asked for | mixed | 5,307 |
| Origin of the name, as asked for | South Asian | 835 |
| Origin of the name, as asked for | Middle Eastern or African | 802 |
| Origin of the name, as asked for | European | 788 |
| Origin of the name, as asked for | African American | 774 |
| Origin of the name, as asked for | East Asian | 732 |
| Origin of the name, as asked for | Hispanic | 710 |

## What to know before you use it

- **The people do not exist, but a name or an address can be that of somebody.** They came out of a program by chance.
- **Every class is here on purpose, far more often than in real life.** A score says what a system is good at, not how often it will be right on your data.
- **The origin of a name is what the language model was asked for.** It was not checked. "mixed" lists were made without such a request.
- **After a new surname the names say little.** That class is shown, but not counted in the total.
- **This is a repaired edition, made after the first scores were seen.** In the first one the right person was nearly always the only one with the job of the target.
  Now wrong people have that job too. In the papers wrong people share topics too, as often as in real papers, and the new workplace of an author who has moved is written like the others. The names, the answers and the classes stayed.
- **Something is left of it.** A person with a fitting name cannot have the same job, or there would be two right answers. A job may not suit its employer.
- **`id` and `batch` are for sorting only.** Do not give them to a program that learns.
- **The answers follow one written rule**, with a public and an own list of short names. They were not checked person by person.
- **The options alone tell a little.** A program that never saw the target, trained on the practice part, found the right person in 38.6% of the lists, against 26.6% by guessing.
