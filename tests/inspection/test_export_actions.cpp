#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "slic3r/GUI/Mcp/ExportActionCore.hpp"
#include "slic3r/GUI/Mcp/SliceOwner.hpp"
#include "slic3r/GUI/Mcp/SliceActionCore.hpp"
#include "slic3r/GUI/Mcp/ProcessActionCore.hpp"
#include "slic3r/GUI/Mcp/InspectionCore.hpp"
#include "slic3r/GUI/Mcp/McpToken.hpp"
#include <boost/filesystem.hpp>
#include <miniz.h>
#include <fstream>
#include <algorithm>
#include <thread>
#include <vector>
#ifdef __linux__
#include <sys/stat.h>
#include <unistd.h>
#endif
using namespace Slic3r::GUI::Mcp;
using Slic3r::GUI::ToolResult;
using nlohmann::json;
namespace fs=boost::filesystem;
namespace {
const std::string slice_info="<config><plate><metadata key=\"index\" value=\"1\"/><filament id=\"1\" nozzle_diameter=\"0.4\"/></plate></config>";
ToolResult call(ExportActionCore& c,const char* key,json args=json::object()) {Slic3r::GUI::NativeCommand n;n.key=key;return c.call(n,args);}
ExportContext context() {return {4,42,1,"gcode",{}};}
json request(std::string id="one") {return {{"request_id",id},{"context","session:4:42:1:gcode"},{"filename","part.gcode"}};}
json status(ExportActionCore& c,std::string id="one") {return call(c,"slice_export_status",{{"job",id}}).data;}
void write(const std::string& path,const std::string& data="G1 X12 E1\n") {std::ofstream f(path,std::ios::binary);f<<data;if(!f) throw std::runtime_error("fixture write failed");}
struct Folder {
    fs::path path=fs::temp_directory_path()/fs::unique_path("orca-export-%%%%-%%%%-%%%%");
    Folder() {fs::create_directory(path);fs::permissions(path,fs::owner_all);}
    ~Folder(){boost::system::error_code ec;fs::remove_all(path,ec);}
};
void zip(const std::string& path,const std::vector<std::pair<std::string,std::string>>& files) {
    mz_zip_archive z{};if(!mz_zip_writer_init_file(&z,path.c_str(),0)) throw std::runtime_error("zip fixture init");
    const std::string settings="{\"layer_height\":\"0.2\"}";
    const bool has_settings=std::any_of(files.begin(),files.end(),[](const auto& f){return f.first=="Metadata/project_settings.config";});
    if(!has_settings) mz_zip_writer_add_mem(&z,"Metadata/project_settings.config",settings.data(),settings.size(),MZ_DEFAULT_COMPRESSION);
    for(const auto& f:files) if(!mz_zip_writer_add_mem(&z,f.first.c_str(),f.second.data(),f.second.size(),MZ_DEFAULT_COMPRESSION)) throw std::runtime_error("zip fixture write");
    if(!mz_zip_writer_finalize_archive(&z)) throw std::runtime_error("zip fixture finish");mz_zip_writer_end(&z);
}
}
TEST_CASE("export stays off without an explicit valid port", "[ExportActions]") {
    REQUIRE_FALSE(ExportActionCore::requested_port(nullptr));REQUIRE(*ExportActionCore::requested_port("13622")==13622);
    const auto bad=GENERATE("","0","-1","65536"," 13622","+13622","13622x");REQUIRE_THROWS(ExportActionCore::requested_port(bad));
}
TEST_CASE("export has three narrow tools and preserves the old catalogs", "[ExportActions]") {
    ExportActionCore e("s");REQUIRE(e.catalog().commands().size()==3);
    REQUIRE(SliceActionCore("s").catalog().commands().size()==4);
    REQUIRE(ProcessActionCore("s").catalog().commands().size()==3);
    REQUIRE(InspectionCore().catalog().commands().size()==4);
    for(const auto& c:e.catalog().commands()) {REQUIRE(c.read_only==(c.key!="slice_export"));REQUIRE_FALSE(c.open_world);REQUIRE_FALSE(c.run);REQUIRE_FALSE(c.journal);}
    REQUIRE(call(e,"execute",{{"gcode","SECRET"}}).is_error);
}
TEST_CASE("slice history cannot authorize an export after a revision changes", "[ExportActions][Regression]") {
    SliceOwner o;o.begin();o.started(42);o.complete(42,true,false);REQUIRE(o.artifact_current(42));
    REQUIRE_FALSE(o.artifact_current(41));o.changed();REQUIRE(o.result().state==SliceState::Succeeded);REQUIRE_FALSE(o.artifact_current(42));
    o.begin();o.finish(SliceState::AlreadySliced);REQUIRE_FALSE(o.artifact_current(42));
}
TEST_CASE("concurrent exact retries reserve one export", "[ExportActions][Regression]") {
    ExportActionCore c("session");c.publish(context());std::vector<ToolResult> results(12);std::vector<std::thread> threads;
    for(size_t i=0;i<results.size();++i) threads.emplace_back([&,i]{results[i]=call(c,"slice_export",request());});
    for(auto& t:threads)t.join();for(const auto& r:results) REQUIRE_FALSE(r.is_error);
    REQUIRE(c.take_start());REQUIRE_FALSE(c.take_start());c.invalidate();REQUIRE_FALSE(call(c,"slice_export",request()).is_error);
    auto different=request();different["filename"]="other";REQUIRE(call(c,"slice_export",different).is_error);
}
TEST_CASE("export success includes only its own verified artifact", "[ExportActions]") {
    ExportActionCore c("session");c.publish(context());REQUIRE_FALSE(call(c,"slice_export",request()).is_error);REQUIRE(c.take_start());
    REQUIRE_FALSE(status(c).contains("path"));c.update("one",{"succeeded",{},"/approved/part.gcode",{10,std::string(64,'a')}});
    REQUIRE(status(c)["path"]=="/approved/part.gcode");REQUIRE(status(c)["bytes"]==10);
    c.update("one",{"failed","late",{}, {}});REQUIRE(status(c)["state"]=="succeeded");
    REQUIRE(call(c,"slice_export_status",{{"job","other-session"}}).is_error);
}
TEST_CASE("busy unavailable and stale export contexts never start", "[ExportActions]") {
    ExportActionCore c("session");REQUIRE(call(c,"slice_export",request()).is_error);
    auto x=context();x.refusal=GENERATE("native_busy","configured_processing_hooks_unsupported","current_owned_slice_required","disable_automatic_slicing_before_export","native_update_pending","gui_unavailable");
    c.publish(x);REQUIRE(call(c,"slice_export",request()).is_error);REQUIRE_FALSE(c.take_start());
    c.publish(context(),ExportActionCore::Clock::now()-std::chrono::seconds(6));REQUIRE(call(c,"slice_export",request()).is_error);
}
TEST_CASE("export rechecks the queued revision run plate and format", "[ExportActions][Regression]") {
    ExportActionCore c("session");c.publish(context());REQUIRE_FALSE(call(c,"slice_export",request()).is_error);
    auto x=context();const auto which=GENERATE(0,1,2,3);if(which==0)++x.revision;if(which==1)++x.run;if(which==2)++x.plate;if(which==3)x.format="gcode_3mf";
    c.publish(x);REQUIRE_FALSE(c.take_start());REQUIRE(status(c)["state"]=="rejected");
}
TEST_CASE("blocked exports expire without execution", "[ExportActions]") {
    ExportActionCore c("session");c.publish(context());call(c,"slice_export",request());
    c.invalidate(ExportActionCore::Clock::now()+std::chrono::seconds(11));REQUIRE(status(c)["code"]=="queue_expired_not_started");REQUIRE_FALSE(c.take_start());
}
TEST_CASE("shutdown distinguishes never started exports from uncertain work", "[ExportActions]") {
    const bool start=GENERATE(false,true);ExportActionCore c("session");c.publish(context());call(c,"slice_export",request());if(start)REQUIRE(c.take_start());
    c.stop();c.publish(context());REQUIRE(call(c,"slice_export",request()).is_error);REQUIRE_FALSE(c.take_start());
}
TEST_CASE("uncertain export blocks new work but exact retry recovers its receipt", "[ExportActions]") {
    ExportActionCore c("session");c.publish(context());call(c,"slice_export",request());REQUIRE(c.take_start());
    c.update("one",{"indeterminate","inspect_before_retry",{}, {}});REQUIRE_FALSE(call(c,"slice_export",request()).is_error);
    REQUIRE(call(c,"slice_export",request("two")).is_error);
}
TEST_CASE("export keeps bounded receipts instead of forgetting duplicate protection", "[ExportActions]") {
    ExportActionCore c("session");c.publish(context());
    for(int i=0;i<64;++i) {const auto id=std::to_string(i);REQUIRE_FALSE(call(c,"slice_export",request(id)).is_error);REQUIRE(c.take_start());c.update(id,{"failed","synthetic",{}, {}});}
    REQUIRE(call(c,"slice_export",request("overflow")).is_error);REQUIRE_FALSE(call(c,"slice_export",request("0")).is_error);
}
TEST_CASE("export rejects unbounded arguments and normalizes compound extensions", "[ExportActions]") {
    ExportActionCore c("session");c.publish(context());auto r=request();r["filename"]=std::string(101,'x');REQUIRE(call(c,"slice_export",r).is_error);
    REQUIRE(export_filename("Helix.GCODE.3MF.gcode.3mf","gcode_3mf")=="Helix.gcode.3mf");
    REQUIRE(export_filename("Helix.3mf","gcode")=="Helix.gcode");
    const auto bad=GENERATE("../part","a/b","a\\b","a..b","name.",".hidden","nul.gcode","COM1","p{time}","é","CON.3mf","");
    REQUIRE_THROWS(export_filename(bad,"gcode"));
}
#ifdef __linux__
TEST_CASE("export digest matches a known SHA256 vector", "[ExportFiles]") {
    Folder f;const auto p=(f.path/"source").string();write(p,"abc");auto d=export_digest(p);
    REQUIRE(d.bytes==3);REQUIRE(d.sha256=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}
TEST_CASE("qualified artifact rejects source replacement and configuration changes", "[ExportFiles][Regression]") {
    Folder f;const auto p=(f.path/"source").string();write(p);ExportArtifact a;a.capture(context(),"config",p);
    REQUIRE(a.current(context(),"config",p));REQUIRE_FALSE(a.current(context(),"changed",p));
    auto x=context();++x.revision;REQUIRE_FALSE(a.current(x,"config",p));
    fs::remove(p);write(p,"G1 X24 E2\n");REQUIRE_FALSE(a.current(context(),"config",p));a.clear();REQUIRE_FALSE(a.current(context(),"config",p));
}
TEST_CASE("private staged files publish with no overwrite and are cleaned", "[ExportFiles]") {
    Folder f;std::string stage;
    {ExportFiles files(f.path.string());stage=files.stage();write(stage);const auto digest=export_digest(stage);
     REQUIRE(files.publish("part.gcode",digest)==(f.path/"part.gcode").string());REQUIRE_THROWS(files.publish("part.gcode",digest));
     struct stat st{};REQUIRE(::stat((f.path/"part.gcode").c_str(),&st)==0);REQUIRE((st.st_mode&0777)==0600);}
    REQUIRE_FALSE(fs::exists(stage));size_t n=0;for(auto& p:fs::directory_iterator(f.path)){(void)p;++n;}REQUIRE(n==1);
}
TEST_CASE("a concurrent destination creation survives export unchanged", "[ExportFiles][Regression]") {
    Folder f;ExportFiles files(f.path.string());write(files.stage());const auto digest=export_digest(files.stage());
    const auto target=(f.path/"part.gcode").string();write(target,"COMPETING FILE");const auto competing=export_digest(target);
    REQUIRE_THROWS(files.publish("part.gcode",digest));REQUIRE(export_digest(target).sha256==competing.sha256);
}
TEST_CASE("export rejects dangling symlinks and existing directories", "[ExportFiles]") {
    const bool directory=GENERATE(false,true);Folder f;ExportFiles files(f.path.string());write(files.stage());auto d=export_digest(files.stage());
    if(directory)fs::create_directory(f.path/"part.gcode");else fs::create_symlink(f.path/"absent",f.path/"part.gcode");
    REQUIRE_THROWS(files.publish("part.gcode",d));REQUIRE_FALSE(fs::exists(f.path/"absent"));
}
TEST_CASE("export rejects insecure symlinked and replaced roots", "[ExportFiles]") {
    Folder f;fs::create_directory(f.path/"private");fs::permissions(f.path/"private",fs::owner_all);fs::create_directory_symlink(f.path/"private",f.path/"link");
    REQUIRE_THROWS(ExportFiles((f.path/"link").string()));fs::permissions(f.path/"private",fs::all_all);REQUIRE_THROWS(ExportFiles((f.path/"private").string()));
    fs::permissions(f.path/"private",fs::owner_all);ExportFiles files((f.path/"private").string());write(files.stage());auto d=export_digest(files.stage());
    fs::rename(f.path/"private",f.path/"moved");fs::create_directory(f.path/"private");fs::permissions(f.path/"private",fs::owner_all);
    REQUIRE_THROWS(files.publish("part.gcode",d));REQUIRE_FALSE(fs::exists(f.path/"private/part.gcode"));REQUIRE_FALSE(fs::exists(f.path/"moved/part.gcode"));
}
TEST_CASE("changed partial empty and symlinked staging cannot publish", "[ExportFiles]") {
    Folder f;ExportFiles files(f.path.string());write(files.stage());const auto d=export_digest(files.stage());
    const auto kind=GENERATE(0,1,2);if(kind==0)write(files.stage(),"different");if(kind==1)write(files.stage(),"");
    if(kind==2){fs::remove(files.stage());write((f.path/"other").string());fs::create_symlink(f.path/"other",files.stage());}
    REQUIRE_THROWS(files.publish("part.gcode",d));REQUIRE_FALSE(fs::exists(f.path/"part.gcode"));
}
TEST_CASE("sliced archive verifies selected Gcode content and all member integrity", "[ExportFiles]") {
    Folder f;const auto source=(f.path/"source").string();write(source);const auto d=export_digest(source);const auto archive=(f.path/"fixture.zip").string();
    zip(archive,{{"Metadata/plate_1.gcode","G1 X12 E1\n"},{"Metadata/slice_info.config",slice_info}});
    REQUIRE_NOTHROW(verify_export_archive(archive,1,d));REQUIRE_THROWS(verify_export_archive(archive,2,d));
    ExportFiles files(f.path.string());fs::copy_file(archive,files.stage());REQUIRE_NOTHROW(files.publish("part.gcode.3mf",export_digest(files.stage())));
}
TEST_CASE("unsliced wrong mixed duplicate and corrupted archives never qualify", "[ExportFiles][Regression]") {
    Folder f;write((f.path/"source").string());auto d=export_digest((f.path/"source").string());const auto p=(f.path/"bad.3mf").string();
    const auto kind=GENERATE(0,1,2,3,4,5);
    std::vector<std::pair<std::string,std::string>> entries={{"Metadata/slice_info.config",slice_info}};
    if(kind!=0)entries.push_back({"Metadata/plate_1.gcode",kind==1?"WRONG":"G1 X12 E1\n"});
    if(kind==2)entries.push_back({"Metadata/plate_2.gcode","G1 X12 E1\n"});
    if(kind==3)entries.push_back({"Metadata/plate_1.gcode","G1 X12 E1\n"});
    if(kind==4)entries.push_back({"../escape","x"});zip(p,entries);if(kind==5)write(p,"not a zip");
    REQUIRE_THROWS(verify_export_archive(p,1,d));
}
TEST_CASE("archive rejects private host keys embedded presets and wrong plate metadata", "[ExportFiles]") {
    Folder f;write((f.path/"source").string());const auto d=export_digest((f.path/"source").string());const auto p=(f.path/"private.3mf").string();
    const auto kind=GENERATE(0,1,2);
    std::vector<std::pair<std::string,std::string>> entries={{"Metadata/plate_1.gcode","G1 X12 E1\n"},{"Metadata/slice_info.config",kind==2?"<config/>":slice_info}};
    if(kind==0)entries.push_back({"Metadata/project_settings.config","{\"printhost_apikey\":\"SYNTHETIC_SECRET\"}"});
    if(kind==1)entries.push_back({"Metadata/machine_settings_1.config","{\"printhost_password\":\"SYNTHETIC_SECRET\"}"});
    zip(p,entries);REQUIRE_THROWS(verify_export_archive(p,1,d));
}
TEST_CASE("nonregular oversized and missing artifacts fail before reading", "[ExportFiles]") {
    Folder f;const auto path=(f.path/"artifact").string();
    REQUIRE(::mkfifo(path.c_str(),0600)==0);REQUIRE_THROWS(export_digest(path));REQUIRE_THROWS(export_file_stamp(path));
    fs::remove(path);write(path);fs::resize_file(path,(uint64_t(1)<<30)+1);REQUIRE_THROWS(export_digest(path));
    fs::remove(path);REQUIRE_THROWS(export_digest(path));
    REQUIRE_THROWS(ExportFiles((f.path/"missing").string()));
}
TEST_CASE("export protocol refuses extra properties NUL and cross-session context", "[ExportActions]") {
    ExportActionCore c("session");c.publish(context());auto r=request();r["overwrite"]=true;REQUIRE(call(c,"slice_export",r).is_error);
    r=request();r["filename"]=std::string("part\0.gcode",11);REQUIRE(call(c,"slice_export",r).is_error);
    r=request();r["context"]="different:4:42:1:gcode";REQUIRE(call(c,"slice_export",r).is_error);REQUIRE_FALSE(c.take_start());
}
TEST_CASE("export credentials stay distinct from all existing MCP scopes", "[ExportActions]") {
    Folder f;std::string error;
    auto token=load_or_create_token(f.path,error,CredentialScope::ExportActions);REQUIRE(token.size()==64);
    for(auto scope:{CredentialScope::Inspection,CredentialScope::SliceActions,CredentialScope::ProcessActions}) {
        REQUIRE(mcp_dir(f.path,scope)!=mcp_dir(f.path,CredentialScope::ExportActions));REQUIRE(load_or_create_token(f.path,error,scope)!=token);
    }
}
#endif
