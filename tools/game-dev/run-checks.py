"""Cross-platform authoring/tool verification. Does not register a PC or build UE."""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def run(arguments):
    subprocess.run([str(a) for a in arguments], cwd=ROOT, check=True)


def verify_equipment_laminate(blender):
    output = ROOT/'dist/game-assets/akm-laminate'
    output.mkdir(parents=True, exist_ok=True)
    generated = Path(tempfile.mkdtemp(prefix='review-', dir=output))/'export'
    common = [blender, '--background', '--factory-startup', '--threads', '2', '--python-exit-code', '1']
    run([*common, '--python', 'scripts/blender-author-akm-visual-furniture.py', '--', generated])
    run([*common, '--python', 'tools/game-dev/verify-equipment-laminate.py', '--',
         'Unreal/Veilpoint/ContentSource/EquipmentLaminate', generated])
    run(['node', 'tools/game-dev/verify-equipment-laminate.mjs', generated])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--install-python', action='store_true')
    parser.add_argument('--tool-root', type=Path, default=ROOT/'.tools')
    args = parser.parse_args()
    root = args.tool_root.resolve()
    os.environ['VEILPOINT_TOOL_ROOT'] = str(root)
    paths = json.loads((root/'paths.json').read_text(encoding='utf-8'))
    venv = root/'asset-python'
    python = venv/('Scripts/python.exe' if sys.platform == 'win32' else 'bin/python')
    if args.install_python:
        run([sys.executable, '-m', 'venv', venv])
        run([python, '-m', 'pip', 'install', '--only-binary=:all:', '-r',
             'tools/game-dev/python-requirements.txt', '--report', root/'python-install-report.json'])
    run(['node', 'scripts/game-dev-doctor.cjs', '--strict-assets', '--output', 'dist/game-dev/current-host.json'])
    run(['node', 'scripts/export-harbor-blender-recipe.cjs'])
    run([paths['blender'], '--background', '--factory-startup', '--threads', '2',
         '--python-exit-code', '1', '--python', 'scripts/blender-build-harbor.py', '--',
         'dist/game-assets/harbor/recipe.json', 'dist/game-assets/harbor'])
    run([paths['blender'], '--background', '--factory-startup', '--threads', '2',
         '--python-exit-code', '1', '--python', 'scripts/blender-build-ch01-radio.py', '--',
         'dist/game-assets/ch01-radio'])
    run([paths['blender'], '--background', '--factory-startup', '--threads', '2',
         '--python-exit-code', '1', '--python', 'scripts/blender-export-ch01-radio.py', '--',
         'Unreal/Veilpoint/ContentSource/LastBroadcast/radio-desk.blend', 'dist/game-assets/ch01-radio-native'])
    run(['node', 'tools/game-dev/process-harbor.mjs'])
    verify_equipment_laminate(paths['blender'])
    run([python, 'tools/game-dev/smoke-python-tools.py'])
    run(['node', 'tools/game-dev/smoke-tracy.cjs'])
    if shutil.which('ffmpeg') and shutil.which('ffprobe'):
        run([sys.executable, 'scripts/verify-audio-toolchain.py'])
    else:
        print('FFmpeg audio smoke NOT RUN on this host (install FFmpeg/ffprobe).')


if __name__ == '__main__':
    main()
