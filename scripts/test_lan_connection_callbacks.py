"""Compile LAN callback, device selection, and print dialog code with offline adapters.
No wx loop, vendor SDK, printer, credential or real configuration is used.
"""
from pathlib import Path
import argparse, subprocess, sys, json, hashlib, tempfile
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source-root',type=Path,default=Path(__file__).resolve().parents[1])
parser.add_argument('--callback-source-root',type=Path)
parser.add_argument('--selection-source-root',type=Path)
parser.add_argument('--artifacts',type=Path)
parser.add_argument('--label',default='candidate')
args=parser.parse_args();S=args.source_root;tag=args.label
scratch=tempfile.TemporaryDirectory(prefix='orca-lan-callback-') if args.artifacts is None else None
E=args.artifacts or Path(scratch.name);E.mkdir(parents=True,exist_ok=True)
callback_root=args.callback_source_root or S;selection_root=args.selection_source_root or S
def balanced(text,signature):
 start=text.index(signature);left=text.index('{',start);depth=1;end=left+1
 while depth:
  depth+=(text[end]=='{')-(text[end]=='}');end+=1
 return text[start:end]
def callback(text):
 start=text.index('        m_agent->set_on_local_connect_fn(',text.index('void GUI_App::init_networking_callbacks()'));end=text.index('        auto message_arrive_fn',start)
 return text[start:end].strip()
