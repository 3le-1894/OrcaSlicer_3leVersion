#!/usr/bin/env python3
"""Exercise real save-dialog acceptance methods with offline UI/cloud adapters.

This checks acceptance and cloud isolation, not wx text-control validation or rendering.
"""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'src/slic3r/GUI/SavePresetDialog.cpp').read_text()
def method(signature):
    start=source.index(signature);left=source.index('{',start);depth=1;end=left+1
    while depth:
        depth+=(source[end]=='{')-(source[end]=='}');end+=1
    return source[start:end]
methods='\n'.join(method(s) for s in ['void SavePresetDialog::Item::accept()', 'void SavePresetDialog::accept(wxCommandEvent &event)', 'bool SavePresetDialog::confirm_from_other()'])
prelude=r'''
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#define BOOST_LOG_TRIVIAL(level) log_sink
std::ostringstream log_sink;
struct wxCommandEvent {};
constexpr int wxID_OK=1;
namespace Slic3r {
struct Preset {enum {TYPE_PRINT,TYPE_PRINTER};std::string name,setting_id="old-cloud-id",file="local.json";bool local=true;bool is_local_process()const{return local;}};
namespace GUI {
struct App {int cloud_deletes=0;void delete_preset_from_cloud(const std::string&,const std::string&){++cloud_deletes;}} app;
App& wxGetApp(){return app;}
struct Collection {
 Preset preset;std::string deleted;
 Preset* find_preset(const std::string& name,bool){if(name!=preset.name)throw std::runtime_error("wrong preset identity");return &preset;}
 void delete_preset(const std::string& name){deleted=name;}
};
class SavePresetDialog {
public:
 class Item {
 public:
  enum {Valid,Warning,NoValid};int m_valid_type=Warning;Collection* m_presets=nullptr;
  bool valid=true;unsigned updates=0;std::string name;
  std::string preset_name()const{return name;}
  int type()const{return Preset::TYPE_PRINT;}
  bool is_valid()const{return valid;}
  void update(){++updates;if(!valid)m_valid_type=NoValid;}
  void accept();
 };
 std::vector<Item*> m_items;bool ended=false;
 bool enable_ok_btn()const{for(auto* i:m_items)if(!i->is_valid())return false;return true;}
 void update_physical_printers(const std::string&){throw std::runtime_error("unexpected physical-printer edit");}
 void EndModal(int result){if(result!=wxID_OK)throw std::runtime_error("unexpected dialog result");ended=true;}
 void accept(wxCommandEvent&);bool confirm_from_other();
};
'''
tests=r'''
}}
using namespace Slic3r::GUI;
unsigned assertions=0;
void check(bool value,const char* why){++assertions;if(!value)throw std::runtime_error(why);}
int main(){
 Collection local;local.preset.name="_local/printer-a/Quality";
 SavePresetDialog::Item item;item.m_presets=&local;item.name=local.preset.name;
 item.accept();check(app.cloud_deletes==0,"local overwrite deleted a cloud preset");check(local.deleted==local.preset.name,"canonical identity was lost");
 Collection user;user.preset.name="User Quality";user.preset.local=false;item.m_presets=&user;item.name=user.preset.name;
 item.accept();check(app.cloud_deletes==1,"ordinary user overwrite behavior changed");check(user.deleted==user.preset.name,"ordinary overwrite was not accepted");
 local.deleted.clear();item.m_presets=&local;item.name=local.preset.name;item.valid=false;
 SavePresetDialog dialog;dialog.m_items={&item};wxCommandEvent event;dialog.accept(event);
 check(!dialog.ended,"invalid dialog was accepted");check(local.deleted.empty(),"invalid input deleted a preset");check(app.cloud_deletes==1,"invalid input changed cloud data");
 check(!dialog.confirm_from_other(),"invalid programmatic save was accepted");check(local.deleted.empty(),"invalid programmatic save deleted a preset");
 item.valid=true;item.m_valid_type=SavePresetDialog::Item::Valid;check(dialog.confirm_from_other(),"valid programmatic save rejected");
 dialog.accept(event);check(dialog.ended,"valid dialog did not close");check(item.updates==4,"acceptance did not revalidate input");
 std::cout<<"4 cases, "<<assertions<<" assertions passed\n";
}
'''
with tempfile.TemporaryDirectory(prefix='orca-local-save-dialog-') as directory:
    cpp=Path(directory)/'fixture.cpp';exe=Path(directory)/'fixture';cpp.write_text(prelude+methods+tests)
    subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-unused-parameter',str(cpp),'-o',str(exe)],check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
