"""Other scripts in Latin letters, if the caller asks for it: ``predict(request, latin=True)``.

Accents need no option: ``text.fold`` always turns "Grünwald" into "grunwald". So only what ``fold`` cannot turn is changed here, and
"Müller" stays "Müller", because the model knows that it is also "Mueller". ``basic_latin=True`` turns that into "Muller" too, for callers who
need the letters of English only. It can only lose: Jürgen Müller against Juergen Mueller falls from 95% confidence to 5%.

Limits: Japanese names in Chinese characters come out as if they were Chinese (田中 as "Tian Zhong"), Korean names in the official spelling
("Gim", where most people write "Kim"), and Arabic and Hebrew without most vowels.
"""

from __future__ import annotations

import re

from .contract import Request
from .text import fold

_HAN = re.compile(r"[\u3400-\u9fff\uf900-\ufaff]")
_HANGUL = re.compile(r"[\uac00-\ud7a3]")
_WHOLE_NAME = re.compile(rf"(?:{_HAN.pattern}{{2,4}}|{_HANGUL.pattern}{{2,4}})")
# Chinese surnames of two characters. All others have one.
_TWO = frozenset({"欧阳", "歐陽", "司马", "司馬", "诸葛", "諸葛", "上官", "司徒", "东方", "東方", "皇甫", "尉迟", "尉遲", "公孙", "公孫", "慕容", "令狐", "夏侯", "长孙", "長孫", "宇文"})  # fmt: skip


def _anyascii():
    try:
        from anyascii import anyascii
    except ImportError:
        raise ImportError('latin=True and basic_latin=True need a small package: pip install "disambiguate-me[latin]"') from None  # fmt: skip
    return anyascii


def to_latin(text: str, *, name: bool = False, basic: bool = False) -> str:
    """``name``: a Chinese or Korean name without a space has its surname first, so it becomes "Wang, Wei".
    ``basic``: no accents either, only the letters of English (Basic Latin, ASCII)."""
    if basic:
        text = to_latin(text, name=name)
        return text if text.isascii() else _anyascii()(text)
    if fold(text).isascii():
        return text
    anyascii = _anyascii()
    if name and _WHOLE_NAME.fullmatch(text.strip()):
        text = text.strip()
        size = 2 if len(text) > 2 and text[:2] in _TWO else 1
        surname, given = (anyascii(part).capitalize() for part in (text[:size], text[size:]))
        return f"{surname}, {given}"
    out = []
    for letter in text:
        if fold(letter).isascii():
            out.append(letter)
        else:  # every Chinese character or Korean syllable is a word of its own
            out.append(f" {anyascii(letter)} " if _HAN.match(letter) or _HANGUL.match(letter) else anyascii(letter))  # fmt: skip
    return " ".join("".join(out).split())


def in_latin(request: Request, *, basic: bool = False) -> Request:
    """The request with every text turned, but the ids as they were."""
    turn = lambda text, name=False: to_latin(text, name=name, basic=basic)

    def person(p: dict) -> dict:
        places = {k: [v | {"text": turn(v["text"])} for v in p[k]] for k in ("affiliations", "addresses")}  # fmt: skip
        words = {"keywords": [turn(v) for v in p["keywords"]]}
        people = {"coauthors": [turn(v, True) for v in p["coauthors"]]}
        return p | places | words | people | {"name": turn(p["name"], True)}

    whole = request.model_dump()
    return Request.model_validate({"target": person(whole["target"]), "options": [person(o) for o in whole["options"]]})  # fmt: skip