source=(callback_root/'src/slic3r/GUI/GUI_App.cpp').read_text();selection=(selection_root/'src/slic3r/GUI/DeviceCore/DevManager.cpp').read_text()
print_dialog=(S/'src/slic3r/GUI/SelectMachine.cpp').read_text()
send_dialog=(S/'src/slic3r/GUI/SendToPrinter.cpp').read_text()
prelude=r'''
#if __has_include("slic3r/GUI/DeviceCore/LanConnection.hpp")
#include "slic3r/GUI/DeviceCore/LanConnection.hpp"
#endif
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <sstream>
#include <iostream>
#include <stdexcept>
#define BBL_RELEASE_TO_PUBLIC 1
#define _L(s) s
constexpr int BAMBU_NETWORK_SUCCESS = 0;
constexpr int BAMBU_NETWORK_ERR_INVALID_HANDLE = -1;
constexpr int BAMBU_NETWORK_ERR_CONNECT_FAILED = -2;
constexpr int BAMBU_NETWORK_ERR_DISCONNECT_FAILED = -3;
constexpr int wxNOT_FOUND = -1;
constexpr int wxID_ANY = -1;
std::ostringstream log_sink;
#define BOOST_LOG_TRIVIAL(level) log_sink
struct wxString : std::string {
 using std::string::string;
 static wxString FromUTF8(const std::string& text) { return wxString(text.c_str()); }
 template<class... T> static wxString Format(const char*, T...) { return wxString("fixture message"); }
};
std::string from_u8(const std::string& s){return s;}
struct wxCommandEvent {int code=-99;std::string device;explicit wxCommandEvent(int){} void SetInt(int x){code=x;} void SetString(const std::string& x){device=x;}};
constexpr int EVT_CONNECT_LAN_MODE_PRINT=1;
struct Dialog {};
unsigned posted=0;
void wxPostEvent(Dialog*,const wxCommandEvent&){++posted;}
namespace Slic3r {
namespace GUI {}
using namespace GUI;
enum ConnectStatus {ConnectStatusOk=0,ConnectStatusFailed=1,ConnectStatusLost=2};
struct MachineObject {
 std::string id,mode="lan";bool connecting=false,connected=false;unsigned resets=0,connects=0,pushes=0,versions=0,cleared=0;bool last_ssl=false;
 int connect_result = BAMBU_NETWORK_SUCCESS;
 struct Nozzle {std::vector<int> checked_filament;};std::map<int,Nozzle> m_nozzle_filament_data;
 explicit MachineObject(std::string x):id(x){}
 std::string connection_type()const{return mode;}bool is_lan_mode_printer()const{return mode=="lan";}
 bool get_lan_mode_connection_state()const{return connecting;}void set_lan_mode_connection_state(bool x){connecting=x;}
 bool is_connected()const{return connected;}void reset(){++resets;connected=false;}
 void reset_update_time(){}int connect(bool ssl){++connects;last_ssl=ssl;return connect_result;}
 bool local_use_ssl=true;std::string get_dev_id()const{return id;}std::string get_dev_name()const{return id;}
 bool has_access_right() const { return true; }
 void command_request_push_all(bool=false){++pushes;}void command_get_version(){++versions;}void set_access_code(const std::string&){++cleared;}
};
struct Agent {
 unsigned disconnects=0,cloud_selections=0;std::function<void(int,std::string,std::string)> cb;
 int disconnect_result = BAMBU_NETWORK_SUCCESS;
 int disconnect_printer(){++disconnects;return disconnect_result;}void set_user_selected_machine(const std::string&){++cloud_selections;}
 void set_on_local_connect_fn(std::function<void(int,std::string,std::string)> f){cb=std::move(f);}
};
struct DeviceManager {
 Agent* m_agent;bool m_auto_restore_attempted=false;std::string selected_machine;std::map<std::string,MachineObject*> machines;unsigned selections_changed=0,remembered=0,lost=0;
 explicit DeviceManager(Agent* a):m_agent(a){}
 auto get_my_machine_list(){return machines;}
 MachineObject* get_my_machine(const std::string& id){auto p=machines.find(id);return p==machines.end()?nullptr:p->second;}
 MachineObject* get_selected_machine(){return get_my_machine(selected_machine);}
 void OnSelectedMachineChanged(const std::string&,const std::string&){++selections_changed;}
 void OnSelectedMachineLost(){++lost;}
 void record_user_last_machine(const std::string&){++remembered;}
 bool set_selected_machine(std::string,bool=true);
};
struct App {
 Agent* m_agent;DeviceManager* m_device_manager;bool closing=false;unsigned dialogs=0,retries=0;Dialog dialog;bool has_dialog=true;std::vector<std::function<void()>> pending;
 void* mainframe = nullptr;
 App(Agent* a,DeviceManager* d):m_agent(a),m_device_manager(d){}
 bool is_closing()const{return closing;}template<class F>void CallAfter(F f){pending.emplace_back(f);}
 void flush(){auto q=std::move(pending);pending.clear();for(auto& f:q)f();}
 App* plater(){return this;}Dialog* get_select_machine_dialog(){return has_dialog?&dialog:nullptr;}
 DeviceManager* getDeviceManager(){return m_device_manager;}
 void show_dialog(const wxString&){++dialogs;}void on_start_subscribe_again(const std::string&){++retries;}
 void register_callback();
};
App* active_app=nullptr;namespace GUI {App& wxGetApp(){return *active_app;}}

namespace GUI {
enum class PrintDialogStatus { PrintStatusInit, PrintStatusInvalidPrinter };

struct Widget {
 int selection = 1;
 bool enabled = true;
 int GetSelection() const { return selection; }
 void SetSelection(int value) { selection = value; }
 bool IsEnabled() const { return enabled; }
 void Enable() { enabled = true; }
 void Disable() { enabled = false; }
 void Show(bool=true) {}
 void Hide() {}
 void reset() {}
 void clear() {}
 void Refresh() {}
 void Update() {}
};

struct PrinterBox {
 Widget picker;
 Widget* GetPrinterComboBox() { return &picker; }
};

struct ConnectPrinterDialog {
 ConnectPrinterDialog(void*, int, const char*) {}
 void set_machine_object(MachineObject*) {}
 int ShowModal() { return 0; }
};

struct PrintDialogFixture {
 std::vector<MachineObject*> m_list;
 std::string m_printer_last_select;
 Widget button, storage, spare;
 Widget* m_button_ensure = &button;
 Widget* m_storage_panel = &storage;
 PrintDialogStatus status = PrintDialogStatus::PrintStatusInit;
 unsigned status_refreshes = 0;

 void show_status(PrintDialogStatus value) { status = value; button.Disable(); }
 void update_show_status() { ++status_refreshes; }
};

struct SelectMachineDialog : PrintDialogFixture {
 PrinterBox box;
 PrinterBox* m_printer_box = &box;
 Widget* m_status_bar = &spare;
 Widget* m_link_edit_nozzle = &spare;
 Widget* m_mapping_sugs_sizer = &spare;
 Widget* m_change_filament_times_sizer = &spare;
 Widget* m_txt_change_filament_times = &spare;
 Widget m_pre_print_checker;
 int m_timeout_count = 0;
 int s_nozzle_mapping_last_request_time = 0;
 bool m_ams_mapping_res = false;
 bool m_ams_mapping_valid = false;
 bool m_check_flag = false;
 std::vector<int> m_ams_mapping_result;

 Widget& chooser() { return box.picker; }
 void clear_nozzle_mapping() {}
 void update_print_status_msg() {}
 void on_selection_changed(wxCommandEvent&);
 void Enable_Send_Button(bool);
};

struct SendToPrinterDialog : PrintDialogFixture {
 Widget picker;
 Widget* m_comboBox_printer = &picker;
 int timeout_count = 0;

 Widget& chooser() { return picker; }
 void Reset() {}
 void update_storage_list(const std::vector<std::string>&) {}
 void on_selection_changed(wxCommandEvent&);
 void Enable_Send_Button(bool);
};
}
'''
cases=r'''
}
using namespace Slic3r;
using namespace Slic3r::GUI;
unsigned assertions=0,failures=0,count=0;
void check(bool ok,const char* msg){++assertions;if(!ok)throw std::runtime_error(msg);}
struct Setup {Agent agent;DeviceManager dev{&agent};MachineObject a{"a"},b{"b"};App app{&agent,&dev};Setup(){active_app=&app;posted=0;dev.machines={{"a",&a},{"b",&b}};dev.selected_machine="a";app.register_callback();}};
template<class F>void test(const std::string& name,F f){++count;try{Setup s;f(s);}catch(const std::exception& e){++failures;std::cerr<<name<<": "<<e.what()<<"\n";}}
#if TEST_REJECTED_LAN_SELECTION
template<class DialogType>
void test_dialog_selection(const std::string& name)
{
 for (const bool disconnect_fails : {true, false}) {
  test(name + (disconnect_fails ? " rejects a failed disconnect" : " rejects a failed connect"), [=](Setup& s) {
   s.a.connected = true;
   s.b.connected = true; // Cached data must not make a rejected printer usable.
   if (disconnect_fails) s.agent.disconnect_result = BAMBU_NETWORK_ERR_DISCONNECT_FAILED;
   else s.b.connect_result = BAMBU_NETWORK_ERR_CONNECT_FAILED;
   DialogType dialog;
   dialog.m_list = {&s.a, &s.b};
   dialog.m_printer_last_select = "a";
   wxCommandEvent evt(0);
   dialog.on_selection_changed(evt);
   check(dialog.m_printer_last_select.empty(), "rejected printer stayed the dialog target");
   check(dialog.chooser().GetSelection() == wxNOT_FOUND, "cannot retry the same printer in the chooser");
   check(dialog.status == PrintDialogStatus::PrintStatusInvalidPrinter, "dialog did not enter the invalid selection state");
   check(!dialog.button.IsEnabled(), "Send stayed enabled");
   check(dialog.status_refreshes == 0, "rejected printer was polled for readiness");
   check(s.b.pushes == 0, "rejected printer was queried for status");
   check(s.b.versions == 0, "rejected printer was queried for version");
   check(s.dev.selected_machine == (disconnect_fails ? "a" : ""), "active printer did not reflect the disconnect result");
   dialog.Enable_Send_Button(true); // A delayed result must not re-enable Send without a target.
   check(!dialog.button.IsEnabled(), "a late result enabled Send for a cleared target");

   s.agent.disconnect_result = BAMBU_NETWORK_SUCCESS;
   s.b.connect_result = BAMBU_NETWORK_SUCCESS;
   dialog.chooser().SetSelection(1);
   dialog.on_selection_changed(evt);
   check(dialog.m_printer_last_select == "b", "accepted retry did not set the dialog target");
   check(s.b.connecting, "accepted retry is not pending");
   check(dialog.status_refreshes == 1, "accepted retry did not resume status checks");
   check(s.b.pushes == 0, "status was requested before LAN connection acceptance callback");
   check(s.b.versions == 0, "version was requested before LAN connection acceptance callback");
   s.agent.cb(ConnectStatusOk, "b", "");
   s.app.flush();
   check(s.b.pushes == 1, "successful connection did not request status");
   check(s.b.versions == 1, "successful connection did not request version");
  });
 }

 test(name + " keeps the already-selected printer", [](Setup& s) {
  s.a.connected = true;
  DialogType dialog;
  dialog.m_list = {&s.a};
  dialog.chooser().SetSelection(0);
  wxCommandEvent evt(0);
  dialog.on_selection_changed(evt);
  check(dialog.m_printer_last_select == "a", "dialog lost the current printer");
  check(s.agent.disconnects == 0, "dialog disconnected the current printer");
  check(s.a.connects == 0, "dialog reconnected the current printer");
  check(s.a.pushes == 1, "current printer was not queried for status");
  check(s.a.versions == 1, "current printer was not queried for version");
 });
}
#endif
int main(){
 for(int state:{0,1,2,42}) test("queued old LAN event cannot affect the newly selected printer "+std::to_string(state),[=](Setup& s){
  s.a.connecting=true;s.agent.cb(state,"a","1");s.dev.set_selected_machine("b",false);auto disconnects=s.agent.disconnects;auto connects=s.b.connects;auto pending=s.b.connecting;s.app.flush();
  check(s.dev.selected_machine=="b","stale event cleared the new selection");check(s.agent.disconnects==disconnects,"stale event disconnected new printer");check(s.b.connects==connects,"stale event reconnected new printer");check(s.a.pushes==0,"stale success queried old printer");check(s.a.versions==0,"stale success requested old version");check(posted==0,"stale event posted obsolete UI result");check(!s.a.connecting,"old pending flag blocks later chooser selection");check(s.b.connecting==pending,"stale cleanup changed current pending state");
 });
 test("same healthy LAN printer is retained after success clears the pending flag",[](Setup& s){s.a.connected=true;s.a.connecting=false;s.dev.set_selected_machine("a");check(s.agent.disconnects==0,"healthy connection disconnected");check(s.a.connects==0,"healthy connection restarted");check(s.a.resets==0,"healthy state reset");check(s.dev.remembered==1,"explicit viewing preference not retained");});
 test("a connected LAN selection remains valid while its flag is pending",[](Setup& s){s.a.connected=true;s.a.connecting=true;s.dev.set_selected_machine("a",false);check(s.agent.disconnects==0,"connected LAN disconnected");check(s.a.connects==0,"connected LAN restarted");check(s.dev.remembered==0,"automatic selection altered viewing preference");});
 test("a disconnected LAN printer can still be retried",[](Setup& s){s.a.connected=false;s.a.connecting=false;s.dev.set_selected_machine("a");check(s.agent.disconnects==1,"disconnected retry did not reset old client");check(s.a.connects==1,"disconnected retry missing");check(s.a.connecting,"retry not marked pending");});
 test("an explicit retry while not connected retains the existing policy",[](Setup& s){s.a.connected=false;s.a.connecting=true;s.dev.set_selected_machine("a");check(s.a.connects==1,"pending disconnected selection retry changed");});
 test("current successful LAN result still queries and updates the dialog",[](Setup& s){s.a.connecting=true;s.agent.cb(0,"a","");s.app.flush();check(s.a.pushes==1,"current push request lost");check(s.a.versions==1,"current version request lost");check(!s.a.connecting,"current pending flag not cleared");check(posted==1,"current dialog result lost");});
 for(auto msg:{"1","5"})test(std::string("current LAN failure retains handling ")+msg,[=](Setup& s){s.agent.cb(1,"a",msg);s.app.flush();check(s.dev.selected_machine.empty(),"current failure did not clear selection");check(s.agent.disconnects==1,"current failed connection not disconnected");check(s.app.dialogs==1,"current failure dialog lost");check(s.a.cleared==(std::string(msg)=="5"?1u:0u),"access reset policy changed");});
 test("current LAN loss still clears and disconnects the selected printer",[](Setup& s){s.agent.cb(2,"a","");s.app.flush();check(s.dev.selected_machine.empty(),"current loss not handled");check(s.agent.disconnects==1,"current loss did not disconnect");check(posted==1,"loss dialog result lost");});
 for(int state:{0,1,2,42})test("cloud result handling is unchanged "+std::to_string(state),[=](Setup& s){s.a.mode="cloud";s.dev.selected_machine="b";s.agent.cb(state,"a","1");s.app.flush();check(s.dev.selected_machine=="b","cloud event changed selection");check(s.agent.disconnects==0,"cloud event disconnected LAN");check(posted==1,"cloud result suppressed");});
 test("callbacks arriving during shutdown are ignored",[](Setup& s){s.app.closing=true;s.agent.cb(2,"a","");check(s.app.pending.empty(),"shutdown callback queued");check(s.dev.selected_machine=="a","shutdown changed selection");});
 test("shutdown after queueing cancels the callback",[](Setup& s){s.agent.cb(2,"a","");s.app.closing=true;s.app.flush();check(s.dev.selected_machine=="a","queued shutdown changed selection");check(s.agent.disconnects==0,"queued shutdown disconnected");});
 test("unknown device callback does not change selection",[](Setup& s){s.agent.cb(2,"missing","");s.app.flush();check(s.dev.selected_machine=="a","unknown event changed selection");check(s.agent.disconnects==0,"unknown event disconnected");});
 test("current success works without a selection dialog",[](Setup& s){s.app.has_dialog=false;s.agent.cb(0,"a","");s.app.flush();check(s.a.pushes==1,"headless current update lost");check(posted==0,"missing dialog was dereferenced");});
#if TEST_REJECTED_LAN_SELECTION
 test("current LAN loss clears selection when disconnect is rejected",[](Setup& s){
  s.a.connecting=true;s.agent.disconnect_result=BAMBU_NETWORK_ERR_DISCONNECT_FAILED;s.agent.cb(2,"a","");s.app.flush();
  check(s.dev.selected_machine.empty(),"current loss retained selection");
  check(!s.a.connecting,"current loss left pending flag set");
  check(posted==1,"current loss omitted the UI result");
 });
 test_dialog_selection<SelectMachineDialog>("Print dialog");
 test_dialog_selection<SendToPrinterDialog>("Send dialog");
#endif
 std::cout<<count<<" cases, "<<assertions<<" assertions, "<<failures<<" failures\n";return failures?42:0;
}
'''
dialog_bodies = '\n'.join(
    balanced(text, f'void {name}::{method}(')
    for name, text in [('SelectMachineDialog', print_dialog), ('SendToPrinterDialog', send_dialog)]
    for method in ('on_selection_changed', 'Enable_Send_Button')
)
cpp=E/(tag+'.cpp');exe=E/(tag+'-tests')
cpp.write_text(prelude+balanced(selection,'bool DeviceManager::set_selected_machine(')
               +'\nvoid App::register_callback(){\n'+callback(source)+'\n}\n'
               +'\nnamespace GUI {\n'+dialog_bodies+'\n}\n'+cases)
