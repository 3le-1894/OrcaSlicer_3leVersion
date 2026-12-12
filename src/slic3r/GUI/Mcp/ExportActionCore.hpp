#pragma once
#include "McpProtocol.hpp"
#include "ExportFiles.hpp"
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
namespace Slic3r { namespace GUI { namespace Mcp {
struct ExportContext {
    uint64_t revision = 0, run = 0;
    int plate = 0;
    std::string format, refusal;
};
struct ExportResult {
    std::string state = "queued", code, path;
    ExportDigest digest;
};
// Eligibility is separate from immutable slice receipts. Context changes never rewrite history.
class ExportArtifact {
public:
    void clear() { m_context={};m_fingerprint.clear();m_source.clear();m_stamp.clear();m_digest={}; }
    void capture(ExportContext context,std::string fingerprint,std::string source);
    bool current(const ExportContext&,const std::string& fingerprint,const std::string& source) const;
    const ExportContext& context() const { return m_context; }
    const ExportDigest& digest() const { return m_digest; }
private:
    ExportContext m_context;
    std::string m_fingerprint,m_source,m_stamp;
    ExportDigest m_digest;
};
class ExportActionCore final: public ToolCaller {
public:
    using Clock=std::chrono::steady_clock;
    explicit ExportActionCore(std::string session);
    static std::optional<uint16_t> requested_port(const char* value);
    const CommandCatalog& catalog() const { return m_catalog; }
    ToolResult call(const NativeCommand&,const nlohmann::json&,const nlohmann::json& = {}) override;
    void publish(ExportContext,Clock::time_point now=Clock::now());
    void invalidate(Clock::time_point now=Clock::now());
    void stop();
    struct Start { std::string id; ExportContext context; std::string filename; };
    std::optional<Start> take_start(Clock::time_point now=Clock::now());
    void update(const std::string&,ExportResult);
private:
    struct Job { Start request; nlohmann::json arguments; ExportResult result; Clock::time_point queued; };
    std::string token(const ExportContext&) const;
    nlohmann::json envelope(const Job&) const;
    void expire(Clock::time_point);
    CommandCatalog m_catalog;
    const std::string m_session;
    std::mutex m_mutex;
    ExportContext m_context;
    Clock::time_point m_captured;
    std::map<std::string,Job> m_jobs;
    bool m_valid=false,m_stopped=false;
};
}}}
