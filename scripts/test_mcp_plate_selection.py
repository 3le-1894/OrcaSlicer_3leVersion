"""Compile actual plate context/selection/native-selection and tree handler bodies.

Real SliceOwner, synthetic wx/config/background adapters. This does not exercise a
native wx loop, real slicing, a saved project, the calculator plugin or printers.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
p.add_argument('--notification-source-root', type=Path)
p.add_argument('--native-source-root', type=Path)
p.add_argument('--dependency-includes', type=Path, required=True)
p.add_argument('--artifacts', type=Path, required=True)
p.add_argument('--sanitize', action='store_true')
a = p.parse_args()
root = a.source_root.resolve()
native = (a.native_source_root or root).resolve()
notifications = (a.notification_source_root or native).resolve()
out = a.artifacts.resolve()
out.mkdir(parents=True, exist_ok=True)

def body(text, signature):
    start = text.index(signature)
    left = text.index('{', start)
    depth, end = 1, left + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[left + 1:end - 1]

plater = (native / 'src/slic3r/GUI/Plater.cpp').read_text()
objects = (notifications / 'src/slic3r/GUI/GUI_ObjectList.cpp').read_text()
start = objects.index('        // After MCP selection,') if '        // After MCP selection,' in objects else objects.index('        ObjectDataViewModelNode* sel_node = (ObjectDataViewModelNode*)event.GetItem().GetID();')
end = objects.index('#ifndef __WXMSW__', start)
code = 'void ObjectList::event(Event& event){' + objects[start:end] + '}\n'
code += 'void ObjectList::on_plate_selected(int plate_index){' + body(objects, 'void ObjectList::on_plate_selected(int plate_index)') + '}\n'
for result, signature, decl in [
    ('Mcp::PlateContext', 'Mcp::PlateContext Plater::mcp_plate_context() const', 'Plater::mcp_plate_context() const'),
    ('Mcp::PlateResult', 'Mcp::PlateResult Plater::mcp_select_plate(', 'Plater::mcp_select_plate(const Mcp::PlateActionCore::Start& request)'),
    ('Mcp::SliceContext', 'Mcp::SliceContext Plater::mcp_slice_context() const', 'Plater::mcp_slice_context() const'),
    ('int', 'int Plater::select_plate(int plate_index, bool need_slice)', 'Plater::select_plate(int plate_index, bool need_slice)'),
]:
    code += result + ' ' + decl + '{' + body(plater, signature) + '}\n'
fixture = (root / 'scripts/fixtures/mcp_plate_selection.cpp.inc').read_text()
fixture = fixture.replace('// NATIVE_RESLICE_GUARD', body(plater, 'void Plater::reslice()').split('    if (!p->mcp_slice_starting)', 1)[0])
fixture = fixture.replace('// NATIVE_SLICED_SELECTION_GUARD', body(plater, 'int Plater::select_sliced_plate(').split('    int ret = 0;', 1)[0])
cpp = out / 'plate-selection.cpp'
cpp.write_text(fixture.replace('// NATIVE_BODIES', code))
exe = out / 'plate-selection-tests'
cmd = [os.environ.get('CXX', 'c++'), '-std=c++17', '-Wall', '-Wextra', '-Werror',
       '-I' + str(root / 'src'), '-I' + str(root / 'deps_src'), '-I' + str(a.dependency_includes), str(cpp),
       str(root / 'src/slic3r/GUI/Mcp/SliceOwner.cpp'), '-o', str(exe)]
if a.sanitize:
    cmd[1:1] = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-g']
r = subprocess.run(cmd, capture_output=True, text=True)
(out / 'build.log').write_text(r.stdout + r.stderr)
if r.returncode:
    print(r.stderr[-5000:])
    raise SystemExit(r.returncode)
r = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
(out / 'run.log').write_text(r.stdout + r.stderr)
sources = [native / 'src/slic3r/GUI/Plater.cpp', notifications / 'src/slic3r/GUI/GUI_ObjectList.cpp',
           root / 'src/slic3r/GUI/Mcp/SliceOwner.cpp']
(out / 'RESULT.json').write_text(json.dumps({
    'exit': r.returncode, 'output': r.stdout + r.stderr,
    'source_sha256': {str(s): hashlib.sha256(s.read_bytes()).hexdigest() for s in sources},
    'actual_bodies_extracted': True, 'real_slice_owner': True, 'sanitize': a.sanitize,
    'native_wx_or_slice_or_calculator': False, 'UI_config_background_adapters': True,
}, indent=2) + '\n')
print(r.stdout + r.stderr, end='')
raise SystemExit(r.returncode)
