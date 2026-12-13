#include "slic3r/GUI/Mcp/ProcessActionCore.hpp"
#include "slic3r/GUI/Mcp/PlateActionCore.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "slic3r/GUI/Mcp/McpHttpServer.hpp"
#include "slic3r/GUI/Mcp/McpProtocol.hpp"
#include "slic3r/GUI/Mcp/InspectionCore.hpp"
#include "slic3r/GUI/Mcp/SliceActionCore.hpp"
#include "slic3r/GUI/Mcp/McpToken.hpp"
#include <boost/filesystem.hpp>

#include <boost/asio/buffer.hpp>
#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/address.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/http/field.hpp>
#include <boost/beast/http/message.hpp>
#include <boost/beast/http/read.hpp>
#include <boost/beast/http/string_body.hpp>
#include <boost/beast/http/verb.hpp>
#include <boost/beast/http/write.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Slic3r::GUI::Mcp;
namespace net  = boost::asio;
namespace http = boost::beast::http;
using tcp      = net::ip::tcp;

namespace {

const std::string kToken = "test-token";

struct Response
{
    int         status = 0;
    std::string body;
    std::string allow;
    std::string www_authenticate;
};

struct Request
{
    http::verb  method = http::verb::post;
    std::string target = "/mcp";
    std::string host;   // default: 127.0.0.1:<port>
    std::string origin;
    std::string content_type = "application/json";
    std::string token        = kToken;
    std::string body         = R"({"jsonrpc":"2.0","id":1,"method":"ping"})";
};

Response send(uint16_t port, const Request& r)
{
    net::io_context ioc;
    tcp::socket     socket(ioc);
    socket.connect(tcp::endpoint(net::ip::make_address("127.0.0.1"), port));
    http::request<http::string_body> req{r.method, r.target, 11};
    req.set(http::field::host, r.host.empty() ? "127.0.0.1:" + std::to_string(port) : r.host);
    if (!r.origin.empty())
        req.set(http::field::origin, r.origin);
    if (!r.content_type.empty())
        req.set(http::field::content_type, r.content_type);
    if (!r.token.empty())
        req.set(http::field::authorization, "Bearer " + r.token);
    req.body() = r.body;
    req.prepare_payload();
    http::write(socket, req);
    boost::beast::flat_buffer          buffer;
    http::response<http::string_body> res;
    http::read(socket, buffer, res);
    return {int(res.result_int()), res.body(), std::string(res[http::field::allow]), std::string(res[http::field::www_authenticate])};
}

// A server whose handler replies with the request body, after an optional delay.
struct EchoServer
{
    std::atomic<int> delay_ms{0};
    McpHttpServer    server;

    explicit EchoServer(HttpLimits limits = {})
        : server(kToken,
                 [this](const PostRequest& r) {
                     if (int d = delay_ms.load())
                         std::this_thread::sleep_for(std::chrono::milliseconds(d));
                     return PostReply{200, r.body};
                 },
                 limits)
    {
        std::string err;
        REQUIRE(server.start(0, err));
    }
};

} // namespace

TEST_CASE("validate_request applies the endpoint rules", "[Mcp]")
{
    struct Case
    {
        HttpRequestView view;
        int             status;
    };
    HttpRequestView ok{"POST", "/mcp", "127.0.0.1:4000", "", "application/json", "Bearer secret", 10};
    auto with = [&](auto change) {
        HttpRequestView v = ok;
        change(v);
        return v;
    };
    const Case c = GENERATE_COPY(values<Case>({
        {ok, 0},
        {with([](HttpRequestView& v) { v.host = "localhost:4000"; }), 0},
        {with([](HttpRequestView& v) { v.content_type = "application/json; charset=utf-8"; }), 0},
        {with([](HttpRequestView& v) { v.origin = "http://localhost:3000"; }), 0},
        {with([](HttpRequestView& v) { v.target = "/mcp?x=1"; }), 0},
        {with([](HttpRequestView& v) { v.target = "/other"; }), 404},
        {with([](HttpRequestView& v) { v.method = "GET"; }), 405},
        {with([](HttpRequestView& v) { v.method = "DELETE"; }), 405},
        {with([](HttpRequestView& v) { v.host = "evil.com:4000"; }), 403},
        {with([](HttpRequestView& v) { v.host = "127.0.0.1:4001"; }), 403},
        {with([](HttpRequestView& v) { v.origin = "http://evil.com"; }), 403},
        {with([](HttpRequestView& v) { v.origin = "null"; }), 403},
        {with([](HttpRequestView& v) { v.authorization = ""; }), 401},
        {with([](HttpRequestView& v) { v.authorization = "Bearer wrong"; }), 401},
        {with([](HttpRequestView& v) { v.content_type = "text/plain"; }), 415},
        {with([](HttpRequestView& v) { v.body_size = 100; }), 413},
    }));
    CHECK(validate_request(c.view, 4000, "secret", 50).status == c.status);
}

