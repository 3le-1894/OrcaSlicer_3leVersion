"""Compile actual batch-3 code with real wxWeakRef/filesystem and inert UI/writer adapters."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source-root', type=Path, default=ROOT)
p.add_argument('--artifacts', type=Path, required=True)
p.add_argument('--wx-config', required=True)
p.add_argument('--dependency-prefix', type=Path, required=True)
a = p.parse_args()
S, E, D = a.source_root.resolve(), a.artifacts.resolve(), a.dependency_prefix.resolve()
E.mkdir(parents=True, exist_ok=True)

def function(text, signature):
    start = text.index(signature)
    left = text.index('{', start)
    end = text.index('\n}\n', left) + 3
    return text[start:end]

gui = (S / 'src/slic3r/GUI/GUI.cpp').read_text()
show_error = function(gui, 'void show_error(wxWindow* parent, const wxString& message, bool has_code_excerpts)')
plater = (S / 'src/slic3r/GUI/Plater.cpp').read_text()
export_function = function(plater, 'wxString Plater::priv::get_export_file(GUI::FileType file_type)')
start = export_function.find('    // An empty start folder')
if start < 0:
    start = export_function.index('    std::string out_dir = ')
chooser = 'wxString choose_file(fs::path output_file)\n{\n    wxWindow* q = nullptr;\n    wxString dlg_title = "Save file as", wildcard = "test wildcard";\n' + export_function[start:]
gcode = (S / 'src/libslic3r/GCode.cpp').read_text()
section = gcode[gcode.index('                bool prime_extruder = false;'):]
end = section.index('                    file.write(this->travel_to(Point(0, 0), erNone, "move to origin position for next object"));')
start = section.rfind('                    double travel_z = ', 0, end)
if start < 0:
    start = section.rfind('                    file.write(m_writer.travel_to_z(', 0, end)
travel = section[start:end]
assert start >= 0
fixture = (ROOT / 'scripts/fixtures/correctness_batch3.cpp.inc').read_text()
cpp = E / 'correctness.cpp'
cpp.write_text(fixture.replace('// ACTUAL_SHOW_ERROR', show_error)
               .replace('// ACTUAL_CHOOSER', chooser)
               .replace('// ACTUAL_TRAVEL', travel))
flags = shlex.split(subprocess.check_output([a.wx_config, '--cxxflags'], text=True))
libs = shlex.split(subprocess.check_output([a.wx_config, '--libs', 'base'], text=True))
cmd = ['c++', '-std=c++17', '-DNDEBUG', '-DwxDEBUG_LEVEL=0', '-Wall', '-Wextra', '-Werror', '-I' + str(D / 'include'), *flags,
       str(cpp), '-o', str(E / 'correctness-tests'), str(D / 'lib/libboost_filesystem.a'), *libs, '-lpthread']
build = subprocess.run(cmd, capture_output=True, text=True)
(E / 'build.log').write_text(build.stdout + build.stderr)
(E / 'BUILD-COMMAND.json').write_text(json.dumps(cmd, indent=2) + '\n')
if build.returncode:
    print(build.stderr[-4000:])
    raise SystemExit(build.returncode)
env = dict(os.environ)
env['LD_LIBRARY_PATH'] = str(D / 'lib') + ':' + env.get('LD_LIBRARY_PATH', '')
run = subprocess.run([str(E / 'correctness-tests'), str(E / 'filesystem-fixture')],
                     capture_output=True, text=True, env=env, timeout=20)
(E / 'run.log').write_text(run.stdout + run.stderr)
(E / 'RESULT.json').write_text(json.dumps({
    'exit_code': run.returncode, 'output': run.stdout + run.stderr,
    'actual_bodies_extracted': True, 'real_wxWeakRef': True, 'real_boost_filesystem': True,
    'adapters': 'Window/dialog/queued callback and G-code writer; no native GUI or full slicing pipeline',
    'source_sha256': {n: hashlib.sha256((S / n).read_bytes()).hexdigest()
                      for n in ['src/libslic3r/GCode.cpp', 'src/slic3r/GUI/GUI.cpp', 'src/slic3r/GUI/Plater.cpp']},
}, indent=2) + '\n')
print(run.stdout + run.stderr, end='')
raise SystemExit(run.returncode)
