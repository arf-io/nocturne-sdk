"""Locations shared by the parity tools; override with environment variables."""
import os
from pathlib import Path
REPO = Path(__file__).resolve().parents[2]
OLD_SDK = Path(os.environ.get('NOCTURNE_TUI_SDK', REPO.parent / 'nocturne-tui-sdk'))
SCENIC_ART = Path(os.environ.get('SCENIC_ART', REPO / 'build-scenic' / 'scenic_art'))
OUT = Path(os.environ.get('PARITY_OUT', REPO / 'build-parity'))
GALLERY = REPO / 'docs' / 'gallery' / 'parity'
