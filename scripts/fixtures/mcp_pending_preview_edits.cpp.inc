// Adapted from the independent R1 source-body reproducer. Synthetic UI/config/file adapters.

#include "slic3r/GUI/Mcp/SliceOwner.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <map>
#include <limits>
#include <memory>
using std::uint64_t;
namespace Slic3r {namespace GUI {namespace Mcp {
struct ExportContext {uint64_t revision=0,run=0;int plate=1;std::string format="gcode",refusal;};
}}}
namespace Mcp=Slic3r::GUI::Mcp;
std::ostringstream log_sink;
#define BOOST_LOG_TRIVIAL(level) log_sink
#define wxASSERT(x) do {if(!(x))throw std::runtime_error("assertion");} while(false)
bool wxIsMainThread(){return true;}
namespace boost {struct format {explicit format(const char*){} template<class T>format& operator%(const T&){return *this;}};std::ostream& operator<<(std::ostream& s,const format&){return s;}}
struct ConfigOptionStrings {std::vector<std::string> values;std::string serialize()const{return "constant";}};
struct DynamicPrintConfig {
 std::vector<std::string> keys()const{return {"synthetic-stable-config"};}
 const ConfigOptionStrings* option(const std::string&)const{static ConfigOptionStrings v;return &v;}
 template<class T>const T* option(const char*)const{return nullptr;}
};
enum Type {ColorChange,PausePrint,ToolChange,Template,Custom,Unknown};
constexpr int ptFFF=0,ModelInstancePVS_Partly_Outside=1;
constexpr int EVT_CUSTOMEVT_TICKSCHANGED=1;
struct wxCommandEvent {int value=0;wxCommandEvent(int v):value(v){}wxCommandEvent(int,int){}int GetInt(){return value;}void SetInt(int v){value=v;}};
std::vector<int> queued_events;
std::vector<std::unique_ptr<wxCommandEvent>> allocated_events;
template<class Canvas>void wxPostEvent(Canvas*,const wxCommandEvent& e){queued_events.push_back(e.value);allocated_events.emplace_back(const_cast<wxCommandEvent*>(&e));}
struct ObjectFilamentResults { std::vector<int> filaments; };
struct Slider {int ticks=9;bool pending=true;Type type=ColorChange;
 int GetTicksValues(){return ticks;}bool is_need_post_tick_event(){return pending;}
 Type get_post_tick_event_type(){return type;}void reset_post_tick_event(){pending=false;}};
