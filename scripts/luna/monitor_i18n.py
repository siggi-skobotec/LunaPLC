"""Shared web UI messages; API wording remains compatible with older clients."""
import json
from pathlib import Path

_ROOT = Path(__file__).with_name("web") / "locales"
_CATALOGS = {lang: json.loads((_ROOT / (lang + ".json")).read_text(encoding="utf-8"))
             for lang in ("de", "en")}


def ui_message(key: str, language: str = "de") -> str:
    return _CATALOGS[language][key]