TEST_CASE("an authorized POST reaches the handler and gets 200 JSON", "[Mcp]")
{
    EchoServer s;
    const Response r = send(s.server.port(), {});
    CHECK(r.status == 200);
    CHECK(r.body.find("ping") != std::string::npos);
}

TEST_CASE("the server rejects requests that break the endpoint rules", "[Mcp]")
{
    EchoServer s;
    const uint16_t port = s.server.port();
    Request no_token;
    no_token.token = "";
    const Response unauth = send(port, no_token);
    CHECK(unauth.status == 401);
    CHECK(unauth.www_authenticate == "Bearer");

    Request get;
    get.method = http::verb::get;
    const Response get_r = send(port, get);
    CHECK(get_r.status == 405);
    CHECK(get_r.allow == "POST");

    Request origin;
    origin.origin = "http://evil.example";
    CHECK(send(port, origin).status == 403);

    Request plain;
    plain.content_type = "text/plain";
    CHECK(send(port, plain).status == 415);
}

TEST_CASE("an incomplete request is closed after the read timeout", "[Mcp]")
{
    HttpLimits limits;
    limits.read_timeout = std::chrono::milliseconds(300);
    EchoServer s(limits);

    net::io_context ioc;
    tcp::socket     socket(ioc);
    socket.connect(tcp::endpoint(net::ip::make_address("127.0.0.1"), s.server.port()));
    const std::string partial = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n";
    net::write(socket, net::buffer(partial));
    const auto start = std::chrono::steady_clock::now();
    char       byte;
    boost::system::error_code ec;
    socket.read_some(net::buffer(&byte, 1), ec);
    const auto waited = std::chrono::steady_clock::now() - start;
    CHECK(ec); // closed without a reply
    CHECK(waited < std::chrono::seconds(3));
}

TEST_CASE("stop() returns promptly with idle keep-alive connections and releases the port", "[Mcp]")
{
    auto           s    = std::make_unique<EchoServer>();
    const uint16_t port = s->server.port();
    net::io_context ioc;
    std::vector<std::unique_ptr<tcp::socket>> idle;
    for (int i = 0; i < 3; ++i) {
        idle.push_back(std::make_unique<tcp::socket>(ioc));
        idle.back()->connect(tcp::endpoint(net::ip::make_address("127.0.0.1"), port));
    }
    const auto start = std::chrono::steady_clock::now();
    s->server.stop();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
    s.reset();

    McpHttpServer again(kToken, [](const PostRequest&) { return PostReply{200, "{}"}; });
    std::string   err;
    CHECK(again.start(port, err));
}

TEST_CASE("a handler blocked on one connection does not delay a request on another", "[Mcp]")
{
    EchoServer     s;
    const uint16_t port = s.server.port();
    s.delay_ms          = 1500;
    auto slow           = std::async(std::launch::async, [port] { return send(port, {}); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    s.delay_ms       = 0;
    const auto start = std::chrono::steady_clock::now();
    CHECK(send(port, {}).status == 200);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(1000));
    CHECK(slow.get().status == 200);
}

TEST_CASE("at the connection cap a new connection evicts one waiting on its client", "[Mcp]")
{
    HttpLimits limits;
    limits.max_connections  = 4;
    limits.overflow_reserve = 1;
    EchoServer     s(limits);
    const uint16_t port = s.server.port();

    net::io_context ioc;
    std::vector<std::unique_ptr<tcp::socket>> waiting;
    for (int i = 0; i < 5; ++i) { // fills the cap and the reserve with incomplete requests
        waiting.push_back(std::make_unique<tcp::socket>(ioc));
        waiting.back()->connect(tcp::endpoint(net::ip::make_address("127.0.0.1"), port));
        net::write(*waiting.back(), net::buffer(std::string("POST /mcp HTTP/1.1\r\n")));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(send(port, {}).status == 200);
}

TEST_CASE("with every connection dispatched a new connection takes an overflow place, and beyond it is closed", "[Mcp]")
{
    HttpLimits limits;
    limits.max_connections  = 2;
    limits.overflow_reserve = 1;
    EchoServer     s(limits);
    const uint16_t port = s.server.port();
    s.delay_ms          = 1500;
    std::vector<std::future<Response>> busy;
    for (int i = 0; i < 2; ++i)
        busy.push_back(std::async(std::launch::async, [port] { return send(port, {}); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Third connection: nothing is evictable, so it takes the reserve place and is served.
    auto reserve = std::async(std::launch::async, [port] { return send(port, {}); });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Fourth: cap and reserve are all dispatched, so it is closed.
    bool closed = false;
    try {
        send(port, {});
    } catch (const std::exception&) {
        closed = true;
    }
    CHECK(closed);
    CHECK(reserve.get().status == 200);
    for (auto& b : busy)
        CHECK(b.get().status == 200);
}


TEST_CASE("Authenticated HTTP reaches only cached inspection commands", "[Inspection][McpHttp]")
{
    using nlohmann::json;
    InspectionCore core;
    core.publish({{"app", {{"printer", "Vulcan"}}}});
    McpProtocol protocol(core.catalog(), core, {});
    McpHttpServer server(kToken, [&](const PostRequest& r) { return protocol.handle_post(r); });
    std::string error;
    REQUIRE(server.start(0, error));
    Request request;
    request.body = R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"app_state","arguments":{}}})";
    const auto good = send(server.port(), request);
    REQUIRE(good.status == 200);
    const auto data = json::parse(json::parse(good.body).at("result").at("content")[0].at("text").get<std::string>());
    REQUIRE(data.at("printer") == "Vulcan");
    REQUIRE(data.at("snapshot_sequence") == 1);
    request.token = "incorrect";
    REQUIRE(send(server.port(), request).status == 401);
    request.token = kToken;
    request.body = R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"tool_call","arguments":{"tool":"settings_set","args":{"key":"machine_start_gcode","value":"G28"}}}})";
    REQUIRE(json::parse(send(server.port(), request).body).contains("error"));
    core.stop();
    request.body = R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"app_state","arguments":{}}})";
    REQUIRE(json::parse(send(server.port(), request).body).at("result").at("isError") == true);
    server.stop();
}

