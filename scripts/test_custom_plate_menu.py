#!/usr/bin/env python3
"""Compile actual sidebar menu/selection bodies with UI/config doubles and the real plate parser."""
from pathlib import Path
import argparse,subprocess,tempfile,os
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source-file',type=Path);p.add_argument('--dependency-includes',type=Path,default=ROOT/'deps_src');a=p.parse_args()
s=(a.source_file or ROOT/'src/slic3r/GUI/Plater.cpp').read_text()
def function(signature):
 start=s.index(signature);brace=s.index('{',start);depth=0
 for i in range(brace,len(s)):
  if s[i]=='{':depth+=1
  elif s[i]=='}':
   depth-=1
   if depth==0:return s[start:i+1]
 raise RuntimeError('Unterminated function '+signature)
methods='\n'.join(function(x) for x in ['BedType Sidebar::get_cur_select_bed_type()','std::string Sidebar::get_cur_select_custom_plate_id() const','void Sidebar::set_bed_type_accord_combox(','bool Sidebar::reset_bed_type_combox_choices(','void Sidebar::on_bed_type_change('])
hook_start=s.index('    ScopeGuard loading_project_sc(');hook_end=s.index('});',hook_start)+3;hook=s[hook_start:hook_end]
visibility=function('static bool custom_plate_selector_available(')
helper=function('static bool custom_plate_menu_is_custom_only(') if 'static bool custom_plate_menu_is_custom_only(' in s else ''
code=r'''
#include "libslic3r/CustomPlate.hpp"
#include <functional>
#include <iostream>
#include <memory>
#include <type_traits>
using namespace Slic3r;
enum GCodeFlavor {gcfKlipper,gcfMarlinFirmware};
enum BedType {btDefault,btPC,btEngineering,btPEI,btTextured,btCool,btSuper};
struct ConfigOptionString{std::string value;};
template<class T>struct ConfigOptionEnum{T value;};
struct Config {
 ConfigOptionEnum<GCodeFlavor> flavor{gcfKlipper};ConfigOptionEnum<BedType> bed{btEngineering};ConfigOptionString profiles{},id{};
 template<class T>const T*option(const std::string&key)const{
  if constexpr(std::is_same_v<T,ConfigOptionString>){if(key=="custom_plate_id")return &id;if(key=="custom_plate_profiles")return &profiles;}
  if constexpr(std::is_same_v<T,ConfigOptionEnum<GCodeFlavor>>)if(key=="gcode_flavor")return &flavor;
  if constexpr(std::is_same_v<T,ConfigOptionEnum<BedType>>)if(key=="curr_bed_type")return &bed;
  return nullptr;
 }
 template<class T>T opt_enum(const std::string&key)const{return option<ConfigOptionEnum<T>>(key)->value;}
 std::string opt_string(const std::string&key)const{return option<ConfigOptionString>(key)->value;}
};
struct Preset{Config config;};struct Printers{Preset edited;std::string name="Artemis";const Preset&get_edited_preset()const{return edited;}std::string get_selected_preset_name()const{return name;}};
struct Bundle{Printers printers;Config project_config;};struct App{Bundle*preset_bundle;};App app;App&wxGetApp(){return app;}
using ConfigBase=Config;
struct wxString{static std::string FromUTF8(const std::string&s){return s;}};
#define _L(x) (x)
constexpr int wxNOT_FOUND=-1;
struct Combo{std::vector<std::string> rows;int selected=-1,notices=0;void Clear(){rows.clear();selected=-1;}void AppendString(const std::string&s){rows.push_back(s);}int GetSelection()const{return selected;}void SetSelection(int i){selected=i;}void SelectAndNotify(int i){selected=i;++notices;}int GetCount()const{return int(rows.size());}};
struct Model{std::string image_bed_type="stock";std::vector<std::string>not_support_bed_types;};
struct PartList{int calls=0;void check_all_plate_local_bed_type(const std::vector<BedType>&){++calls;}};
struct Plater{Model*model=nullptr;PartList list;Model*get_curr_printer_model(){return model;}PartList&get_partplate_list(){return list;}};
struct ConfigOptionDef{bool enum_keys_map=true;std::vector<std::string>enum_labels={"Cool","Engineering","Smooth PEI","Textured PEI","Textured Cool","SuperTack"};};
struct Definition{ConfigOptionDef def;const ConfigOptionDef*get(const std::string&)const{return &def;}}print_config_def;
struct Sidebar{
 struct Priv{Combo*combo_printer_bed;Plater*plater;};Priv*p;std::vector<BedType>m_cur_combox_bed_types;std::vector<std::string>m_cur_custom_plate_ids;std::string m_cur_image_bed_type,m_custom_plate_choices_key;size_t m_last_combo_bedtype_count=0;
 BedType get_cur_select_bed_type();std::string get_cur_select_custom_plate_id()const;void set_bed_type_accord_combox(BedType);bool reset_bed_type_combox_choices(bool);void on_bed_type_change(BedType);
};
''' +visibility+'\n'+helper+'\n'+methods+r'''
struct ScopeGuard{std::function<void()>f;explicit ScopeGuard(std::function<void()>g):f(std::move(g)){}~ScopeGuard(){f();}};
struct PlaterLoad{bool m_loading_project=true;Sidebar&bar;Sidebar&sidebar(){return bar;}void complete();};
'''+'void PlaterLoad::complete(){\n'+hook+'\n}\n'+r'''
int checks=0,cases=0,failures=0;
void check(bool value,const char*message){++checks;if(!value)throw std::runtime_error(message);}
void run(const char*name,const std::function<void()>&body){++cases;try{body();}catch(const std::exception&e){++failures;std::cerr<<name<<": "<<e.what()<<"\n";}}
std::string table(){return serialize_custom_plates({{"g10","G10",{{"PLA",{65,60,.02}}}},{"pei","My PEI",{{"PLA",{60,55,0}}}}});}
struct Fixture{Bundle bundle;Combo combo;Plater plater;Model model;Sidebar::Priv priv{&combo,&plater};Sidebar bar{&priv};Fixture(){app.preset_bundle=&bundle;plater.model=&model;bundle.printers.edited.config.profiles.value=table();}void reset(bool init=false){bar.reset_bed_type_combox_choices(init);}};
int main(){
 run("Custom Klipper lists only saved plate names",[]{Fixture f;f.reset();check(f.combo.rows==std::vector<std::string>{"G10","My PEI"},"stock choices leaked into custom list");check(f.bar.m_cur_custom_plate_ids==std::vector<std::string>{"g10","pei"},"stable IDs lost");});
 run("Bambu retains its stock choices despite imported custom metadata",[]{Fixture f;f.bundle.printers.name="Vulcan";f.bundle.printers.edited.config.flavor.value=gcfMarlinFirmware;f.reset();check(f.combo.rows.size()==6,"Bambu list changed");check(std::all_of(f.bar.m_cur_custom_plate_ids.begin(),f.bar.m_cur_custom_plate_ids.end(),[](auto&s){return s.empty();}),"custom IDs active on Bambu");});
 run("Empty Klipper defaults keep stock choices",[]{Fixture f;f.bundle.printers.edited.config.profiles.value="";f.reset();check(f.combo.rows.size()==6,"empty default list changed");check(f.plater.list.calls==1,"stock validation skipped");});
 run("Structured empty custom table keeps stock choices",[]{Fixture f;f.bundle.printers.edited.config.profiles.value=serialize_custom_plates({});f.reset();check(f.combo.rows.size()==6,"empty JSON table hides defaults");});
 run("Non Klipper keeps vendor exclusions",[]{Fixture f;f.bundle.printers.edited.config.flavor.value=gcfMarlinFirmware;f.model.not_support_bed_types={"Engineering"};f.reset();check(f.combo.rows.size()==5,"vendor exclusion lost");check(std::find(f.combo.rows.begin(),f.combo.rows.end(),"Engineering")==f.combo.rows.end(),"excluded stock row restored");});
 run("Missing custom ID remains a warning for recovery",[]{Fixture f;f.bundle.project_config.id.value="deleted";f.reset();check(f.combo.rows.size()==3,"wrong warning count");check(f.bar.m_cur_custom_plate_ids.back()=="deleted","missing ID discarded");f.bar.set_bed_type_accord_combox(btPC);check(f.combo.selected==2,"missing selection replaced");});
 run("Malformed table keeps missing ID validation",[]{Fixture f;f.bundle.printers.edited.config.profiles.value="bad-json";f.bundle.project_config.id.value="g10";f.reset();check(f.bar.m_cur_custom_plate_ids.back()=="g10","invalid mapping discarded");bool rejected=false;try{resolve_custom_plate(true,"bad-json","g10");}catch(const std::exception&){rejected=true;}check(rejected,"malformed settings accepted");});
 run("Legacy built-in selection is not silently changed",[]{Fixture f;f.reset();f.bar.set_bed_type_accord_combox(btEngineering);check(f.combo.selected==-1,"first custom plate auto-selected");check(f.combo.notices==0,"custom change notification emitted");check(f.bundle.project_config.id.value.empty(),"legacy global ID changed");});
 run("Painting an unselected menu preserves the existing bed",[]{Fixture f;f.reset();f.combo.selected=-1;check(f.bar.get_cur_select_bed_type()==btEngineering,"image lookup changed bed");check(f.combo.selected==-1,"image lookup selected a custom plate");});
 run("Saved custom selection resolves by stable ID",[]{Fixture f;f.reset();f.bundle.project_config.id.value="pei";f.bar.set_bed_type_accord_combox(btPEI);check(f.bar.get_cur_select_custom_plate_id()=="pei","wrong stable ID selected");check(f.combo.selected==1,"wrong custom index");});
 run("Bed-change refresh preserves the second custom ID",[]{Fixture f;f.reset();f.bundle.project_config.id.value="pei";f.bar.on_bed_type_change(btPEI);check(f.bar.get_cur_select_custom_plate_id()=="pei","rendering base confused with first plate");check(f.combo.notices==0,"refresh emitted user change");});
 run("Bed-change refresh leaves legacy built-in unselected",[]{Fixture f;f.reset();f.bar.on_bed_type_change(btEngineering);check(f.combo.selected==-1,"refresh picked a custom plate");});
 run("Filtering does not erase existing local built-in overrides",[]{Fixture f;f.reset();check(f.plater.list.calls==0,"filtered list used as destructive compatibility list");});
 run("Native stock validation remains active",[]{Fixture f;f.bundle.printers.edited.config.flavor.value=gcfMarlinFirmware;f.reset();check(f.plater.list.calls==1,"stock compatibility check removed");});
 run("Same-count rename refreshes labels and retains ID",[]{Fixture f;f.reset();auto plates=parse_custom_plates(table());plates[0].name="G10 Renamed";f.bundle.printers.edited.config.profiles.value=serialize_custom_plates(plates);check(f.bar.reset_bed_type_combox_choices(false),"rename cache stale");check(f.combo.rows[0]=="G10 Renamed","old label remained");check(f.bar.m_cur_custom_plate_ids[0]=="g10","rename changed ID");});
 run("Removing the final custom plate restores defaults",[]{Fixture f;f.reset();f.bundle.printers.edited.config.profiles.value="";f.reset();check(f.combo.rows.size()==6,"stock list not restored");});
 run("Printer switches refresh the current printer's own rows",[]{Fixture f;f.reset();f.bundle.printers.name="Hephaestus";f.bundle.printers.edited.config.flavor.value=gcfMarlinFirmware;f.reset();check(f.combo.rows.size()==6,"stock printer inherited custom-only list");f.bundle.printers.name="Artemis";f.bundle.printers.edited.config.flavor.value=gcfKlipper;f.reset();check(f.combo.rows==std::vector<std::string>{"G10","My PEI"},"Artemis did not regain custom list");});
 run("Stable unchanged list avoids needless rebuilding",[]{Fixture f;f.reset();check(!f.bar.reset_bed_type_combox_choices(false),"unchanged cache rebuilt");});
 run("Single custom plate does not silently replace a built-in",[]{Fixture f;auto plates=parse_custom_plates(table());plates.pop_back();f.bundle.printers.edited.config.profiles.value=serialize_custom_plates(plates);f.reset();f.bar.set_bed_type_accord_combox(btEngineering);check(f.combo.rows.size()==1,"single plate list wrong");check(f.combo.selected==-1,"single custom silently applied");});
 run("Stock bed changes retain native enum mapping",[]{Fixture f;f.bundle.printers.edited.config.flavor.value=gcfMarlinFirmware;f.reset();f.bar.on_bed_type_change(btTextured);check(f.combo.selected==3,"stock index mapping changed");check(f.bar.get_cur_select_custom_plate_id().empty(),"stock row has custom ID");});
 run("Custom tables ignore vendor stock exclusions",[]{Fixture f;f.model.not_support_bed_types={"G10","My PEI","Smooth PEI"};f.reset();check(f.combo.rows==std::vector<std::string>{"G10","My PEI"},"vendor exclusion removed an owned plate");});
 run("Initial custom list does not validate away local overrides",[]{Fixture f;f.reset(true);check(f.plater.list.calls==0,"initialization modified local state");});
 run("Project completion refreshes a stock menu without changing saved settings",[]{Fixture f;f.bundle.printers.edited.config.flavor.value=gcfMarlinFirmware;f.reset();f.bundle.printers.edited.config.flavor.value=gcfKlipper;f.bundle.project_config.id.value="pei";PlaterLoad load{true,f.bar};load.complete();check(!load.m_loading_project,"loading flag not restored");check(f.combo.rows==std::vector<std::string>{"G10","My PEI"},"loaded project kept the stock menu");check(f.bar.get_cur_select_custom_plate_id()=="pei","loaded selection not synchronized");check(f.combo.notices==0,"project refresh wrote a user selection");check(f.plater.list.calls==1,"project refresh erased local overrides");});
 run("Non Klipper completion preserves its existing menu",[]{Fixture f;f.bundle.printers.edited.config.flavor.value=gcfMarlinFirmware;f.reset();auto before=f.combo.rows;PlaterLoad load{true,f.bar};load.complete();check(f.combo.rows==before,"Bambu completion changed stock menu");check(f.plater.list.calls==1,"extra native compatibility pass");});
 std::cout<<cases<<" cases, "<<checks<<" assertions, "<<failures<<" failures\n";return failures?1:0;
}
'''
with tempfile.TemporaryDirectory(prefix='orca-plate-menu-') as temp:
 t=Path(temp);source=t/'test.cpp';source.write_text(code);binary=t/'tests'
 subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-O0','-I'+str(ROOT/'src'),'-I'+str(a.dependency_includes),str(source),str(ROOT/'src/libslic3r/CustomPlate.cpp'),'-o',str(binary)],check=True)
 raise SystemExit(subprocess.run([str(binary)]).returncode)
