"""Compile the actual Preview navigation lambda with small UI adapters and real SliceOwner.
This is a source-body reproducer, not a native wx/GL or export-admission test.
"""
import argparse,subprocess,json,hashlib
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-root',type=Path,default=Path(__file__).resolve().parents[1]);p.add_argument('--navigation-source-root',type=Path);p.add_argument('--artifacts',type=Path,required=True);a=p.parse_args();S=a.source_root.resolve();N=(a.navigation_source_root or S).resolve();E=a.artifacts.resolve();E.mkdir(parents=True,exist_ok=True)
path=N/'src/slic3r/GUI/Plater.cpp';source=path.read_text();start=source.index('auto do_reslice = [this, no_slice]() {',source.index('void Plater::priv::set_current_panel('));left=source.index('{',start);depth=1;end=left+1
while depth:depth+=(source[end]=='{')-(source[end]=='}');end+=1
body=source[left+1:end-1];native='std::function<void()> Priv::navigation(bool no_slice){return [this,no_slice]{'+body+'};}\n';fixture=(S/'scripts/fixtures/mcp_export_navigation.cpp.inc').read_text();cpp=E/'navigation.cpp';cpp.write_text(fixture.replace('// NAVIGATION_BODY',native));exe=E/'navigation-tests'
cmd=['c++','-std=c++17','-Wall','-Wextra','-Werror','-I'+str(S/'src'),str(cpp),str(S/'src/slic3r/GUI/Mcp/SliceOwner.cpp'),'-o',str(exe)]
r=subprocess.run(cmd,capture_output=True,text=True);(E/'build.log').write_text(r.stdout+r.stderr)
if r.returncode:print(r.stderr[-2000:]);raise SystemExit(r.returncode)
r=subprocess.run([str(exe)],capture_output=True,text=True,timeout=20);(E/'run.log').write_text(r.stdout+r.stderr);(E/'RESULT.json').write_text(json.dumps({'exit':r.returncode,'output':r.stdout+r.stderr,'navigation_source_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'actual_lambda_extracted':True,'real_slice_owner':True,'native_GUI_or_writer':False,'admission_context_stubbed':True},indent=2)+'\n');print(r.stdout+r.stderr,end='');raise SystemExit(r.returncode)
