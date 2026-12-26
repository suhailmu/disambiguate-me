"""Text folding shared by the model and the label builder, so both see names the same way."""

from __future__ import annotations

import re
import unicodedata
from functools import lru_cache

# Letters that Unicode does not decompose into a base letter plus an accent.
_SPECIAL = str.maketrans(
    {"ø": "o", "ł": "l", "đ": "d", "ð": "d", "ħ": "h", "ı": "i", "ŋ": "n", "æ": "ae", "œ": "oe"}
    | {"þ": "th", "ß": "ss", "ə": "a", "’": "'", "ʼ": "'", "`": "'"}
)
_NOT_WORD = re.compile(r"[\W_]+")


@lru_cache(maxsize=1 << 18)
def fold(text: str) -> str:
    """Lower case, no accents, no punctuation: "O'Brien-Núñez" becomes "obrien nunez"."""
    text = text.lower().translate(_SPECIAL).replace("'", "")
    text = "".join(c for c in unicodedata.normalize("NFKD", text) if not unicodedata.combining(c))
    return _NOT_WORD.sub(" ", text).strip()
