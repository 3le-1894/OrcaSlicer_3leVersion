#!/usr/bin/env python3
"""Check the actual radio event emitter and save-dialog callback for reentry.

UI drawing is adapted; SetSelection's synchronous ProcessEvent is the real source.
--baseline-root substitutes the prior callback and must reproduce bounded recursion.
"""
from pathlib import Path
import argparse,subprocess,tempfile
p=argparse.ArgumentParser();p.add_argument('--baseline-root',type=Path);p.add_argument('--source-root',type=Path);args=p.parse_args()
root=args.source_root or Path(__file__).resolve().parents[1]
source=(root/'src/slic3r/GUI/SavePresetDialog.cpp').read_text()
callback_source=(args.baseline_root/'src/slic3r/GUI/SavePresetDialog.cpp').read_text() if args.baseline_root else source
def body(text,start):
 left=text.index('{',start);depth=1;right=left+1
 while depth:depth+=(text[right]=='{')-(text[right]=='}');right+=1
 return text[left:right]
marker='m_radio_group->Bind(wxEVT_COMMAND_RADIOBOX_SELECTED'
callback=body(callback_source,callback_source.index(marker))
widget=(root/'src/slic3r/GUI/Widgets/RadioGroup.cpp').read_text();start=widget.index('void RadioGroup::SetSelection(');emitter='void RadioGroup::SetSelection(int index, bool focus)'+body(widget,start)
start=source.index('m_save_to_project = is_project_embedded;');end=source.index(';',source.index('m_radio_group->SetSelection(',start))+1
constructor=body(source,source.index('SavePresetDialog::Item::Item('))
initial_setter=constructor.index('m_radio_group->SetSelection(is_project_embedded ? 1 : 0);')
assert 'update();' not in constructor[initial_setter:], 'Item validates before parent dialog construction is complete'
build=body(source,source.index('void SavePresetDialog::build('))
assert build.index('item->update();')>build.index('SetSizer(m_Sizer_main);')
assert build.count('item->update();')==1
initialize=source[start:end]+'\nupdate();' # Parent build validates each item after its sizer is ready.
branch_start=source.index('    if (existing) { // ORCA RadioGroup',source.index('void SavePresetDialog::Item::update()'))
branch=source[branch_start:source.index('    m_valid_label->SetLabel',branch_start)]
normalize_start=source.index('    if (existing && m_save_to_project != existing->is_project_embedded)')
normalize='if (existing && m_save_to_project != existing->is_project_embedded)'+body(source,normalize_start)
prefix=r'''
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
constexpr int wxEVT_COMMAND_RADIOBOX_SELECTED=1;
struct wxCommandEvent {wxCommandEvent(int,int){} void SetInt(int){}void SetString(const std::string&){} };
struct Button {bool focus=false;void SetCanFocus(bool){}void SetFocus(){focus=true;}bool HasFocus(){return focus;}};
struct Handler {
 std::function<void(wxCommandEvent&)> callback;unsigned depth=0;
 void ProcessEvent(wxCommandEvent& event){if(++depth>24)throw std::runtime_error("recursive unchanged radio selection");try{callback(event);}catch(...){--depth;throw;}--depth;}
};
class RadioGroup {
public:
 int m_item_count=2,m_selectedIndex=0;Button a,b;std::vector<Button*>m_labelButtons{&a,&b};std::vector<std::string>m_labels{"User","Project"};Handler handler;
 int GetId(){return 1;}Handler* GetEventHandler(){return &handler;}
 void SetRadioIcon(unsigned,bool){}int GetSelection(){return m_selectedIndex;}void Enable(){}void Disable(){}
 void SetSelection(int,bool=false);
};
'''
item='''
struct Item {
 RadioGroup radio;RadioGroup* m_radio_group=&radio;bool m_save_to_project=false;unsigned updates=0;
 struct Existing {bool is_project_embedded=false;} target;bool has_existing=false;
 bool collision=false;const Existing* last_existing=nullptr;
 std::string preset_name()const{return m_save_to_project?"Quality":"_local/fixture/Quality";}
 const Existing* find_preset(const std::string& name,bool){return has_existing && (!collision || name=="Quality")?&target:nullptr;}
 Item* m_presets=this;
 Item(){radio.handler.callback=[this](wxCommandEvent& e) CALLBACK;}
 void update(){++updates;std::string save_name=preset_name();const Existing* existing=find_preset(save_name,false);NORMALIZE BRANCH last_existing=existing;}
 void initialize(bool is_project_embedded){INITIALIZE}
};
'''.replace('CALLBACK',callback).replace('INITIALIZE',initialize).replace('NORMALIZE',normalize).replace('BRANCH',branch)
tests=r'''
unsigned assertions=0;
void check(bool ok,const char* message){++assertions;if(!ok)throw std::runtime_error(message);}
int main(){try{
 Item user;user.initialize(false);check(!user.m_save_to_project,"user initialization changed mode");check(user.updates==1,"user initialization reentered");
 Item project;project.initialize(true);check(project.m_save_to_project,"project initialization changed mode");check(project.updates==1,"project initialization reentered");
 user.radio.SetSelection(1);check(user.m_save_to_project,"user selection ignored");check(user.updates==2,"user change reentered");user.radio.SetSelection(1);check(user.updates==2,"unchanged selection reentered");
 user.radio.SetSelection(0);check(!user.m_save_to_project,"project selection ignored");check(user.updates==3,"project change reentered");check(user.radio.handler.depth==0,"callback stack did not unwind");
 user.has_existing=true;user.target.is_project_embedded=true;user.update();check(user.m_save_to_project,"existing project target did not settle");check(user.radio.GetSelection()==1,"project radio did not settle");check(user.updates==4,"project target reentered update");
 user.target.is_project_embedded=false;user.update();check(!user.m_save_to_project,"existing local target did not settle");check(user.radio.GetSelection()==0,"local radio did not settle");check(user.updates==5,"local target reentered update");
 user.has_existing=false;user.update();check(user.updates==6,"new name reentered update");check(user.radio.handler.depth==0,"target transitions left active callbacks");
 Item collision;collision.initialize(false);collision.has_existing=true;collision.collision=true;collision.target.is_project_embedded=false;collision.radio.SetSelection(1);check(!collision.m_save_to_project,"existing user target did not normalize storage");check(collision.preset_name()=="_local/fixture/Quality","final canonical scope incorrect");check(collision.last_existing==nullptr,"validation kept a stale target after scope changed");
 std::cout<<"7 cases, "<<assertions<<" assertions passed\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 42;}}
'''
with tempfile.TemporaryDirectory(prefix='orca-save-radio-') as directory:
 cpp=Path(directory)/'test.cpp';exe=Path(directory)/'test';cpp.write_text(prefix+emitter+item+tests)
 subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-sign-compare',str(cpp),'-o',str(exe)],check=True)
 raise SystemExit(subprocess.run([str(exe)]).returncode)
