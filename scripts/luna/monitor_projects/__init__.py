"""Explicit project adapter registry; never import names supplied by the MCU."""
from . import l260009
from . import l260007
from . import l260010
import json
from pathlib import Path

# Local presentation database only; never controls adapter loading or identity.
PROJECT_TITLES = {int(identifier, 0): key for identifier, key in
                 json.loads(Path(__file__).with_name("titles.json").read_text(encoding="utf-8")).items()}

PROJECTS = {project.APPLICATION_ID: project for project in (l260007, l260009, l260010)}
