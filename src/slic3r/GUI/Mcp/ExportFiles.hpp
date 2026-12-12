#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace Slic3r { namespace GUI { namespace Mcp {
struct ExportDigest { uint64_t bytes = 0; std::string sha256; };
ExportDigest export_digest(const std::string& path);
std::string export_file_stamp(const std::string& path);
std::string export_filename(const std::string& name, const std::string& format);
// Validate every ZIP member/CRC and the selected plate's exact G-code digest. No extraction.
void verify_export_archive(const std::string& path, int plate, const ExportDigest& source);

// Linux first: descriptor-relative traversal, private staging, and linkat no-replace commit.
// Other platforms fail closed until their handle/reparse/no-replace behavior is qualified.
class ExportFiles final {
public:
    static bool supported();
    explicit ExportFiles(const std::string& root);
    ~ExportFiles();
    ExportFiles(const ExportFiles&) = delete;
    ExportFiles& operator=(const ExportFiles&) = delete;
    const std::string& stage() const { return m_stage_path; }
    std::string publish(const std::string& name, const ExportDigest& digest);
private:
    struct Handles;
    std::unique_ptr<Handles> m_handles;
    std::string m_root, m_stage_name, m_stage_path;
};
}}}
