#!/usr/bin/env python3
"""Compile actual device-selection methods with offline config/discovery adapters.

--baseline-root replaces only load_last_machine with the original implementation,
so the same behavioral checks demonstrate that the previous restore path fails.
This does not exercise a real network agent, wx event loop, or device connection.
"""
from pathlib import Path
import argparse, subprocess, tempfile

parser=argparse.ArgumentParser()
parser.add_argument('--baseline-root',type=Path)
args=parser.parse_args()
root=Path(__file__).resolve().parents[1]
rel='src/slic3r/GUI/DeviceCore/DevManager.cpp'
source=(root/rel).read_text()
def method(text,signature):
    start=text.index(signature);left=text.index('{',start);depth=1;end=left+1
    while depth:
        depth += (text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]
methods='\n'.join(method(source,s) for s in ['void DeviceManager::acknowledge_preset_device_request()', 'bool DeviceManager::select_preset_device()'])
restore=(args.baseline_root/rel).read_text() if args.baseline_root else source
methods+='\n'+method(restore,'void DeviceManager::load_last_machine()')
monitor=(root/'src/slic3r/GUI/Monitor.cpp').read_text()
monitor_methods='\n'.join(method(monitor,s) for s in ['void MonitorPanel::select_machine_for_preset(', 'void MonitorPanel::on_select_printer(wxCommandEvent& event)'])
prelude=r'''
#include <map>
#include <string>
#include <tuple>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <cstdint>
#include <functional>
#include <vector>
std::ostringstream log_sink;
#define BOOST_LOG_TRIVIAL(level) log_sink
namespace Slic3r {
struct AppConfig {
 std::map<std::pair<std::string,std::string>,std::string> values;
 std::string get(const std::string& section,const std::string& key) const {
  auto i=values.find({section,key});return i==values.end()?std::string():i->second;
 }
 std::string get(const std::string& key) const {return get("app",key);}
};
struct Options {std::map<std::string,std::string> values;std::string opt_string(const std::string& k)const{auto i=values.find(k);return i==values.end()?std::string():i->second;}};
struct Preset {std::string name="A 0.4";Options config;};
struct Printers {Preset edited;Preset& get_edited_preset(){return edited;}};
struct Bundle {Printers printers;};
class DeviceManager;
struct App {AppConfig* app_config;Bundle* preset_bundle;DeviceManager* device=nullptr;DeviceManager* getDeviceManager()const{return device;}};
AppConfig config;Bundle bundle;App app{&config,&bundle};
namespace GUI {App& wxGetApp(){return app;}}
class DeviceManager {
public:
 void* m_agent=reinterpret_cast<void*>(1);
 bool m_auto_restore_attempted=false;
 std::tuple<std::string,std::string,std::string> m_preset_device_request;
 std::string selected_machine,agent="bambu";
 std::map<std::string,int> available;
 unsigned selections=0,refreshes=0;bool connection_succeeds=true,last_remember=false;
 std::string get_current_printer_agent_id() const{return agent;}
 std::map<std::string,int> get_my_machine_list(const std::string&) {return available;}
 bool set_selected_machine(const std::string& id,bool remember=true) {
  last_remember=remember;
  if(remember)config.values[{"app","user_last_selected_machine"}]=id;
  ++selections;if(connection_succeeds)selected_machine=id;return connection_succeeds;
 }
 void OnSelectedMachineChanged(const std::string&,const std::string& id) {
  if(selected_machine!=id)throw std::runtime_error("sidebar refreshed before selection committed");
  ++refreshes;
 }
 void acknowledge_preset_device_request();bool select_preset_device();void load_last_machine();
};
struct MachineObject {static std::string dev_id_from_address(const std::string& host,const std::string& port){return host+(port.empty()?"":":"+port);}};
namespace GUI {
struct EventString {std::string value;std::string ToStdString()const{return value;}};
struct wxCommandEvent {std::string value;EventString GetString()const{return {value};}};
class MonitorPanel {
public:
 std::uint64_t m_device_selection_generation=0;
 std::vector<std::function<void()>> pending;
 unsigned manual_selections=0,automatic_selections=0;
 template<class F>void CallAfter(F action){pending.push_back(action);}
 void flush(){while(!pending.empty()){auto f=pending.front();pending.erase(pending.begin());f();}}
 void select_printer(const std::string& id,bool manual){auto* d=wxGetApp().getDeviceManager();if(!d->set_selected_machine(id))return;if(manual){++manual_selections;d->acknowledge_preset_device_request();}else ++automatic_selections;}
 void select_machine_for_preset(std::string machine_sn,std::string preset_name,std::string agent_id);
 void on_select_printer(wxCommandEvent& event);
};
}
'''
cases=r'''
}
using namespace Slic3r;
unsigned assertions=0,failures=0,cases=0;
void check(bool value,const char* message){++assertions;if(!value)throw std::runtime_error(message);}
template<class F>void test(const char* name,F body){++cases;config={};bundle={};app={&config,&bundle};try{body();}catch(const std::exception& e){++failures;std::cerr<<name<<": "<<e.what()<<"\n";}}
void bind(const std::string& preset,const std::string& device,const std::string& agent="bambu") {
 config.values[{"preset_device_agents",preset}]=agent;config.values[{"preset_device_ids",preset}]=device;
}
int main(){
 test("legacy restoration is unchanged without a binding",[]{DeviceManager d;d.available["legacy"]=1;config.values[{"app","user_last_selected_machine"}]="legacy";d.load_last_machine();d.load_last_machine();check(d.selected_machine=="legacy","legacy device not restored");check(d.selections==1,"legacy retry loop");});
 test("preset changes select exact bound devices",[]{DeviceManager d;d.available={{"a",1},{"b",1}};d.selected_machine="old";bind("A 0.4","a");bind("B 0.4","b");d.load_last_machine();check(d.selected_machine=="a","preset A not selected");bundle.printers.edited.name="B 0.4";d.load_last_machine();check(d.selected_machine=="b","preset B not selected");check(d.selections==2,"unexpected connections");check(d.refreshes==2,"sidebar did not refresh for selected devices");});
 test("both nozzle presets share a physical device",[]{DeviceManager d;d.available={{"a",1},{"b",1}};bind("A 0.4","a");bind("A 0.6","a");d.load_last_machine();bundle.printers.edited.name="A 0.6";d.load_last_machine();check(d.selections==1,"same physical printer reconnected");d.selected_machine="b";d.acknowledge_preset_device_request();d.load_last_machine();check(d.selected_machine=="b","manual viewing choice overwritten");bundle.printers.edited.name="A 0.4";d.load_last_machine();check(d.selected_machine=="a","nozzle preset switch did not reselect");});
 test("discovery delay never falls back to a different printer",[]{DeviceManager d;d.available["legacy"]=1;bind("A 0.4","a");config.values[{"app","user_last_selected_machine"}]="legacy";d.load_last_machine();check(d.selections==0,"unrelated legacy device selected");d.available["a"]=1;d.load_last_machine();check(d.selected_machine=="a","late discovery not selected");d.load_last_machine();check(d.selections==1,"late discovery repeated");});
 test("explicit viewing cancels a pending discovery selection",[]{DeviceManager d;bind("A 0.4","a");d.load_last_machine();d.selected_machine="watched";d.acknowledge_preset_device_request();d.available["a"]=1;d.load_last_machine();check(d.selected_machine=="watched","late discovery overwrote manual choice");check(d.selections==0,"unexpected late connection");});
 test("agent identities cannot cross-select",[]{DeviceManager d;d.agent="moonraker";d.available["a"]=1;bind("A 0.4","a");d.load_last_machine();check(d.selections==0,"cross-agent device selected");d.agent="bambu";d.load_last_machine();check(d.selected_machine=="a","correct provider could not retry");});
 test("failed connections do not loop",[]{DeviceManager d;d.available["a"]=1;d.connection_succeeds=false;bind("A 0.4","a");for(int i=0;i<20;++i)d.load_last_machine();check(d.selections==1,"connection failure loop");check(d.refreshes==0,"sidebar refreshed after a failed connection");});
 test("changing a binding updates selection",[]{DeviceManager d;d.available={{"a",1},{"b",1}};bind("A 0.4","a");d.load_last_machine();bind("A 0.4","b");d.load_last_machine();check(d.selected_machine=="b","updated binding ignored");check(d.selections==2,"updated binding retry count");});
 test("returning from an unlinked preset retries its binding",[]{DeviceManager d;d.available["a"]=1;bind("A 0.4","a");d.load_last_machine();bundle.printers.edited.name="unlinked";d.load_last_machine();d.selected_machine="watched";bundle.printers.edited.name="A 0.4";d.load_last_machine();check(d.selected_machine=="a","returning preset not restored");});
 test("printer names never imply a link",[]{DeviceManager d;d.available["A 0.4"]=1;d.load_last_machine();check(d.selections==0,"device guessed from name");});
 test("missing runtime dependencies do nothing",[]{DeviceManager d;bind("A 0.4","a");d.available["a"]=1;app.app_config=nullptr;check(!d.select_preset_device(),"missing config handled as binding");app.app_config=&config;app.preset_bundle=nullptr;check(!d.select_preset_device(),"missing bundle handled as binding");app.preset_bundle=&bundle;d.m_agent=nullptr;d.load_last_machine();check(d.selections==0,"missing agent selected a device");});
 test("a stale host event cannot overwrite a newer preset link",[]{DeviceManager d;app.device=&d;GUI::MonitorPanel panel;bundle.printers.edited.config.values["print_host"]="host-a";panel.select_machine_for_preset("host-a","A 0.4","bambu");bundle.printers.edited.name="B 0.4";bind("B 0.4","bound-b");d.available["bound-b"]=1;d.load_last_machine();panel.flush();d.load_last_machine();check(d.selected_machine=="bound-b","stale host request overwrote linked printer");check(panel.manual_selections==0,"automatic request acknowledged as manual");check(d.selections==1,"stale host setter executed");check(!d.last_remember,"automatic link changed global viewing preference");});
 test("automatic host selections are not manual choices",[]{DeviceManager d;app.device=&d;GUI::MonitorPanel panel;bundle.printers.edited.config.values["print_host"]="host-a";panel.select_machine_for_preset("host-a","A 0.4","bambu");panel.flush();check(d.selected_machine=="host-a","current automatic host not selected");check(panel.automatic_selections==1,"automatic provenance lost");check(panel.manual_selections==0,"automatic selection acknowledged as manual");});
 test("manual viewing cancels pending automatic host events",[]{DeviceManager d;app.device=&d;GUI::MonitorPanel panel;bundle.printers.edited.config.values["print_host"]="host-a";panel.select_machine_for_preset("host-a","A 0.4","bambu");GUI::wxCommandEvent event{"watched"};panel.on_select_printer(event);panel.flush();check(d.selected_machine=="watched","manual viewing overwritten");check(panel.manual_selections==1,"manual provenance lost");check(panel.automatic_selections==0,"cancelled automatic setter executed");});
 test("provider changes invalidate pending host events",[]{DeviceManager d;app.device=&d;GUI::MonitorPanel panel;bundle.printers.edited.config.values["print_host"]="host-a";panel.select_machine_for_preset("host-a","A 0.4","bambu");d.agent="moonraker";panel.flush();check(d.selections==0,"old provider host event executed");});
 test("changing the host invalidates its previous request",[]{DeviceManager d;app.device=&d;GUI::MonitorPanel panel;bundle.printers.edited.config.values["print_host"]="host-a";panel.select_machine_for_preset("host-a","A 0.4","bambu");bundle.printers.edited.config.values["print_host"]="host-c";panel.flush();check(d.selections==0,"old host value selected");panel.select_machine_for_preset("host-c","A 0.4","bambu");panel.flush();check(d.selected_machine=="host-c","new host not selected");});
 test("a link added after queuing takes precedence",[]{DeviceManager d;app.device=&d;GUI::MonitorPanel panel;bundle.printers.edited.config.values["print_host"]="host-a";panel.select_machine_for_preset("host-a","A 0.4","bambu");bind("A 0.4","linked");d.available["linked"]=1;panel.flush();check(d.selected_machine=="linked","late link ignored");check(panel.automatic_selections==0,"old host selection executed despite link");});
 test("only the newest automatic request executes",[]{DeviceManager d;app.device=&d;GUI::MonitorPanel panel;bundle.printers.edited.config.values["print_host"]="host-a";panel.select_machine_for_preset("host-a","A 0.4","bambu");panel.select_machine_for_preset("host-a","A 0.4","bambu");panel.flush();check(d.selections==1,"superseded automatic request executed");check(panel.automatic_selections==1,"newest automatic selection lost");});
 std::cout<<cases<<" cases, "<<assertions<<" assertions, "<<failures<<" failures\n";return failures?42:0;
}
'''
with tempfile.TemporaryDirectory(prefix='orca-device-selection-') as directory:
    cpp=Path(directory)/'fixture.cpp';exe=Path(directory)/'fixture'
    cpp.write_text(prelude+methods+'\nnamespace GUI {\n'+monitor_methods+'\n}\n'+cases)
    subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)],check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