using IMSlider=Slider;
struct Viewer {Slider slider;Slider* get_layers_slider(){return &slider;}};
struct Gizmos {bool is_in_editing_mode(){return false;}};
struct Canvas {int GetId(){return 1;}Viewer viewer;Gizmos gizmos;int check_volumes_outside_state(ObjectFilamentResults*){return 0;}bool is_initialized(){return true;}void render(bool){}Viewer& get_gcode_viewer(){return viewer;}Gizmos& get_gizmos_manager(){return gizmos;}};
struct View {Canvas canvas;Canvas* get_canvas3d(){return &canvas;}bool is_dragging(){return false;}};
struct Preview:View {unsigned reloads=0,dirty=0;void reload_print(){++reloads;}void set_as_dirty(){++dirty;}std::function<void()> reenter;void on_tick_changed(Type){if(reenter)reenter();reload_print();}};
struct Plate {bool valid=true;int index=0;DynamicPrintConfig cfg;bool is_slice_result_valid(){return valid;}bool has_printable_instances(){return true;}int get_index(){return index;}void update_slice_result_valid_state(bool v){valid=v;}const DynamicPrintConfig* config(){return &cfg;}std::string get_gcode_filename(){return "synthetic-unchanged-file";}};
using PartPlate=Plate;
struct Plates {Plate plate;Plate* get_curr_plate(){return &plate;}int get_curr_plate_index(){return 0;}void select_plate(int){}};
struct Print {DynamicPrintConfig cfg;const DynamicPrintConfig& full_print_config()const{return cfg;}};
struct Background {Print print;Plate plate;bool running(){return false;}bool is_export_scheduled(){return false;}bool is_upload_scheduled(){return false;}Plate* get_current_plate(){return &plate;}uint64_t run_id(){return 71;}Print* fff_print(){return &print;}};
struct Timer {bool IsRunning(){return false;}};
struct Worker {bool is_idle(){return true;}};
struct Sidebar {bool has_broken_mixed_filament(){return false;}};
struct Model {std::vector<int> objects{1};std::map<int,int> plates_custom_gcodes;int curr_plate_index=0;};
struct Priv;
struct Plater {
 Priv* p;unsigned reslices=0;bool m_only_gcode=false,m_tracking_popup_menu=false;explicit Plater(Priv* v):p(v){}
 Mcp::ExportContext mcp_export_context()const;Mcp::SliceContext mcp_slice_context()const;
 void mcp_note_preview_edit_queued();void reslice();bool plugins_block_slicing()const{return false;}Model& model();Plates& get_partplate_list();
};
// Synthetic file/config adapter: it checks the same identity fields consumed by the real
// ExportArtifact::current. File replacement is outside this pending-model-edit case.
struct Artifact {
 Mcp::ExportContext saved;std::string fingerprint,source;
 Mcp::ExportContext context()const{return saved;}
 bool current(const Mcp::ExportContext& c,const std::string& f,const std::string& s)const{return c.revision==saved.revision && c.run==saved.run && c.plate==saved.plate && c.format==saved.format && f==fingerprint && s==source;}
};
struct Priv {
 View view;View* view3D=&view;Preview preview_object;Preview* preview=&preview_object;Sidebar sidebar_object;Sidebar* sidebar=&sidebar_object;
 Background background_process;Model model;Plates partplate_list;Timer background_process_timer,auto_reslice_timer;Worker m_worker;
 bool m_is_slicing=false,m_slice_all=false,mcp_export_enabled=true,mcp_exporting=false,m_is_publishing=false,auto_reslice_pending=false,m_need_update=false,mcp_plate_indeterminate=false;
 size_t mcp_preview_edits_queued=0;bool mcp_preview_editing=false;Canvas* m_canvas=&preview_object.canvas;
 int printer_technology=ptFFF,calculator_mutation_depth=0,process_completed_with_error=-1;
 Mcp::SliceOwner mcp_slice_owner;Artifact mcp_export_artifact;Plater plater{this};Plater* q=&plater;
 void reset_gcode_toolpaths(){}void update_fff_scene_only_shells(){}void set_plater_dirty(bool){}void set_need_update(bool v){m_need_update=v;}bool need_update()const{return m_need_update;}
 std::function<void()> navigation(bool no_slice);void tick(wxCommandEvent& event);void post_ticks();
 Priv();
};
Model& Plater::model(){return p->model;}Plates& Plater::get_partplate_list(){return p->partplate_list;}
void Plater::reslice(){++reslices;p->mcp_slice_owner.changed();}
struct Presets {DynamicPrintConfig full_config(bool)const{return {};}bool is_bbl_vendor(){return false;}};
struct AppConfig {std::string get(const char*){return "0";}bool get_bool(const char*){return false;}};
struct MainFrame {enum class SlicePrintEventType{eEventSliceUpdate};void update_slice_print_status(SlicePrintEventType,bool,bool){}};
struct App {Presets presets;AppConfig cfg;MainFrame frame;Presets* preset_bundle=&presets;AppConfig* app_config=&cfg;MainFrame* mainframe=&frame;Plater* selected=nullptr;bool is_editor(){return true;}bool is_closing(){return false;}bool is_recreating_gui(){return false;}Plater* plater(){return selected;}};
App& wxGetApp(){static App app;return app;}

// NATIVE_BODIES

