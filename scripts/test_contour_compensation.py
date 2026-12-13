"""Exercise the actual contour calculation/apply handler with small GUI/config adapters."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source-file', type=Path, default=ROOT / 'src/slic3r/GUI/CalibrationPanel.cpp')
parser.add_argument('--artifacts', type=Path, required=True)
args = parser.parse_args()
source = args.source_file.read_text()
start = source.index('calculate->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {')
left = source.index('{', start)
depth, end = 1, left + 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
out = args.artifacts.resolve()
out.mkdir(parents=True, exist_ok=True)
fixture = (ROOT / 'scripts/fixtures/contour_compensation.cpp.inc').read_text()
cpp = out / 'contour.cpp'
cpp.write_text(fixture.replace('// ACTUAL_CALCULATE_BODY', source[left + 1:end - 1]))
command = ['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(cpp), '-o', str(out / 'contour-tests')]
build = subprocess.run(command, capture_output=True, text=True)
(out / 'build.log').write_text(build.stdout + build.stderr)
if build.returncode:
    raise SystemExit(build.returncode)
run = subprocess.run([str(out / 'contour-tests')], capture_output=True, text=True, timeout=10)
(out / 'run.log').write_text(run.stdout + run.stderr)
(out / 'RESULT.json').write_text(json.dumps({
    'exit_code': run.returncode, 'output': run.stdout + run.stderr,
    'actual_calculate_handler_extracted': True,
    'source_sha256': hashlib.sha256(args.source_file.read_bytes()).hexdigest(),
    'native_wx_or_profile_save': False,
}, indent=2) + '\n')
print(run.stdout + run.stderr, end='')
raise SystemExit(run.returncode)
