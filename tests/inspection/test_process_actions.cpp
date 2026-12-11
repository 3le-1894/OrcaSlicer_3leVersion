#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "slic3r/GUI/Mcp/ProcessActionCore.hpp"
#include "slic3r/GUI/Mcp/ProcessTransaction.hpp"
#include "slic3r/GUI/Mcp/McpToken.hpp"
#include "slic3r/GUI/Mcp/InspectionCore.hpp"
#include "slic3r/GUI/Mcp/SliceActionCore.hpp"
#include <boost/filesystem.hpp>
#include <limits>
#include <thread>
using namespace Slic3r::GUI::Mcp;
using Slic3r::GUI::ToolResult;
using nlohmann::json;
namespace {
ToolResult invoke(ProcessActionCore& c,const char* key,json args=json::object())
{ Slic3r::GUI::NativeCommand command;command.key=key;return c.call(command,args); }
ProcessContext context(uint64_t revision=3)
{
    ProcessContext out;out.revision=revision;
    out.values={{"layer_height",0.2},{"wall_loops",2},{"top_shell_layers",3},{"bottom_shell_layers",3},
        {"sparse_infill_density",15},{"sparse_infill_pattern","gyroid"},{"sparse_infill_strategy","default"}};
    out.definitions={{"layer_height",{{"type","number"},{"minimum",0.08},{"maximum",0.3}}},
        {"wall_loops",{{"type","integer"},{"minimum",0},{"maximum",1000}}},
        {"top_shell_layers",{{"type","integer"},{"minimum",0},{"maximum",1000}}},
        {"bottom_shell_layers",{{"type","integer"},{"minimum",0},{"maximum",1000}}},
        {"sparse_infill_density",{{"type","number"},{"minimum",0},{"maximum",100}}},
        {"sparse_infill_pattern",{{"type","enum"},{"enum",{"gyroid","grid"}}}},
        {"sparse_infill_strategy",{{"type","enum"},{"enum",{"default","adaptive"}}}}};
    return out;
}
json change(std::string key="layer_height",json value=0.16) {return json::array({{{"key",key},{"value",value}}});}
json request(std::string id="one",uint64_t revision=3,json changes=change())
{return {{"request_id",id},{"context","session:"+std::to_string(revision)},{"changes",changes}};}
json status(ProcessActionCore& c,std::string id="one") {return invoke(c,"project_process_status",{{"job",id}}).data;}
}
TEST_CASE("process actions require their own explicit port and expose only project tools","[ProcessActions]")
{
    REQUIRE_FALSE(ProcessActionCore::requested_port(nullptr));
    REQUIRE(*ProcessActionCore::requested_port("13621")==13621);
    for(const char* s:{"","0","65536"," 13621","13621x","-1"}) REQUIRE_THROWS_AS(ProcessActionCore::requested_port(s),std::invalid_argument);
    ProcessActionCore c("session"); REQUIRE(c.catalog().sealed()); REQUIRE(c.catalog().commands().size()==3);
    REQUIRE(c.catalog().find("project_process_apply")->read_only==false);
    REQUIRE(c.catalog().find("project_process_context")->read_only);
    for(const char* key:{"plate_slice","settings_set","preset_save","printer_command","project_process_cancel"}) REQUIRE(invoke(c,key).is_error);
    InspectionCore inspection; SliceActionCore slice("session");
    REQUIRE(inspection.catalog().commands().size()==4); REQUIRE(slice.catalog().commands().size()==4);
    REQUIRE(inspection.catalog().find("project_process_apply")==nullptr); REQUIRE(slice.catalog().find("project_process_apply")==nullptr);
}
TEST_CASE("only typed finite bounded process values pass policy","[ProcessActions]")
{
    auto c=context(); REQUIRE(process_edit_keys().size()==7);
    for(const auto& key:process_edit_keys()) REQUIRE(validate_process_changes(change(key,c.values.at(key)),c).empty());
    const auto value=GENERATE(json("0.16"),json("0.16junk"),json(true),json(nullptr),json::array(),json::object(),json(0.01),json(0.5),json(std::numeric_limits<double>::infinity()),json(std::numeric_limits<double>::quiet_NaN()));
    REQUIRE_FALSE(validate_process_changes(change("layer_height",value),c).empty());
    REQUIRE_FALSE(validate_process_changes(change("wall_loops",2.5),c).empty());
    REQUIRE_FALSE(validate_process_changes(change("wall_loops",2.0),c).empty());
    REQUIRE_FALSE(validate_process_changes(change("wall_loops",-1),c).empty());
    REQUIRE_FALSE(validate_process_changes(change("wall_loops",uint64_t(-1)),c).empty());
    REQUIRE_FALSE(validate_process_changes(change("sparse_infill_pattern","Gyroid"),c).empty());
    REQUIRE_FALSE(validate_process_changes(change("sparse_infill_strategy","../script"),c).empty());
}
TEST_CASE("a whole invalid batch is rejected before any native start","[ProcessActions]")
{
    ProcessActionCore c("session");c.publish(context());
    for(const auto& changes:std::vector<json>{json::array(),json::object(),change("post_process","script"),
        json::array({{{"key","wall_loops"},{"value",2},{"extra",1}}}),
        json::array({{{"key","wall_loops"},{"value",2}},{{"key","wall_loops"},{"value",4}}}),
        json::array({{{"key","layer_height"},{"value",0.16}},{{"key","wall_loops"},{"value","bad"}}})}) {
        REQUIRE(invoke(c,"project_process_apply",request("one",3,changes)).is_error);
        REQUIRE_FALSE(c.take_start());
    }
    auto missing=context();missing.definitions.erase("layer_height");
    REQUIRE(validate_process_changes(change(),missing)=="definition_unavailable");
}
TEST_CASE("disconnected callers recover immutable process receipts without repeating callbacks","[ProcessActions][Regression]")
{
    ProcessActionCore c("session");c.publish(context());auto args=request();
    REQUIRE(invoke(c,"project_process_apply",args).data.at("state")=="queued");
    REQUIRE(invoke(c,"project_process_apply",args).data.at("state")=="queued");
    REQUIRE(c.take_start());REQUIRE_FALSE(c.take_start());
    REQUIRE(invoke(c,"project_process_apply",args).data.at("state")=="starting");
    c.update("one",{"applied","ok",{{"layer_height",0.2}},{{"layer_height",0.16}},true});
    c.invalidate();
    REQUIRE(invoke(c,"project_process_apply",args).data.at("state")=="applied");
    c.update("one",{"rejected","late"});
    REQUIRE(status(c).at("state")=="applied");
    REQUIRE_FALSE(c.take_start());
    REQUIRE(invoke(c,"project_process_apply",request("one",3,change("wall_loops",3))).is_error);
    ProcessActionCore restarted("different-session");restarted.publish(context());
    REQUIRE(invoke(restarted,"project_process_apply",args).is_error);
    REQUIRE(invoke(restarted,"project_process_status",{{"job","one"}}).is_error);
}
TEST_CASE("context changes and native refusal supersede queued process edits","[ProcessActions][Regression]")
{
    ProcessActionCore c("session");c.publish(context());
    REQUIRE_FALSE(invoke(c,"project_process_apply",request()).is_error);
    auto next=context(); const bool revision=GENERATE(true,false);
    if(revision) ++next.revision; else next.refusal="native_busy";
    c.publish(next);REQUIRE_FALSE(c.take_start());REQUIRE(status(c).at("state")=="superseded");
    REQUIRE(invoke(c,"project_process_apply",request("next")).is_error);
}
TEST_CASE("stale unavailable and expired process contexts cannot dispatch","[ProcessActions]")
{
    ProcessActionCore c("session");auto now=ProcessActionCore::Clock::now();
    c.publish(context(),now-std::chrono::seconds(6));REQUIRE(invoke(c,"project_process_apply",request()).is_error);
    c.publish(context());REQUIRE_FALSE(invoke(c,"project_process_apply",request()).is_error);
    c.invalidate();REQUIRE_FALSE(c.take_start());
    c.publish(context(),now+std::chrono::seconds(11));REQUIRE_FALSE(c.take_start(now+std::chrono::seconds(11)));
    REQUIRE(status(c).at("code")=="queue_expired_not_started");
}
TEST_CASE("an indeterminate process edit blocks fresh work while allowing receipt recovery","[ProcessActions]")
{
    ProcessActionCore c("session");c.publish(context());auto args=request();
    invoke(c,"project_process_apply",args);REQUIRE(c.take_start());c.update("one",{"indeterminate","inspect"});c.publish(context());
    REQUIRE(invoke(c,"project_process_apply",request("two")).is_error);
    REQUIRE(invoke(c,"project_process_apply",args).data.at("state")=="indeterminate");
    REQUIRE_FALSE(invoke(c,"project_process_context").data.at("ready").get<bool>());
}
TEST_CASE("endpoint shutdown distinguishes undispatched and dispatched process work","[ProcessActions]")
{
    ProcessActionCore c("session");c.publish(context());invoke(c,"project_process_apply",request());
    const bool dispatched=GENERATE(true,false);if(dispatched) REQUIRE(c.take_start());
    c.stop();REQUIRE_FALSE(c.take_start());REQUIRE(invoke(c,"project_process_apply",request()).is_error);
}
TEST_CASE("bounded process history is retained and new work is refused at capacity","[ProcessActions]")
{
    ProcessActionCore c("session");
    for(size_t i=0;i<ProcessActionCore::max_jobs;++i){c.publish(context());auto id=std::to_string(i);
        REQUIRE_FALSE(invoke(c,"project_process_apply",request(id)).is_error);REQUIRE(c.take_start());c.update(id,{"unchanged","ok"});}
    c.publish(context());REQUIRE(invoke(c,"project_process_apply",request("overflow")).is_error);
    REQUIRE(invoke(c,"project_process_apply",request("0")).data.at("state")=="unchanged");
}
TEST_CASE("concurrent duplicate process submissions produce a single native dispatch","[ProcessActions]")
{
    ProcessActionCore c("session");c.publish(context());std::vector<ToolResult> results(8);std::vector<std::thread> threads;
    for(size_t i=0;i<results.size();++i) threads.emplace_back([&,i]{results[i]=invoke(c,"project_process_apply",request());});
    for(auto& thread:threads)thread.join();for(const auto& r:results)REQUIRE_FALSE(r.is_error);
    REQUIRE(c.take_start());REQUIRE_FALSE(c.take_start());
}
TEST_CASE("process callback failures restore the full snapshot or report uncertainty","[ProcessActions][Regression]")
{
    struct State {int process=2,unrelated=7,counter=0;bool dialog=false;};
    const State before;State state=before;int callbacks=0;
    auto result=process_transaction([&]{++callbacks;state={4,99,1,true};throw std::runtime_error("callback");},
        [&]{state=before;},[&]{return state.process==before.process && state.unrelated==before.unrelated && state.counter==0 && !state.dialog;});
    REQUIRE(result==ProcessTransaction::Restored);REQUIRE(callbacks==1);REQUIRE(state.unrelated==7);REQUIRE_FALSE(state.dialog);
    REQUIRE(process_transaction([]{throw 1;},[]{throw 2;},[]{return true;})==ProcessTransaction::Indeterminate);
    REQUIRE(process_transaction([]{throw 1;},[]{},[]{return false;})==ProcessTransaction::Indeterminate);
    REQUIRE(process_transaction([]{},[]{throw 1;},[]{return false;})==ProcessTransaction::Applied);
}
TEST_CASE("third process credentials preserve both existing credential namespaces","[ProcessActions][Regression]")
{
    namespace fs=boost::filesystem;auto dir=fs::temp_directory_path()/fs::unique_path("orca-process-%%%%-%%%%");fs::create_directory(dir);
    struct Cleanup{fs::path dir;~Cleanup(){fs::remove_all(dir);}}cleanup{dir};std::string error;
    auto read=load_or_create_token(dir,error),slice=load_or_create_token(dir,error,CredentialScope::SliceActions),process=load_or_create_token(dir,error,CredentialScope::ProcessActions);
    REQUIRE(process.size()==64);REQUIRE(process!=read);REQUIRE(process!=slice);REQUIRE(read!=slice);
    REQUIRE(load_or_create_token(dir,error)==read);REQUIRE(load_or_create_token(dir,error,CredentialScope::SliceActions)==slice);
    REQUIRE(discovery_path(dir).parent_path().filename()=="mcp-inspection");
    REQUIRE(discovery_path(dir,CredentialScope::SliceActions).parent_path().filename()=="mcp-slice-actions");
    REQUIRE(discovery_path(dir,CredentialScope::ProcessActions).parent_path().filename()=="mcp-process-actions");
}
