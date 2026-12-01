"""Explicit, ordered Just asset migration in the destination project only."""
from pathlib import Path
import runpy
import unreal

flags = unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiapplyjustassets' in flags and '-samuraiapplyenemyassets' in flags
scripts = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())) / 'Scripts/SamuraiCombat'
runpy.run_path(str(scripts / 'import_just_audio.py'), run_name='__main__')
runpy.run_path(str(scripts / 'author_just_finisher.py'), run_name='__main__')