TEST_CASE("the action HTTP endpoint accepts its own token and queues once without a GUI wait", "[SliceActions][McpHttp]")
{
    using nlohmann::json;
    SliceActionCore core("session"); core.publish({4, 1, {}});
    McpProtocol protocol(core.catalog(), core, {});
    McpHttpServer server("separate-action-token", [&](const PostRequest& r) { return protocol.handle_post(r); });
    std::string error; REQUIRE(server.start(0, error));
    Request req;
    req.body = R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"plate_slice","arguments":{"request_id":"one","plate":1,"context":"session:4"}}})";
    REQUIRE(send(server.port(), req).status == 401); // Inspection credential is not sufficient.
    REQUIRE_FALSE(core.take_start());
    req.token = "separate-action-token";
    for (int retry = 0; retry < 2; ++retry) {
        const auto response = send(server.port(), req);
        REQUIRE(response.status == 200);
        const auto result = json::parse(response.body).at("result");
        REQUIRE_FALSE(result.value("isError", false));
        const auto data = json::parse(result.at("content")[0].at("text").get<std::string>());
        REQUIRE(data.at("state") == "queued");
    }
    REQUIRE(core.take_start()); REQUIRE_FALSE(core.take_start());
    core.stop(); server.stop();
}

TEST_CASE("A second startup with a conflicting port preserves the serving token", "[Inspection][McpHttp][Regression]")
{
    namespace fs = boost::filesystem;
    const auto dir = fs::temp_directory_path() / fs::unique_path("orca-inspection-bind-%%%%-%%%%");
    fs::create_directory(dir);
    struct Cleanup { fs::path p; ~Cleanup() { fs::remove_all(p); } } cleanup{dir};
    std::string error;
    const auto token = load_or_create_token(dir, error);
    McpHttpServer first(token, [](const PostRequest&) { return PostReply{200, "{}"}; });
    REQUIRE(first.start(0, error));
    const auto second_token = load_or_create_token(dir, error);
    McpHttpServer second(second_token, [](const PostRequest&) { return PostReply{200, "{}"}; });
    REQUIRE_FALSE(second.start(first.port(), error));
    const auto persisted = load_or_create_token(dir, error);
    REQUIRE(persisted == token);
    REQUIRE(second_token == token);
    Request request;
    request.token = persisted;
    REQUIRE(send(first.port(), request).status == 200);
    second.stop();
    first.stop();
}

