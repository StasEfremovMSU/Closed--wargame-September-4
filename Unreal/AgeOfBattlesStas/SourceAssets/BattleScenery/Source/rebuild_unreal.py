"""Rebuild the plugin and capture its two levels in the same Unreal process."""
from pathlib import Path
import runpy

source=Path(__file__).resolve().parent
runpy.run_path(str(source/'import_unreal.py'),run_name='__main__')
runpy.run_path(str(source/'check_unreal.py'),run_name='__main__')
