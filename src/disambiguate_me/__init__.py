"""Disambiguate Me, a machine learning model to find the right person among similar names."""

from .contract import Option, Person, Place, Request
from .predict import MODEL, SECOND, LongList, Prediction, predict

__all__ = [
    "MODEL",
    "SECOND",
    "LongList",
    "Option",
    "Person",
    "Place",
    "Prediction",
    "Request",
    "predict",
]