TEST_CASE("process HTTP credentials cannot be substituted by either existing endpoint credential", "[ProcessActions][McpHttp]")
{
    using nlohmann::json;
    ProcessActionCore core("session"); ProcessContext context; context.revision=8;
    context.values={{"wall_loops",2}};
    context.definitions={{"wall_loops",{{"type","integer"},{"minimum",0},{"maximum",1000}}}};
    core.publish(context);
    McpProtocol protocol(core.catalog(),core,{});
    McpHttpServer server("process-only-token",[&](const PostRequest& r){return protocol.handle_post(r);});
    std::string error; REQUIRE(server.start(0,error));
    Request req;
    req.body=R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"project_process_apply","arguments":{"request_id":"one","context":"session:8","changes":[{"key":"wall_loops","value":4}]}}})";
    for(const char* token:{"test-token","separate-action-token"}){
        req.token=token; REQUIRE(send(server.port(),req).status==401); REQUIRE_FALSE(core.take_start());
    }
    req.token="process-only-token";
    for(int i=0;i<2;++i){const auto response=send(server.port(),req); REQUIRE(response.status==200);
        REQUIRE_FALSE(json::parse(response.body).at("result").value("isError",false));}
    auto request=core.take_start(); REQUIRE(request); REQUIRE_FALSE(core.take_start());
    core.update(request->id,{"applied","ok",{{"wall_loops",2}},{{"wall_loops",4}},true});
    req.body=R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"project_process_status","arguments":{"job":"one"}}})";
    const auto result=json::parse(send(server.port(),req).body).at("result");
    const auto data=json::parse(result.at("content")[0].at("text").get<std::string>());
    REQUIRE(data.at("state")=="applied"); REQUIRE_FALSE(data.at("preset_saved").get<bool>());
    req.body=R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"plate_slice","arguments":{}}})";
    REQUIRE(json::parse(send(server.port(),req).body).contains("error"));
    core.stop();server.stop();
}

TEST_CASE("plate HTTP requires its own credential and dispatches only the plate catalog", "[PlateActions][McpHttp]")
{
    using nlohmann::json;
    PlateActionCore core("session"); core.publish({7,1,{101,102,103},{}});
    McpProtocol protocol(core.catalog(),core,{});
    McpHttpServer server("plate-only-token",[&](const PostRequest& r){return protocol.handle_post(r);});
    std::string error; REQUIRE(server.start(0,error));
    Request req;
    req.body=R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"plate_select","arguments":{"request_id":"one","context":"session:7","plate":2}}})";
    for(const char* token:{"test-token","separate-action-token","process-only-token","export-only-token"}) {
        req.token=token; REQUIRE(send(server.port(),req).status==401); REQUIRE_FALSE(core.take_start());
    }
    req.token="plate-only-token";
    for(int i=0;i<2;++i) {
        const auto response=send(server.port(),req); REQUIRE(response.status==200);
        REQUIRE_FALSE(json::parse(response.body).at("result").value("isError",false));
    }
    REQUIRE(core.take_start()); REQUIRE_FALSE(core.take_start());core.update("one",{"succeeded","selected",2,true});
    req.body=R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"slice_export","arguments":{}}})";
    REQUIRE(json::parse(send(server.port(),req).body).contains("error"));
    req.body=R"({"jsonrpc":"2.0","id":3,"method":"tools/list"})";
    const auto result=json::parse(send(server.port(),req).body).at("result");
    REQUIRE(result.at("tools").size()==3);
    core.stop();server.stop();
}

TEST_CASE("plate HTTP normalization preserves canonical retries and selection guards", "[PlateActions][McpHttp][Regression]")
{
    using nlohmann::json;
    PlateActionCore core("wire"); core.publish({9,1,{101,102,103},{}});
    McpProtocol protocol(core.catalog(),core,{});
    McpHttpServer server("plate-wire-token",[&](const PostRequest& r){return protocol.handle_post(r);});
    std::string error; REQUIRE(server.start(0,error));
    Request req; req.token="plate-wire-token";
    auto invoke=[&](json value,const char* id="canonical",const char* context="wire:9") {
        req.body=json{{"jsonrpc","2.0"},{"id",1},{"method","tools/call"},
          {"params",{{"name","plate_select"},{"arguments",{{"request_id",id},{"context",context},{"plate",value}}}}}}.dump();
        const auto response=send(server.port(),req);REQUIRE(response.status==200);
        return json::parse(response.body).at("result");
    };
    // Shared argument normalization is deliberately retained; direct core typing remains strict.
    REQUIRE_FALSE(invoke("2").value("isError",false));
    REQUIRE_FALSE(invoke(2).value("isError",false));
    auto start=core.take_start(); REQUIRE(start); REQUIRE(start->plate==2); REQUIRE_FALSE(core.take_start());
    core.update("canonical",{"succeeded","selected",2,true});
    core.publish({10,3,{101,102,103},{}});
    const auto replay=invoke("2");REQUIRE_FALSE(replay.value("isError",false));
    const auto receipt=json::parse(replay.at("content")[0].at("text").get<std::string>());
    REQUIRE(receipt.at("state")=="succeeded"); REQUIRE_FALSE(core.take_start());
    REQUIRE(invoke(3).value("isError",false)); // Changed target under the same request ID.
    REQUIRE(invoke("2","stale").value("isError",false));
    for(const auto& value:{json(0),json(4),json(1.5),json("nonsense"),json(true),json(nullptr)}) {
        REQUIRE(invoke(value,"invalid","wire:10").value("isError",false));
        REQUIRE_FALSE(core.take_start());
    }
    req.token="wrong-token";
    REQUIRE(send(server.port(),req).status==401); REQUIRE_FALSE(core.take_start());
    core.stop();server.stop();
}
