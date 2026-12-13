// Actual production bodies are inserted below. All wx/config/worker objects here
// are synthetic adapters; native event-loop and file persistence need later GUI tests.
#include "slic3r/GUI/Mcp/PlateActionCore.hpp"
#include "slic3r/GUI/Mcp/SliceOwner.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>
namespace Mcp = Slic3r::GUI::Mcp;
using std::uint64_t;
std::ostringstream log_sink;
#define BOOST_LOG_TRIVIAL(level) log_sink
#define wxASSERT(x) do{if(!(x))throw std::runtime_error("assertion");}while(false)
bool wxIsMainThread(){return true;}
namespace boost {struct format{explicit format(const char*){}template<class T>format& operator%(const T&){return *this;}};std::ostream& operator<<(std::ostream& o,const format&){return o;}}
struct ConfigOptionStrings {std::vector<std::string> values;std::string value;std::string serialize()const{return value;}};
struct DynamicPrintConfig {
    std::map<std::string,ConfigOptionStrings> data;
    std::vector<std::string> keys()const{std::vector<std::string> out;for(const auto& kv:data)out.push_back(kv.first);return out;}
    const ConfigOptionStrings* option(const std::string& key)const{return &data.at(key);}
    template<class T>const T* option(const char*)const{return nullptr;}
};
struct ID {uint64_t id=1;};
struct Model {ID key;ID id()const{return key;}};
constexpr int ptFFF=0;
struct PrintBase {using ApplyStatus=int;static constexpr int APPLY_STATUS_INVALIDATED=1;};
using Print=PrintBase;
struct GCodeResult {std::vector<int> moves{1};};
struct Plate {
    ID key;DynamicPrintConfig cfg;bool valid=true,printable=true;GCodeResult result;PrintBase print;
    ID id()const{return key;}DynamicPrintConfig* config(){return &cfg;}
    bool is_slice_result_valid()const{return valid;}bool has_printable_instances()const{return printable;}
    void update_slice_result_valid_state(bool v){valid=v;}
    void get_print(PrintBase** p,GCodeResult** g,void*){*p=&print;*g=&result;}
    std::vector<int> get_real_filament_maps(const DynamicPrintConfig&){return {0,1};}
    std::vector<int> get_filament_volume_maps(){return {};}
};
using PartPlate=Plate;
struct BackgroundSlicingProcess {
    enum State{STATE_INITIAL,STATE_IDLE,STATE_STARTED,STATE_RUNNING,STATE_FINISHED,STATE_CANCELED,STATE_EXIT,STATE_EXITED};
    State current=STATE_IDLE;uint64_t run=71;bool exporting=false,uploading=false,invalidated=false;Plate* plate=nullptr;DynamicPrintConfig applied;
    State state()const{return current;}bool running()const{return current!=STATE_IDLE&&current!=STATE_INITIAL;}
    bool is_export_scheduled()const{return exporting;}bool is_upload_scheduled()const{return uploading;}
    uint64_t run_id()const{return run;}bool can_switch_print()const{return current!=STATE_RUNNING;}
    int apply(const Model&,DynamicPrintConfig config){for(const auto& kv:plate->cfg.data)config.data[kv.first]=kv.second;applied=config;return invalidated?1:0;}
};
struct Plates {
    static constexpr unsigned MAX_PLATES_COUNT=36;
    std::vector<Plate> plates=std::vector<Plate>(3);int selected=0;
    Plates(){for(size_t i=0;i<plates.size();++i)plates[i].key.id=101+i;}
    int get_plate_count()const{return int(plates.size());}int get_curr_plate_index()const{return selected;}
    Plate* get_plate(int i){return i<0||i>=int(plates.size())?nullptr:&plates[i];}
    Plate* get_curr_plate(){return get_plate(selected);}
    int select_plate(int i){if(!get_plate(i))return -1;selected=i;return 0;}
    GCodeResult* get_current_slice_result(){return &get_curr_plate()->result;}
    void update_slice_context_to_current_plate(BackgroundSlicingProcess& b){b.plate=get_curr_plate();}
};
using PartPlateList=Plates;
struct Gizmos {
    enum EType {Undefined,Move,BrimEars};
    bool editing=false;EType current=Undefined;
    mutable unsigned legacy_queries=0,model_updates=0;unsigned cleanup_closed=0;
    EType get_current_type()const{return editing?Move:current;}
    // Match the real legacy helper: it always returns false and updates BrimEars.
    bool is_in_editing_mode()const{++legacy_queries;if(current==BrimEars)++model_updates;return false;}
};
using GLGizmosManager=Gizmos;
struct Canvas {Gizmos gizmos;void render(){}Gizmos& get_gizmos_manager(){return gizmos;}};
struct View {Canvas canvas;bool dragging=false;bool is_dragging()const{return dragging;}Canvas* get_canvas3d(){return &canvas;}};
struct Preview {void update_gcode_result(GCodeResult*){}};
struct Timer {bool running=false;bool IsRunning()const{return running;}};
struct Worker {bool idle=true;bool is_idle()const{return idle;}};
struct Sidebar {bool broken=false;bool has_broken_mixed_filament()const{return broken;}};
struct MainFrame {enum Event{eEventPlateUpdate};void update_slice_print_status(Event,bool,bool=false){}};
struct Presets {int extruders=1;DynamicPrintConfig cfg,project_config;
    int get_printer_extruder_count()const{return extruders;}
    std::vector<int> get_default_nozzle_volume_types_for_filaments(const std::vector<int>&){return {0,0};}
    DynamicPrintConfig full_config(bool,const std::vector<int>& = {},const std::vector<int>& = {})const{return cfg;}
};
struct AppConfig {bool background=false,automatic=false;std::string get(const char*)const{return background?"1":"0";}bool get_bool(const char*)const{return automatic;}};
struct Plater;
struct App {Presets bundle;AppConfig config;Presets* preset_bundle=&bundle;AppConfig* app_config=&config;Plater* owner=nullptr;bool closing=false,recreating=false;bool is_closing()const{return closing;}bool is_recreating_gui()const{return recreating;}Plater* plater(){return owner;}};
App& wxGetApp(){static App app;return app;}
bool modal=false;
namespace Slic3r {namespace GUI {namespace Mcp {bool native_modal_open(){return ::modal;}}}}
struct Priv;
struct Plater {
    Priv* p;bool m_only_gcode=false,m_tracking_popup_menu=false,prepare=true,throw_selection=false,fail_selection=false;
    bool canvas_selected=false;
    unsigned snapshots=0,reslices=0,ams_checks=0,deselections=0;explicit Plater(Priv* v):p(v){}
    Mcp::PlateContext mcp_plate_context()const;Mcp::PlateResult mcp_select_plate(const Mcp::PlateActionCore::Start&);
    Mcp::SliceContext mcp_slice_context()const;
    bool mcp_plate_selecting()const;bool mcp_plate_notifications_guarded()const;
    int select_plate(int,bool=false);int select_sliced_plate(int i);
    void take_snapshot(const char*);Model& model()const;Plates& get_partplate_list();
    bool is_view3D_shown()const{return prepare;}bool is_preview_shown()const{return !prepare;}
    Canvas* canvas3D();void validate_current_plate(bool& fits,bool& error){fits=true;error=false;}
    void reload_print(){}void reset_gcode_toolpaths(){}bool check_ams_status(bool){++ams_checks;return true;}
    void reslice();void deselect_all();bool plugins_block_slicing()const{return false;}
};
enum ItemType{itPlate=1,itObject=2};
struct ObjectDataViewModelNode {int index=0,kind=itPlate;mutable unsigned type_reads=0;int GetType()const{++type_reads;return kind;}int GetPlateIdx()const{return index;}};
struct Item {ObjectDataViewModelNode* node=nullptr;void* GetID()const{return node;}bool operator==(const Item& b)const{return node==b.node;}bool operator!=(const Item& b)const{return !(*this==b);}};
using wxDataViewItem=Item;
struct Event {Item item;Item GetItem()const{return item;}};
struct TreeModel {ObjectDataViewModelNode nodes[36];TreeModel(){for(int i=0;i<36;++i)nodes[i].index=i;}Item GetItemByPlateId(int i){return {&nodes[i]};}};
struct ObjectList {
    TreeModel model;TreeModel* m_objects_model=&model;Item selected;bool defer=false;unsigned object_updates=0;std::vector<Item> queued;std::function<void()> reenter;
    Item GetSelection()const{return selected;}void UnselectAll(){selected={};}
    void Select(Item item){selected=item;if(reenter)reenter();if(defer)queued.push_back(item);else{Event e{item};event(e);}}
    void event(Event&);void on_plate_selected(int);void selection_changed(){++object_updates;}
    void drain(){const auto events=queued;queued.clear();for(auto item:events){Event e{item};event(e);}}
};
struct SimpleEvent {explicit SimpleEvent(int){}};
constexpr int EVT_GLCANVAS_PLATE_SELECT=1;
struct Artifact {bool available=true;void clear(){available=false;}};
struct CalculatorMutationGuard {unsigned& depth;explicit CalculatorMutationGuard(unsigned& d):depth(d){++depth;}~CalculatorMutationGuard(){--depth;}};
struct Priv {
    Plates partplate_list;Model model;BackgroundSlicingProcess background_process;View view;View* view3D=&view;Preview prev;Preview* preview=&prev;
    Sidebar bar;Sidebar* sidebar=&bar;MainFrame frame;MainFrame* main_frame=&frame;Worker m_worker;Timer background_process_timer,auto_reslice_timer;
    Mcp::SliceOwner mcp_slice_owner;Artifact mcp_export_artifact;
    bool mcp_plate_notifications_guarded=false,mcp_plate_indeterminate=false,mcp_exporting=false,m_is_slicing=false,m_slice_all=false,m_is_publishing=false,auto_reslice_pending=false,mcp_preview_editing=false,update=false;
    size_t mcp_preview_edits_queued=0;unsigned calculator_mutation_depth=0,mcp_plate_mutation_depth=0;
    uint64_t calculator_epoch=5;int printer_technology=ptFFF,process_completed_with_error=-1;
    mutable std::string mcp_plate_fingerprint;mutable uint64_t mcp_plate_revision=0;
    Plater plater{this};ObjectList tree;
    bool need_update()const{return update;}void update_print_volume_state(){}void update_fff_scene_only_shells(){}
    void on_plate_selected(SimpleEvent&){tree.on_plate_selected(partplate_list.selected);}
};
bool Plater::mcp_plate_selecting()const{return p->mcp_plate_mutation_depth!=0;}
bool Plater::mcp_plate_notifications_guarded()const{return p->mcp_plate_notifications_guarded;}
Model& Plater::model()const{return p->model;}Plates& Plater::get_partplate_list(){return p->partplate_list;}
Canvas* Plater::canvas3D(){return &p->view.canvas;}
void Plater::deselect_all(){++deselections;if(canvas_selected)take_snapshot("Selection-Remove All!");canvas_selected=false;auto& g=p->view.canvas.gizmos;if(g.get_current_type()!=Gizmos::Undefined){++g.cleanup_closed;g.current=Gizmos::Undefined;g.editing=false;}}
int Plater::select_sliced_plate(int i){
    // NATIVE_SLICED_SELECTION_GUARD
    return select_plate(i,true);
}
void Plater::take_snapshot(const char*){++snapshots;p->mcp_slice_owner.changed();if(throw_selection)throw std::runtime_error("synthetic native fault");if(fail_selection)++p->background_process.run;}
void Plater::reslice(){
    // NATIVE_RESLICE_GUARD
    ++reslices;++p->background_process.run;p->mcp_slice_owner.changed();
}

