"""Compile actual Preview post/edit, admission and navigation bodies with real SliceOwner.
Synthetic UI/config/file adapters; no native wx loop or export writer is exercised.
"""
import argparse,subprocess,json,hashlib
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-root',type=Path,default=Path(__file__).resolve().parents[1]);p.add_argument('--artifacts',type=Path,required=True);a=p.parse_args();S=a.source_root.resolve();E=a.artifacts.resolve();E.mkdir(parents=True,exist_ok=True)
def body(text,key):
 start=text.index(key);left=text.index('{',start);depth=1;end=left+1
 while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
 return text[left+1:end-1]
text=(S/'src/slic3r/GUI/Plater.cpp').read_text();gl=(S/'src/slic3r/GUI/GLCanvas3D.cpp').read_text()
shared='std::string export_fingerprint(const DynamicPrintConfig& full,const DynamicPrintConfig& plate){'+body(text,'std::string export_fingerprint(')+'}\n'
for result,name in [('Mcp::SliceContext','mcp_slice_context'),('Mcp::ExportContext','mcp_export_context')]:shared+=result+' Plater::'+name+'()const{'+body(text,result+' Plater::'+name+'() const')+'}\n'
shared+='void Priv::tick(wxCommandEvent& event){'+body(text,'preview->get_wxglcanvas()->Bind(EVT_CUSTOMEVT_TICKSCHANGED, [this](wxCommandEvent& event)')+'}\n'
key='void Plater::mcp_note_preview_edit_queued()';shared+='void Plater::mcp_note_preview_edit_queued(){'+(body(text,key) if key in text else '')+'}\n'
shared+='void Priv::post_ticks(){IMSlider* layers_slider=preview->get_canvas3d()->get_gcode_viewer().get_layers_slider();if(layers_slider->is_need_post_tick_event()){'+body(gl[gl.index('void GLCanvas3D::_render_gcode('):],'if (layers_slider->is_need_post_tick_event())')+'}}\n'
shared+='std::function<void()> Priv::navigation(bool no_slice){return [this,no_slice]{'+body(text[text.index('void Plater::priv::set_current_panel('):],'auto do_reslice = [this, no_slice]()')+'};}\n'
shared+='Priv::Priv(){wxGetApp().selected=&plater;mcp_slice_owner.begin();mcp_slice_owner.started(71);mcp_slice_owner.complete(71,true,false);mcp_export_artifact.saved={mcp_slice_owner.revision(),71,1,"gcode",{}};mcp_export_artifact.fingerprint=export_fingerprint(DynamicPrintConfig{},partplate_list.plate.cfg);mcp_export_artifact.source=partplate_list.plate.get_gcode_filename();}\n'
cpp=E/'pending-edits.cpp';cpp.write_text((Path(__file__).resolve().parent/'fixtures/mcp_pending_preview_edits.cpp.inc').read_text().replace('// NATIVE_BODIES',shared));exe=E/'pending-edits-tests'
r=subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror','-I'+str(S/'src'),str(cpp),str(S/'src/slic3r/GUI/Mcp/SliceOwner.cpp'),'-o',str(exe)],capture_output=True,text=True);(E/'build.log').write_text(r.stdout+r.stderr)
if r.returncode:print(r.stderr[-2000:]);raise SystemExit(r.returncode)
r=subprocess.run([str(exe)],capture_output=True,text=True,timeout=20);(E/'run.log').write_text(r.stdout+r.stderr);(E/'RESULT.json').write_text(json.dumps({'exit':r.returncode,'output':r.stdout+r.stderr,'source_sha256':{str(p.relative_to(S)):hashlib.sha256(p.read_bytes()).hexdigest() for p in [S/'src/slic3r/GUI/Plater.cpp',S/'src/slic3r/GUI/GLCanvas3D.cpp']},'actual_bodies_extracted':True,'real_SliceOwner':True,'native_GUI_or_writer':False,'config_file_and_UI_adapters':True},indent=2)+'\n');print(r.stdout+r.stderr,end='');raise SystemExit(r.returncode)
