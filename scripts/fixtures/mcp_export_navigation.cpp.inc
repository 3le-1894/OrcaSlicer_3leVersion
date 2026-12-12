#include "slic3r/GUI/Mcp/SliceOwner.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
namespace Mcp=Slic3r::GUI::Mcp;
std::ostringstream log_sink;
#define BOOST_LOG_TRIVIAL(level) log_sink
namespace boost {struct format {explicit format(const char*){} template<class T>format& operator%(const T&){return *this;}};std::ostream& operator<<(std::ostream& s,const format&){return s;}}
struct ObjectFilamentResults { std::vector<int> filaments; };
constexpr int ModelInstancePVS_Partly_Outside=1;
struct Canvas {
 bool fits=true,initialized=true,bad_filament=false;unsigned renders=0;
 int check_volumes_outside_state(ObjectFilamentResults* out){if(bad_filament)out->filaments.push_back(1);return fits?0:1;}
 bool is_initialized(){return initialized;}void render(bool){++renders;}
};
struct View { Canvas canvas;Canvas* get_canvas3d(){return &canvas;} };
struct Preview:View {unsigned reloads=0,dirty=0;void reload_print(){++reloads;}void set_as_dirty(){++dirty;}};
struct Plate {bool valid=true,printable=true;int index=0;bool is_slice_result_valid(){return valid;}bool has_printable_instances(){return printable;}int get_index(){return index;}};
using PartPlate=Plate;
struct Plates {Plate plate;int selected=0;Plate* get_curr_plate(){return &plate;}void select_plate(int x){selected=x;}};
struct Background {bool busy=false,exporting=false;Plate plate;bool running(){return busy;}bool is_export_scheduled(){return exporting;}Plate* get_current_plate(){return &plate;}};
struct Sidebar {bool broken=false;bool has_broken_mixed_filament(){return broken;}};
struct Model {std::vector<int> objects{1};};
struct Priv;
struct ExportContext {std::string refusal;};
struct Plater {
 Priv* p;unsigned reslices=0,contexts=0;std::string refusal;
 explicit Plater(Priv* value):p(value){}
 ExportContext mcp_export_context();void reslice();
};
struct Priv {
 View view;View* view3D=&view;Preview preview_object;Preview* preview=&preview_object;
 Sidebar sidebar_object;Sidebar* sidebar=&sidebar_object;
 Background background_process;Model model;Plates partplate_list;
 bool m_is_slicing=false,m_slice_all=false,mcp_export_enabled=true;
 unsigned clears=0,shells=0;Mcp::SliceOwner owner;Plater plater{this};Plater* q=&plater;
 void reset_gcode_toolpaths(){++clears;}void update_fff_scene_only_shells(){++shells;}
 std::function<void()> navigation(bool no_slice);
 Priv(){owner.begin();owner.started(71);owner.complete(71,true,false);}
};
ExportContext Plater::mcp_export_context(){++contexts;return {!refusal.empty()?refusal:!p->owner.artifact_current(71)?"current_owned_slice_required":""};}
void Plater::reslice(){++reslices;p->owner.changed();}
// NAVIGATION_BODY
unsigned cases=0,assertions=0,failures=0;
void check(bool ok,const char* why){++assertions;if(!ok)throw std::runtime_error(why);}
template<class F>void test(const std::string& name,F f){++cases;try{Priv p;f(p);}catch(const std::exception& e){++failures;std::cerr<<name<<": "<<e.what()<<'\n';}}
int main(){
 test("completed owned slice survives Preview entry",[](Priv& p){auto revision=p.owner.revision();p.navigation(false)();check(p.plater.reslices==0,"view-only navigation resliced");check(p.owner.revision()==revision,"navigation changed revision");check(p.owner.artifact_current(71),"navigation revoked owned artifact");check(p.preview->reloads==1,"preview not reloaded");check(p.preview->dirty==1,"preview not dirtied");});
 test("repeated navigation keeps the same result",[](Priv& p){auto revision=p.owner.revision();for(int i=0;i<4;++i)p.navigation(false)();check(p.plater.reslices==0,"repeated navigation resliced");check(p.owner.revision()==revision,"repeat changed revision");check(p.preview->reloads==4,"repeat did not render");});
 test("manual slicing still revokes ownership",[](Priv& p){p.plater.reslice();check(!p.owner.artifact_current(71),"manual slice retained ownership");check(p.owner.result().state==Mcp::SliceState::Succeeded,"immutable receipt rewritten");});
 test("export disabled retains native slicing",[](Priv& p){p.mcp_export_enabled=false;p.navigation(false)();check(p.plater.reslices==1,"default-off slicing changed");check(p.plater.contexts==0,"disabled endpoint queried");});
 for(const std::string refusal:{"gui_unavailable","fff_project_required","empty_plate","native_busy","native_update_pending","editing_in_progress","broken_filament_identity","missing_required_plugins","native_validation_error","configured_processing_hooks_unsupported","disable_automatic_slicing_before_export","current_owned_slice_required","slice_file_or_configuration_unavailable","export_endpoint_disabled"})
 test("existing refusal retains native path: "+refusal,[=](Priv& p){p.plater.refusal=refusal;p.navigation(false)();check(p.plater.reslices==1,"refusal bypassed native path");check(!p.owner.artifact_current(71),"refused result kept ownership");});
 test("real edit remains stale even after navigation",[](Priv& p){p.owner.changed();p.navigation(false)();check(p.plater.reslices==1,"edited project reused");check(!p.owner.artifact_current(71),"edited artifact restored");});
 test("no-slice navigation never queries export admission",[](Priv& p){p.navigation(true)();check(p.plater.reslices==0,"no-slice flag ignored");check(p.plater.contexts==0,"no-slice navigation queried context");});
 test("running slice keeps its existing plate selection",[](Priv& p){p.background_process.busy=true;p.background_process.plate.index=3;p.navigation(false)();check(p.plater.reslices==0,"running slice restarted");check(p.partplate_list.selected==3,"running plate not restored");check(p.plater.contexts==0,"busy path queried context");});
 test("pending UI slicing keeps its existing branch",[](Priv& p){p.m_is_slicing=true;p.navigation(false)();check(p.plater.reslices==0,"pending slice restarted");check(p.plater.contexts==0,"pending path queried context");});
 test("broken mixed filament is still refused",[](Priv& p){p.sidebar->broken=true;p.navigation(false)();check(p.plater.reslices==0,"broken filament sliced");check(p.plater.contexts==0,"broken slot queried context");});
 test("out-of-bounds model still reloads shells",[](Priv& p){p.view.canvas.fits=false;p.navigation(false)();check(p.plater.reslices==0,"invalid model sliced");check(p.shells==1,"invalid model path changed");});
 test("imported G-code-only route remains native",[](Priv& p){p.model.objects.clear();p.partplate_list.plate.printable=false;p.navigation(false)();check(p.plater.reslices==1,"G-code import path changed");check(p.plater.contexts==0,"imported G-code adopted");});
 std::cout<<cases<<" cases, "<<assertions<<" assertions, "<<failures<<" failures\n";return failures?42:0;
}