// NATIVE_BODIES

unsigned cases=0,checks=0,failures=0;
void check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
template<class F>void test(const std::string& name,F run){++cases;try{Priv p;auto& app=wxGetApp();app.bundle=Presets{};app.config=AppConfig{};app.preset_bundle=&app.bundle;app.app_config=&app.config;app.closing=false;app.recreating=false;app.owner=&p.plater;modal=false;p.background_process.plate=p.partplate_list.get_curr_plate();run(p);}catch(const std::exception& e){++failures;std::cerr<<name<<": "<<e.what()<<'\n';}}
Mcp::PlateActionCore::Start request(Priv& p,int plate){return {"one",p.plater.mcp_plate_context(),plate};}
void own(Priv& p){p.mcp_slice_owner.begin();p.mcp_slice_owner.started(71);p.mcp_slice_owner.complete(71,true,false);}
int main(){
    test("same plate is a true ownership preserving no-op",[](Priv& p){own(p);const auto revision=p.mcp_slice_owner.revision();auto r=p.plater.mcp_select_plate(request(p,1));check(r.state=="succeeded","no-op failed");check(!r.changed,"no-op changed");check(p.plater.snapshots==0,"no-op snapped");check(p.mcp_slice_owner.revision()==revision,"no-op revoked ownership");check(p.mcp_slice_owner.artifact_current(71),"owned slice lost");check(p.mcp_export_artifact.available,"no-op cleared artifact");});
    test("same plate MCP no-op retains an ordinary canvas selection",[](Priv& p){own(p);p.plater.canvas_selected=true;const auto revision=p.mcp_slice_owner.revision();auto r=p.plater.mcp_select_plate(request(p,1));check(r.state=="succeeded","no-op failed");check(p.plater.canvas_selected,"no-op cleared selection");check(p.mcp_slice_owner.revision()==revision,"no-op changed ownership");});
    test("MCP switching plates clears the previous canvas selection",[](Priv& p){p.plater.canvas_selected=true;auto r=p.plater.mcp_select_plate(request(p,2));check(r.state=="succeeded","switch failed");check(!p.plater.canvas_selected,"old object remains selected");});
    test("manual clicking the current plate keeps normal canvas cleanup",[](Priv& p){p.plater.mcp_select_plate(request(p,2));p.plater.canvas_selected=true;p.tree.Select(p.tree.model.GetItemByPlateId(1));check(!p.plater.canvas_selected,"current plate click left object selected");check(p.plater.reslices==0,"current plate click resliced");});
    for(int target:{-1,0,4,37})test("invalid target precedes native mutation "+std::to_string(target),[=](Priv& p){own(p);auto r=p.plater.mcp_select_plate(request(p,target));check(r.state=="rejected","bad target accepted");check(p.plater.snapshots==0,"bad target snapped");check(p.mcp_slice_owner.artifact_current(71),"bad target revoked ownership");});
    test("real selection revokes ownership without starting work",[](Priv& p){own(p);const auto old=p.mcp_slice_owner.result();auto r=p.plater.mcp_select_plate(request(p,2));check(r.state=="succeeded","switch failed");check(r.changed,"change not reported");check(p.partplate_list.selected==1,"wrong native plate");check(p.background_process.plate==p.partplate_list.get_plate(1),"wrong worker context");check(!p.mcp_slice_owner.artifact_current(71),"old ownership retained");check(p.mcp_slice_owner.result().state==old.state,"terminal history rewritten");check(!p.mcp_export_artifact.available,"old export retained");check(p.plater.reslices==0,"implicit slice");check(p.plater.ams_checks==0,"implicit AMS check");check(p.plater.snapshots==1,"tree event recursively reselected plate");});
    test("returning to a cached plate does not restore ownership",[](Priv& p){own(p);p.plater.mcp_select_plate(request(p,2));p.plater.mcp_select_plate(request(p,1));check(!p.mcp_slice_owner.artifact_current(71),"A-B-A restored ownership");check(p.mcp_slice_owner.result().state==Mcp::SliceState::Succeeded,"old receipt changed");check(p.plater.reslices==0,"A-B-A sliced");p.mcp_slice_owner.begin();p.mcp_slice_owner.started(72);p.mcp_slice_owner.complete(72,true,false);check(p.mcp_slice_owner.artifact_current(72),"fresh owned run failed");});
    test("deferred programmatic selection cannot reslice after entering Preview",[](Priv& p){p.tree.defer=true;p.background_process.invalidated=true;auto r=p.plater.mcp_select_plate(request(p,2));check(r.state=="succeeded","selection failed");check(!p.tree.queued.empty(),"no deferred fixture event");p.plater.prepare=false;p.tree.drain();check(p.plater.reslices==0,"late event sliced");check(p.plater.ams_checks==0,"late event touched AMS");check(p.partplate_list.selected==1,"late event navigated");});
    test("stale tree event cannot undo later manual navigation",[](Priv& p){p.tree.defer=true;p.plater.mcp_select_plate(request(p,2));p.plater.select_plate(2,false);p.plater.prepare=false;p.tree.drain();check(p.partplate_list.selected==2,"stale event navigated backward");check(p.plater.reslices==0,"stale event sliced");});
    test("manual selection of a different plate retains native behavior",[](Priv& p){p.plater.mcp_select_plate(request(p,2));const auto before=p.plater.deselections;p.tree.Select(p.tree.model.GetItemByPlateId(2));check(p.partplate_list.selected==2,"manual selection blocked");check(p.plater.deselections>before,"manual path skipped");});
    test("disabled feature retains ordinary event behavior",[](Priv& p){p.tree.Select(p.tree.model.GetItemByPlateId(1));check(p.partplate_list.selected==1,"legacy selection blocked");check(!p.mcp_plate_notifications_guarded,"legacy enabled guard");});
    test("object multiselection still updates without dereferencing a removed item",[](Priv& p){p.plater.mcp_select_plate(request(p,2));p.tree.model.nodes[0].kind=itObject;p.tree.model.nodes[2].kind=itObject;p.tree.selected=p.tree.model.GetItemByPlateId(0);Event e{p.tree.model.GetItemByPlateId(2)};p.tree.event(e);check(p.tree.object_updates==1,"object selection update lost");check(p.tree.model.nodes[2].type_reads==0,"old item dereferenced");check(p.partplate_list.selected==1,"removed item selected a plate");});
    test("selection blocks intermediate calculator and slice readers",[](Priv& p){bool observed=false;p.tree.reenter=[&]{observed=true;check(p.calculator_mutation_depth>0,"calculator unguarded");check(p.plater.mcp_plate_selecting(),"selection unguarded");check(p.plater.mcp_slice_context().refusal=="gui_unavailable","nested slice admitted");check(!p.plater.mcp_plate_context().refusal.empty(),"nested selection admitted");};p.plater.mcp_select_plate(request(p,2));check(observed,"reentry not exercised");check(p.calculator_mutation_depth==0,"calculator guard leaked");check(p.mcp_plate_mutation_depth==0,"selection guard leaked");});
    for(int kind=0;kind<5;++kind)test("stale identity cannot mutate "+std::to_string(kind),[=](Priv& p){auto r=request(p,2);if(kind==0)++p.model.key.id;if(kind==1)++p.calculator_epoch;if(kind==2)std::swap(p.partplate_list.plates[0],p.partplate_list.plates[1]);if(kind==3)++p.partplate_list.plates[1].key.id;if(kind==4)p.partplate_list.plates[2].cfg.data["custom_plate_id"].value="changed";check(p.plater.mcp_select_plate(r).state=="superseded","stale identity admitted");check(p.plater.snapshots==0,"stale identity mutated");});
    test("composition change rejects an already admitted request",[](Priv& p){auto r=request(p,2);wxGetApp().bundle.cfg.data["bed_temperature"].value="65";check(p.plater.mcp_select_plate(r).state=="superseded","changed recipe accepted");});
    for(int state:{2,3,4,5,6,7})test("worker transition is refused "+std::to_string(state),[=](Priv& p){auto r=request(p,2);p.background_process.current=BackgroundSlicingProcess::State(state);check(p.plater.mcp_select_plate(r).state=="rejected","worker transition admitted");check(p.plater.snapshots==0,"worker state mutated");});
    for(int mode=0;mode<18;++mode)test("execution admission rechecks transient state "+std::to_string(mode),[=](Priv& p){auto r=request(p,2);auto& app=wxGetApp();switch(mode){case 0:app.closing=true;break;case 1:app.recreating=true;break;case 2:p.calculator_mutation_depth=1;break;case 3:p.mcp_plate_indeterminate=true;break;case 4:p.plater.prepare=false;break;case 5:modal=true;break;case 6:p.m_worker.idle=false;break;case 7:p.mcp_preview_edits_queued=1;break;case 8:p.background_process_timer.running=true;break;case 9:app.config.background=true;break;case 10:app.config.automatic=true;break;case 11:p.bar.broken=true;break;case 12:p.view.dragging=true;break;case 13:p.view.canvas.gizmos.editing=true;break;case 14:p.mcp_exporting=true;break;case 15:p.background_process.uploading=true;break;case 16:p.update=true;break;case 17:p.mcp_slice_owner.begin();break;}check(p.plater.mcp_select_plate(r).state=="rejected","transient state admitted");check(p.plater.snapshots==0,"refusal mutated");});
    test("empty plates can be selected without slicing",[](Priv& p){for(auto& plate:p.partplate_list.plates)plate.printable=false;auto r=p.plater.mcp_select_plate(request(p,2));check(r.state=="succeeded","empty selection failed");check(p.plater.mcp_slice_context().refusal=="empty_plate","empty plate became sliceable");check(p.plater.reslices==0,"empty selection sliced");});
    test("the native final plate remains selectable",[](Priv& p){p.partplate_list.plates.resize(36);for(size_t i=0;i<36;++i)p.partplate_list.plates[i].key.id=101+i;p.background_process.plate=p.partplate_list.get_curr_plate();auto r=p.plater.mcp_select_plate(request(p,36));check(r.state=="succeeded","last native plate rejected");check(p.partplate_list.selected==35,"wrong last plate");});
    test("custom recipes and inheritance remain unmodified",[](Priv& p){auto& bundle=wxGetApp().bundle;bundle.extruders=2;bundle.cfg.data["custom_plate_id"].value="g10";bundle.cfg.data["bed_temperature"].value="60,65";bundle.cfg.data["plate_z"].value="0.02";p.partplate_list.plates[1].cfg.data["custom_plate_id"].value="pei";p.partplate_list.plates[1].cfg.data["plate_z"].value="-0.03";const auto epoch=p.calculator_epoch;const auto model=p.model.key.id;auto r=p.plater.mcp_select_plate(request(p,2));check(r.state=="succeeded","custom selection failed");check(p.background_process.applied.data.at("custom_plate_id").value=="pei","local custom ID lost");check(p.background_process.applied.data.at("plate_z").value=="-0.03","local Z lost");check(bundle.cfg.data.at("custom_plate_id").value=="g10","project recipe rewritten");check(p.partplate_list.plates[0].cfg.data.empty(),"inheritance rewritten");check(p.calculator_epoch==epoch,"calculator project reset");check(p.model.key.id==model,"model replaced");});
    for(bool exception:{false,true})test("partial native outcomes fence later actions",[=](Priv& p){auto r=request(p,2);p.plater.throw_selection=exception;p.plater.fail_selection=!exception;auto out=p.plater.mcp_select_plate(r);check(out.state=="indeterminate","partial native outcome reported safe");check(p.mcp_plate_indeterminate,"uncertain flag missing");check(!p.plater.mcp_plate_context().refusal.empty(),"uncertain selection admitted");check(p.plater.mcp_slice_context().refusal=="gui_unavailable","uncertain slice admitted");check(p.calculator_mutation_depth==0,"fault leaked calculator guard");});
    for(bool sliced_selection:{false,true})test("nested native slicing entry refuses before starting work",[=](Priv& p){p.tree.reenter=[&]{if(sliced_selection)p.plater.select_sliced_plate(2);else p.plater.reslice();};auto r=p.plater.mcp_select_plate(request(p,2));check(r.state=="indeterminate","unexpected nested action reported success");check(p.plater.reslices==0,"nested action sliced");check(p.plater.ams_checks==0,"nested action touched AMS");});
    for(auto tool:{Gizmos::Move,Gizmos::BrimEars})test("active gizmo admission uses a pure query "+std::to_string(tool),[=](Priv& p){auto& g=p.view.canvas.gizmos;g.current=tool;auto c=p.plater.mcp_plate_context();check(c.refusal=="editing_in_progress","active gizmo admitted");check(g.legacy_queries==0,"side effectful helper queried");check(g.model_updates==0,"context updated model");check(p.plater.deselections==0,"context closed tool");});
    for(int change=0;change<4;++change)test("reentrant tool or project replacement is checked before cleanup "+std::to_string(change),[=](Priv& p){p.plater.canvas_selected=true;p.tree.reenter=[&]{if(change==0)p.view.canvas.gizmos.current=Gizmos::BrimEars;if(change==1)++p.model.key.id;if(change==2)++p.calculator_epoch;if(change==3)p.view.dragging=true;};auto r=p.plater.mcp_select_plate(request(p,2));check(r.state=="indeterminate","changed native owner reported success");check(p.plater.deselections==0,"cleanup ran on changed tool/project");check(p.view.canvas.gizmos.cleanup_closed==0,"new gizmo closed");check(p.mcp_plate_indeterminate,"uncertain outcome not fenced");});
    std::cout<<cases<<" cases, "<<checks<<" assertions, "<<failures<<" failures\n";return failures?1:0;
}
