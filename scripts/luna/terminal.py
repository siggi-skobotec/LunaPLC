"""Small ANSI terminal helpers without external dependencies."""

from __future__ import annotations

import os
import sys
from dataclasses import dataclass
from typing import TextIO


@dataclass(frozen=True, slots=True)
class Terminal:
    stream: TextIO = sys.stdout
    force_color: bool | None = None

    @property
    def color_enabled(self) -> bool:
        if self.force_color is not None:
            return self.force_color
        if "NO_COLOR" in os.environ:
            return False
        return self.stream.isatty()

    def red(self, text: str) -> str:
        return self._color(text, 31)

    def yellow(self, text: str) -> str:
        return self._color(text, 33)

    def cyan(self, text: str) -> str:
        return self._color(text, 96)

    def bright_magenta(self, text: str) -> str:
        return self._color(text, 95)

    def bright_green(self, text: str) -> str:
        return self._color(text, 92)

    def gray(self, text: str) -> str:
        return self._color(text, 90)

    def dim(self, text: str) -> str:
        return self._style(text, "2")

    def _color(self, text: str, code: int) -> str:
        return self._style(text, str(code))

    def _style(self, text: str, code: str) -> str:
        if not self.color_enabled:
            return text
        return f"\x1b[{code}m{text}\x1b[0m"
