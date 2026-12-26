"""What goes in: a target person, and the options that it could be. Only the names are required."""

from __future__ import annotations

from typing import Annotated

from pydantic import (
    AfterValidator,
    AliasChoices,
    BaseModel,
    BeforeValidator,
    ConfigDict,
    Field,
    StringConstraints,
    field_validator,
)

Text = Annotated[str, StringConstraints(strip_whitespace=True, min_length=1)]
Probability = Annotated[float, Field(ge=0.0, le=1.0)]


def _domain_only(value: str) -> str:
    if "@" in value:
        raise ValueError("give the e-mail domain only; a full address is an identifier")
    return value.lower()


class _Frozen(BaseModel):
    # extra="forbid" is deliberate: an ORCID, an NPI or a misspelt field must raise, not be ignored.
    model_config = ConfigDict(frozen=True, extra="forbid")


class Place(_Frozen):
    """An affiliation or address as written, with the years it was seen. Years may be unknown.

    Years live here and not on the person, or "Northgate, then Vellmar" and the reverse would look
    the same and a recent conflict could not be told from an old one.
    """

    text: Text
    years: tuple[int, ...] = ()


# Callers without years may pass plain text.
PlaceLike = Annotated[Place, BeforeValidator(lambda v: {"text": v} if isinstance(v, str) else v)]


class Person(_Frozen):
    """A name and whatever else the caller has. Every field except ``name`` may be missing."""

    name: Text
    affiliations: tuple[PlaceLike, ...] = ()
    addresses: tuple[PlaceLike, ...] = ()
    email_domain: Annotated[Text, AfterValidator(_domain_only)] | None = None
    coauthors: tuple[Text, ...] = ()
    keywords: Annotated[
        tuple[Text, ...], Field(validation_alias=AliasChoices("keywords", "topics"))
    ] = ()
    """Short phrases about what the person does: a specialty, a job title, a subject, a disease, a product.
    Not an employer, a place or a colleague: each has its own field, and accuracy drops without it.
    ``topics`` is the old name and still works."""

    @property
    def topics(self) -> tuple[str, ...]:
        return self.keywords

    @property
    def is_bare(self) -> bool:
        """True when there is nothing to go on except the name."""
        return not (
            self.affiliations
            or self.addresses
            or self.email_domain
            or self.coauthors
            or self.keywords
        )


class Option(Person):
    id: Text


class Request(_Frozen):
    """One target and at least one option. Options are assumed to be different people."""

    target: Person
    options: Annotated[tuple[Option, ...], Field(min_length=1)]

    @field_validator("options")
    @classmethod
    def _ids_are_unique(cls, options: tuple[Option, ...]) -> tuple[Option, ...]:
        ids = [o.id for o in options]
        if len(set(ids)) != len(ids):
            raise ValueError("option ids must be unique")
        return options


class Calibration(_Frozen):
    """The fitted numbers of the decision step.

    The prior odds of each of n options are ``option_prior_odds / n**crowding``. With 0 every option
    brings its own chance of being right; with 1 the options share one chance, however many there are.
    """

    option_prior_odds: Annotated[float, Field(gt=0)]
    temperature: Annotated[float, Field(gt=0)]
    crowding: Annotated[float, Field(ge=0)] = 0.0
