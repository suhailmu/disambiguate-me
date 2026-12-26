"""What a caller gets: the closest person, always, and two scores."""

import builtins
import warnings

import pytest

from disambiguate_me import SECOND, LongList, Option, Person, Request, predict


def ask(target, *names, **details):
    options = tuple(Option(id=n, name=n) for n in names)
    return Request(target=Person(name=target, **details), options=options)


@pytest.mark.parametrize("model", [None, SECOND])
def test_the_example_of_the_readme(model):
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
    answer = predict(request) if model is None else predict(request, model)
    assert answer.prediction == "2"
    if model is None:
        assert f"{answer.probability:.1%} {answer.confidence:.1%}" == "99.6% 99.1%"


def test_the_two_scores():
    answer = predict(ask("John Thornbury", "Joan Thornbury", "Thornbury, John", "J Thornbury"))
    assert answer.prediction == "Thornbury, John"
    assert sum(answer.probabilities.values()) == pytest.approx(1)
    assert sum(answer.confidences.values()) < 1
    assert answer.probability == max(answer.probabilities.values())
    assert answer.confidence == answer.confidences["Thornbury, John"] < answer.probability


def test_somebody_is_always_named_and_a_poor_fit_has_a_low_confidence():
    answer = predict(ask("John Thornbury", "Wei Holt"))
    assert answer.prediction == "Wei Holt"
    assert answer.probability == 1 and answer.confidence < 0.05


@pytest.mark.parametrize(
    ("target", "right", "wrong"),
    [
        ("Peggy Thornbury", "Margaret Thornbury", "Peter Thornbury"),
        ("Bill Tarver", "William Tarver", "Wilma Tarver"),
        ("THORNBURY JOHN A", "John Thornbury", "Joan Thornbury"),
        ("Jürgen Müller", "Juergen Mueller", "Jurgen Moller"),
    ],
)
def test_names_that_letters_alone_get_wrong(target, right, wrong):
    assert predict(ask(target, wrong, right)).prediction == right


def test_the_order_of_the_options_changes_nothing():
    names = ("John Thornbury", "Joan Thornbury", "J Thornbury", "John Thornberry")
    one, two = (predict(ask("Thornbury JA", *n)) for n in (names, names[::-1]))
    assert one.prediction == two.prediction
    assert one.confidences == pytest.approx(two.confidences)


def test_a_long_list_gets_a_warning_and_an_answer():
    names = [f"John Thornbury {k}" for k in range(101)]
    with pytest.warns(LongList):
        assert predict(ask("John Thornbury", *names)).prediction in names
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        predict(ask("John Thornbury", *names[:100]))


def test_other_scripts_if_the_caller_wants_it():
    pytest.importorskip("anyascii")
    answer = predict(ask("王伟", "Jun Wang", "Wei Wang"), latin=True)
    assert answer.prediction == "Wei Wang"


def test_without_the_small_package_it_says_what_to_install(monkeypatch):
    real = builtins.__import__

    def without(name, *rest, **more):
        if name == "anyascii":
            raise ImportError(name)
        return real(name, *rest, **more)

    monkeypatch.setattr(builtins, "__import__", without)
    with pytest.raises(ImportError, match=r"disambiguate-me\[latin\]"):
        predict(ask("王伟", "Wei Wang"), latin=True)
