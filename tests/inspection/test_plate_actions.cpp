#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "slic3r/GUI/Mcp/PlateActionCore.hpp"
#include "slic3r/GUI/Mcp/ExportActionCore.hpp"
#include "slic3r/GUI/Mcp/SliceActionCore.hpp"
#include "slic3r/GUI/Mcp/ProcessActionCore.hpp"
#include "slic3r/GUI/Mcp/InspectionCore.hpp"
#include "slic3r/GUI/Mcp/McpToken.hpp"
#include <boost/filesystem.hpp>
#include <thread>
#include <set>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
using namespace Slic3r::GUI::Mcp;
using Slic3r::GUI::ToolResult;
using nlohmann::json;
namespace {
ToolResult call(PlateActionCore& c, const char* key, json args = json::object()) {
    Slic3r::GUI::NativeCommand n; n.key=key; return c.call(n,args);
}
PlateContext context() {return {7,1,{101,102,103},{}};}
json request(std::string id = "one", int target = 2) {return {{"request_id",id},{"context","session:7"},{"plate",target}};}
json status(PlateActionCore& c, std::string id = "one") {return call(c,"plate_selection_status",{{"job",id}}).data;}
}
TEST_CASE("plate selection stays off without a valid explicit port", "[PlateActions]") {
    REQUIRE_FALSE(PlateActionCore::requested_port(nullptr));
    REQUIRE(*PlateActionCore::requested_port("13623")==13623);
    const auto bad=GENERATE("","0","-1","65536"," 13623","+13623","13623x");
    REQUIRE_THROWS(PlateActionCore::requested_port(bad));
}
TEST_CASE("plate selection adds three narrow tools without widening other catalogs", "[PlateActions]") {
    PlateActionCore c("session"); REQUIRE(c.catalog().commands().size()==3);
    REQUIRE(InspectionCore().catalog().commands().size()==4);
    REQUIRE(SliceActionCore("s").catalog().commands().size()==4);
    REQUIRE(ProcessActionCore("s").catalog().commands().size()==3);
    REQUIRE(ExportActionCore("s").catalog().commands().size()==3);
    for (const auto& n:c.catalog().commands()) {
        REQUIRE(n.read_only==(n.key!="plate_select")); REQUIRE_FALSE(n.journal); REQUIRE_FALSE(n.open_world); REQUIRE_FALSE(n.run);
    }
    REQUIRE(call(c,"slice_start",request()).is_error);
    REQUIRE(call(c,"execute",{{"script","SECRET"}}).is_error);
}
TEST_CASE("selection context exposes ordered one based plate identities without settings", "[PlateActions]") {
    PlateActionCore c("session"); c.publish(context()); const auto r=call(c,"plate_selection_context");
    REQUIRE_FALSE(r.is_error); REQUIRE(r.data["selected"]==1); REQUIRE(r.data["prepare_only"]==true);
    REQUIRE(r.data["plates"][1]["plate"]==2); REQUIRE(r.data["plates"][1]["stable_id"]=="102");
    REQUIRE_FALSE(r.data.contains("settings")); REQUIRE_FALSE(r.data.contains("token"));
}
TEST_CASE("selection rejects malformed indices and arbitrary arguments", "[PlateActions]") {
    PlateActionCore c("session"); c.publish(context()); auto r=request();
    const auto value=GENERATE(json(-1),json(0),json(4),json(37),json(1.0),json(1.5),json("2"),json(true),json(nullptr),json(uint64_t(-1)));
    r["plate"]=value; REQUIRE(call(c,"plate_select",r).is_error); REQUIRE_FALSE(c.take_start());
}
TEST_CASE("selection requires explicit bounded unaliased arguments", "[PlateActions]") {
    PlateActionCore c("session");c.publish(context());auto r=request();const auto which=GENERATE(0,1,2,3,4,5,6);
    if(which==0)r.erase("plate"); if(which==1)r.erase("context"); if(which==2)r["index"]=2;
    if(which==3)r["request_id"]=std::string(101,'x'); if(which==4)r["context"]=std::string(257,'x');
    if(which==5)r["request_id"]=std::string("x\0y",3); if(which==6)r["request_id"]="";
    REQUIRE(call(c,"plate_select",r).is_error);REQUIRE_FALSE(c.take_start());
}
TEST_CASE("unavailable or stale selection context cannot queue native work", "[PlateActions]") {
    PlateActionCore c("session");REQUIRE(call(c,"plate_select",request()).is_error);
    auto x=context();x.refusal=GENERATE("prepare_view_required","native_busy_or_completion_pending","native_update_pending",
        "disable_automatic_slicing_before_selection","broken_filament_identity","gui_unavailable_or_selection_uncertain","editing_in_progress");
    c.publish(x); REQUIRE(call(c,"plate_select",request()).is_error); REQUIRE_FALSE(c.take_start());
    c.publish(context(),PlateActionCore::Clock::now()-std::chrono::seconds(6)); REQUIRE(call(c,"plate_select",request()).is_error);
}
TEST_CASE("invalid native plate inventories are never actionable", "[PlateActions]") {
    PlateActionCore c("session");auto x=context();const auto which=GENERATE(0,1,2,3,4,5);
    if(which==0)x.revision=0;if(which==1)x.ids.clear();if(which==2)x.ids[1]=0;if(which==3)x.ids[1]=x.ids[0];
    if(which==4)x.selected=4;if(which==5)x.ids.resize(37,999);
    c.publish(x);REQUIRE(call(c,"plate_select",request()).is_error);REQUIRE_FALSE(c.take_start());
}
TEST_CASE("concurrent exact retries reserve just one selection", "[PlateActions][Regression]") {
    PlateActionCore c("session");c.publish(context());std::vector<ToolResult> results(12);std::vector<std::thread> threads;
    for(size_t i=0;i<results.size();++i)threads.emplace_back([&,i]{results[i]=call(c,"plate_select",request());});
    for(auto& t:threads)t.join();for(const auto& r:results)REQUIRE_FALSE(r.is_error);
    REQUIRE(c.take_start());REQUIRE_FALSE(c.take_start());REQUIRE(call(c,"plate_select",request("two")).is_error);
    auto r=request();r["plate"]=3;REQUIRE(call(c,"plate_select",r).is_error);
}
TEST_CASE("queued selection checks revision selection identity and order before starting", "[PlateActions][Regression]") {
    PlateActionCore c("session");c.publish(context());REQUIRE_FALSE(call(c,"plate_select",request()).is_error);
    auto x=context();const auto which=GENERATE(0,1,2,3,4,5);
    if(which==0)++x.revision;if(which==1)x.selected=2;if(which==2)x.ids[1]=202;if(which==3)std::swap(x.ids[0],x.ids[1]);
    if(which==4)x.ids.pop_back();if(which==5)x.refusal="native_busy_or_completion_pending";
    c.publish(x);c.publish(context());REQUIRE_FALSE(c.take_start());REQUIRE(status(c)["state"]=="rejected");
}
TEST_CASE("temporary context loss permanently rejects queued selection", "[PlateActions][Regression]") {
    PlateActionCore c("session");c.publish(context());call(c,"plate_select",request());c.invalidate();c.publish(context());
    REQUIRE_FALSE(c.take_start());REQUIRE(status(c)["state"]=="rejected");
}
TEST_CASE("old selection retries return immutable history without navigating", "[PlateActions][Regression]") {
    PlateActionCore c("session");c.publish(context());call(c,"plate_select",request());REQUIRE(c.take_start());
    c.update("one",{"succeeded","selected",2,true});const auto old=status(c);
    auto x=context();x.revision=9;x.selected=3;c.publish(x);
    REQUIRE(call(c,"plate_select",request()).data==old);REQUIRE_FALSE(c.take_start());
    c.update("one",{"indeterminate","late"});REQUIRE(status(c)==old);
    REQUIRE(call(c,"plate_selection_status",{{"job","unowned"}}).is_error);
    c.stop();REQUIRE(call(c,"plate_select",request()).data==old);REQUIRE(status(c)==old);
}
TEST_CASE("indeterminate selection blocks new work but keeps its retry receipt", "[PlateActions]") {
    PlateActionCore c("session");c.publish(context());call(c,"plate_select",request());REQUIRE(c.take_start());
    c.update("one",{"indeterminate","inspect_before_retry"});
    REQUIRE_FALSE(call(c,"plate_select",request()).is_error);REQUIRE(call(c,"plate_select",request("two")).is_error);
}
TEST_CASE("selection queue expires and shutdown distinguishes started work", "[PlateActions]") {
    const bool started=GENERATE(false,true);PlateActionCore c("session");c.publish(context());call(c,"plate_select",request());
    if(started)REQUIRE(c.take_start());c.stop();c.publish(context());
    REQUIRE(status(c)["state"]==(started?"indeterminate":"rejected"));REQUIRE_FALSE(c.take_start());
    REQUIRE(call(c,"plate_select",request("two")).is_error);
}
TEST_CASE("queued selection expires before a delayed GUI timer can start it", "[PlateActions]") {
    PlateActionCore c("session");c.publish(context());call(c,"plate_select",request());
    REQUIRE_FALSE(c.take_start(PlateActionCore::Clock::now()+std::chrono::seconds(11)));
    REQUIRE(status(c)["code"]=="queue_expired_not_started");
}
TEST_CASE("selection retains bounded receipts instead of forgetting duplicate protection", "[PlateActions]") {
    PlateActionCore c("session");c.publish(context());
    for(int i=0;i<64;++i) {const auto id=std::to_string(i);REQUIRE_FALSE(call(c,"plate_select",request(id)).is_error);REQUIRE(c.take_start());c.update(id,{"rejected","synthetic"});}
    REQUIRE(call(c,"plate_select",request("overflow")).is_error);REQUIRE_FALSE(call(c,"plate_select",request("0")).is_error);
}
TEST_CASE("plate credentials occupy a new private namespace without aliasing older scopes", "[PlateActions]") {
    namespace fs=boost::filesystem;const auto root=fs::temp_directory_path()/fs::unique_path("orca-plate-%%%%-%%%%");
    fs::create_directory(root);fs::permissions(root,fs::owner_all);
    struct Cleanup {fs::path path;~Cleanup(){boost::system::error_code ec;fs::remove_all(path,ec);}} cleanup{root};
    std::set<std::string> tokens;std::set<std::string> paths;
    for(const auto scope:{CredentialScope::Inspection,CredentialScope::SliceActions,CredentialScope::ProcessActions,CredentialScope::ExportActions,CredentialScope::PlateActions}) {
        std::string error;const auto token=load_or_create_token(root,error,scope);REQUIRE(error.empty());REQUIRE(token.size()==64);
        REQUIRE(load_or_create_token(root,error,scope)==token);tokens.insert(token);paths.insert(mcp_dir(root,scope).filename().string());
    }
    REQUIRE(tokens.size()==5);REQUIRE(paths==std::set<std::string>{"mcp-inspection","mcp-slice-actions","mcp-process-actions","mcp-export-actions","mcp-plate-actions"});
    REQUIRE_THROWS(mcp_dir(root,static_cast<CredentialScope>(999)));
}
TEST_CASE("plate discovery publication and shutdown cannot overwrite or remove another scope", "[PlateActions][Regression]") {
    namespace fs=boost::filesystem;
    const auto root=fs::temp_directory_path()/fs::unique_path("orca-discovery-%%%%-%%%%");
    fs::create_directory(root);fs::permissions(root,fs::owner_all);
    struct Cleanup {fs::path path;~Cleanup(){boost::system::error_code ec;fs::remove_all(path,ec);}} cleanup{root};
    const std::vector<CredentialScope> scopes={CredentialScope::Inspection,CredentialScope::SliceActions,CredentialScope::ProcessActions,CredentialScope::ExportActions,CredentialScope::PlateActions};
#ifdef _WIN32
    const auto pid=GetCurrentProcessId();
#else
    const auto pid=getpid();
#endif
    std::map<CredentialScope,json> records;
    std::map<CredentialScope,std::string> tokens;
    std::set<std::string> paths;
    for(size_t i=0;i<scopes.size();++i) {
        const auto scope=scopes[i];std::string error;
        tokens[scope]=load_or_create_token(root,error,scope);REQUIRE(error.empty());
        const auto file=discovery_path(root,scope);REQUIRE(file.parent_path()==mcp_dir(root,scope));paths.insert(file.string());
        records[scope]={{"pid",pid},{"port",13640+i},{"token",tokens[scope]},{"scope",int(scope)}};
        REQUIRE(write_discovery(root,records[scope],error,scope));REQUIRE(error.empty());
        REQUIRE(load_discovery(root,scope)==records[scope]);
    }
    REQUIRE(paths.size()==5);
    for(const auto scope:scopes)REQUIRE(load_discovery(root,scope)==records[scope]);
    remove_discovery(root,CredentialScope::PlateActions);
    REQUIRE(load_discovery(root,CredentialScope::PlateActions).is_null());
    for(const auto scope:scopes) {
        if(scope!=CredentialScope::PlateActions)REQUIRE(load_discovery(root,scope)==records[scope]);
        std::string error;REQUIRE(load_or_create_token(root,error,scope)==tokens[scope]);
    }
    REQUIRE_THROWS(discovery_path(root,static_cast<CredentialScope>(999)));
}