cmd = [
    '/usr/bin/c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
    '-Wno-sign-compare', '-Wno-unused-parameter', '-Wno-unused-variable',
    f'-DTEST_REJECTED_LAN_SELECTION={int("GUI::start_lan_connection(" in selection)}',
    *[f'-I{root / "src"}' for root in (callback_root, selection_root, S)],
    str(cpp), '-o', str(exe),
]
with (E/(tag+'-build.log')).open('w') as f:r=subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT)
if r.returncode:print((E/(tag+'-build.log')).read_text()[-1500:]);raise SystemExit(r.returncode)
r=subprocess.run([str(exe)],capture_output=True,text=True);(E/(tag+'-run.log')).write_text(r.stdout+r.stderr)
source_paths = [
    callback_root/'src/slic3r/GUI/GUI_App.cpp', selection_root/'src/slic3r/GUI/DeviceCore/DevManager.cpp',
    S/'src/slic3r/GUI/SelectMachine.cpp', S/'src/slic3r/GUI/SendToPrinter.cpp',
]
(E/(tag+'-result.json')).write_text(json.dumps({'source':str(S),'source_sha256':{str(path):hashlib.sha256(path.read_bytes()).hexdigest() for path in source_paths},'compile_exit':0,'test_exit':r.returncode,'output':r.stdout+r.stderr,'actual_bodies_extracted':True,'real_network_or_wx_loop':False},indent=2)+'\n')
print(r.stdout+r.stderr);raise SystemExit(r.returncode)