unsigned cases=0,assertions=0,failures=0;
void check(bool ok,const char* why){++assertions;if(!ok)throw std::runtime_error(why);}
template<class F>void test(const std::string& label,F f){++cases;try{Priv p;queued_events.clear();allocated_events.clear();f(p);}catch(const std::exception& e){++failures;std::cerr<<label<<": "<<e.what()<<'\n';}allocated_events.clear();}
void deliver(Priv& p,Type type){wxCommandEvent event{int(type)};p.tick(event);}
int main(){
 for(Type type:{ColorChange,Unknown,PausePrint,ToolChange,Custom,Template})test("timeline edit refuses stale export "+std::to_string(int(type)),[=](Priv& p){
  auto revision=p.mcp_slice_owner.revision();deliver(p,type);
  check(p.model.plates_custom_gcodes[0]==9,"model edit was not applied");
  check(p.mcp_slice_owner.revision()>revision,"edit did not invalidate revision");
  check(!p.plater.mcp_export_context().refusal.empty(),"edited artifact still admitted");
  check(p.plater.mcp_slice_context().refusal=="native_update_pending","pending edit not refused");
  check(!p.mcp_preview_editing,"active flag not restored");
  p.m_need_update=false;
  check(!p.plater.mcp_export_context().refusal.empty(),"clearing update flag restored stale artifact");
  p.navigation(false)();check(p.plater.reslices==1,"edited navigation reused old result");
 });
 test("removing the last marker invalidates old export",[](Priv& p){p.model.plates_custom_gcodes[0]=9;p.preview->canvas.viewer.slider.ticks=0;deliver(p,Unknown);check(p.model.plates_custom_gcodes[0]==0,"marker not removed");p.m_need_update=false;check(!p.plater.mcp_export_context().refusal.empty(),"removed marker kept export eligibility");});
 test("no edit preserves current export",[](Priv& p){check(p.plater.mcp_export_context().refusal.empty(),"initial context refused");p.navigation(false)();check(p.plater.reslices==0,"no edit navigation resliced");check(p.mcp_slice_owner.artifact_current(71),"no edit lost ownership");});
 test("nested GUI request refuses while handler is active",[](Priv& p){bool seen=false;p.preview->reenter=[&]{seen=true;p.m_need_update=false;check(p.mcp_preview_editing,"active edit guard absent");check(p.plater.mcp_slice_context().refusal=="native_update_pending","nested slice admitted");check(!p.plater.mcp_export_context().refusal.empty(),"nested export admitted");};deliver(p,ColorChange);check(seen,"nested callback not exercised");check(!p.mcp_preview_editing,"nested guard leaked");check(!p.plater.mcp_export_context().refusal.empty(),"finished edit restored ownership");});
 test("exception restores active guard and keeps edit stale",[](Priv& p){p.preview->reenter=[] {throw std::runtime_error("fixture");};try{deliver(p,Unknown);}catch(const std::runtime_error&){}check(!p.mcp_preview_editing,"exception left active flag");check(!p.mcp_slice_owner.artifact_current(71),"exception retained artifact");});
 test("posted edit remains pending after slider flag resets",[](Priv& p){auto old=p.mcp_slice_owner.revision();p.post_ticks();check(queued_events.size()==1,"tick not posted");check(!p.preview->canvas.viewer.slider.pending,"slider flag did not reset");check(p.mcp_preview_edits_queued==1,"posted edit not counted");check(p.mcp_slice_owner.revision()>old,"post did not revoke ownership");check(p.plater.mcp_slice_context().refusal=="native_update_pending","posted edit admitted before handler");deliver(p,ColorChange);check(p.mcp_preview_edits_queued==0,"posted edit not consumed");check(!p.mcp_preview_editing,"handler guard leaked");});
 test("multiple posted edits remain refused until both delivered",[](Priv& p){p.post_ticks();p.preview->canvas.viewer.slider.pending=true;p.post_ticks();check(p.mcp_preview_edits_queued==2,"multiple posts lost");deliver(p,ColorChange);p.m_need_update=false;check(p.mcp_preview_edits_queued==1,"one delivery cleared all posts");check(p.plater.mcp_slice_context().refusal=="native_update_pending","second queued edit admitted");deliver(p,Unknown);check(p.mcp_preview_edits_queued==0,"second post not consumed");});
 test("pending edit with untracked source still refuses admission",[](Priv& p){p.m_need_update=true;check(p.plater.mcp_slice_context().refusal=="native_update_pending","pending flag omitted");});
 std::cout<<cases<<" cases, "<<assertions<<" assertions, "<<failures<<" failures\n";return failures?42:0;
}
