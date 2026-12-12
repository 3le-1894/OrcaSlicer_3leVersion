#include "ExportFiles.hpp"
#include "McpToken.hpp"
#include <openssl/evp.h>
#include <miniz.h>
#include <nlohmann/json.hpp>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>
#include <sstream>
#include <cmath>
#include <array>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>
#include <set>
#ifdef __linux__
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Slic3r { namespace GUI { namespace Mcp {
namespace {
constexpr uint64_t max_bytes = uint64_t(1) << 30;
[[noreturn]] void fail(const char* code) { throw std::runtime_error(code); }
class Hash {
    EVP_MD_CTX* m_ctx = EVP_MD_CTX_new();
    uint64_t m_bytes = 0;
public:
    Hash() { if (!m_ctx || EVP_DigestInit_ex(m_ctx, EVP_sha256(), nullptr) != 1) { EVP_MD_CTX_free(m_ctx); m_ctx=nullptr; fail("digest_unavailable"); } }
    ~Hash() { EVP_MD_CTX_free(m_ctx); }
    void add(const void* p, size_t n) {
        if (n > max_bytes - m_bytes || EVP_DigestUpdate(m_ctx,p,n) != 1) fail("artifact_limit_or_digest_error");
        m_bytes += n;
    }
    ExportDigest finish() {
        std::array<unsigned char,EVP_MAX_MD_SIZE> out{}; unsigned n = 0;
        if (EVP_DigestFinal_ex(m_ctx,out.data(),&n) != 1 || n != 32) fail("digest_error");
        std::string hex; for (unsigned i=0;i<n;++i) { hex += "0123456789abcdef"[out[i]>>4]; hex += "0123456789abcdef"[out[i]&15]; }
        return {m_bytes,hex};
    }
};
#ifdef __linux__
struct Fd {
    int n = -1;
    explicit Fd(int v=-1):n(v) {}
    ~Fd() { if(n>=0) ::close(n); }
    Fd(const Fd&)=delete; Fd& operator=(const Fd&)=delete;
};
std::string stamp(const struct stat& s) {
    return std::to_string(s.st_dev)+":"+std::to_string(s.st_ino)+":"+std::to_string(s.st_size)+":"+
        std::to_string(s.st_mtim.tv_sec)+":"+std::to_string(s.st_mtim.tv_nsec)+":"+
        std::to_string(s.st_ctim.tv_sec)+":"+std::to_string(s.st_ctim.tv_nsec);
}
void regular(int fd, struct stat& s) {
    if(fd<0 || ::fstat(fd,&s) || !S_ISREG(s.st_mode) || s.st_uid!=::geteuid() || s.st_size<=0 || uint64_t(s.st_size)>max_bytes)
        fail("artifact_not_owned_regular_or_bounded");
}
ExportDigest digest_fd(int fd) {
    struct stat before{}, after{}; regular(fd,before);
    if(::lseek(fd,0,SEEK_SET)<0) fail("artifact_seek_failed");
    Hash hash; std::array<char,65536> buf{};
    for (;;) {
        const auto n=::read(fd,buf.data(),buf.size());
        if(n<0 && errno==EINTR) continue;
        if(n<0) fail("artifact_read_failed");
        if(n==0) break;
        hash.add(buf.data(),size_t(n));
    }
    regular(fd,after); if(stamp(before)!=stamp(after)) fail("artifact_changed_during_read");
    auto result=hash.finish(); if(result.bytes!=uint64_t(before.st_size)) fail("artifact_size_changed");
    return result;
}
int open_root(const std::string& path) {
    if(path.size()<2 || path[0]!='/' || path.back()=='/' || path.find('\0')!=std::string::npos) fail("export_root_invalid");
    int fd=::open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(fd<0) fail("export_root_unavailable");
    size_t pos=1;
    try {
        while(pos<path.size()) {
            const auto end=path.find('/',pos); const auto part=path.substr(pos,end==std::string::npos?end:end-pos);
            if(part.empty() || part=="." || part=="..") fail("export_root_invalid");
            int next=::openat(fd,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
            if(next<0) fail("export_root_symlink_or_unavailable");
            ::close(fd); fd=next; struct stat s{};
            if(::fstat(fd,&s) || (s.st_uid!=0 && s.st_uid!=::geteuid()) || ((s.st_mode&0022) && !(s.st_uid==0 && (s.st_mode&S_ISVTX))))
                fail("export_root_ancestor_not_trusted");
            if(end==std::string::npos) break;
            pos=end+1;
        }
        struct stat s{};
        if(::fstat(fd,&s) || s.st_uid!=::geteuid() || (s.st_mode&0077)) fail("export_root_requires_owner_only_permissions");
        return fd;
    } catch(...) { ::close(fd); throw; }
}
bool same_directory(int a,int b) {
    struct stat x{},y{}; return !::fstat(a,&x) && !::fstat(b,&y) && x.st_dev==y.st_dev && x.st_ino==y.st_ino;
}
#endif
}
bool ExportFiles::supported() {
#ifdef __linux__
    return true;
#else
    return false;
#endif
}
ExportDigest export_digest(const std::string& path) {
#ifdef __linux__
    Fd fd(::open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK)); return digest_fd(fd.n);
#else
    fail("export_platform_unqualified");
#endif
}
std::string export_file_stamp(const std::string& path) {
#ifdef __linux__
    Fd fd(::open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK)); struct stat s{};regular(fd.n,s);return stamp(s);
#else
    fail("export_platform_unqualified");
#endif
}
std::string export_filename(const std::string& name,const std::string& format) {
    if(format!="gcode" && format!="gcode_3mf") fail("export_format_unsupported");
    // A conservative portable ASCII filename. Customer/project Unicode remains in the native file.
    if(name.empty() || name.size()>100 || !std::isalnum(static_cast<unsigned char>(name.front()))) fail("export_filename_invalid");
    for(unsigned char c:name) if(c>=128 || !(std::isalnum(c) || c=='-' || c=='_' || c=='.')) fail("export_filename_invalid");
    std::string base=name, lower=name;
    std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char c){return char(std::tolower(c));});
    if(lower.find("..")!=std::string::npos || lower.back()=='.') fail("export_filename_invalid");
    for (;;) {
        size_t n=0;
        for(const std::string ext:{".gcode.3mf",".gcode",".3mf"})
            if(lower.size()>=ext.size() && lower.compare(lower.size()-ext.size(),ext.size(),ext)==0) { n=ext.size();break; }
        if(!n) break;
        base.resize(base.size()-n);lower.resize(lower.size()-n);
    }
    const auto device=lower.substr(0,lower.find('.'));
    if(base.empty() || base.back()=='.' || device=="con" || device=="prn" || device=="aux" || device=="nul" ||
       (device.size()==4 && (device.substr(0,3)=="com" || device.substr(0,3)=="lpt") && device[3]>='0' && device[3]<='9')) fail("export_filename_invalid");
    return base+(format=="gcode"?".gcode":".gcode.3mf");
}
namespace {
std::string archive_text(mz_zip_archive& zip,mz_uint index,uint64_t size) {
    if(size>(2u<<20)) fail("archive_metadata_limit");
    std::string text(size,'\0');
    if(!mz_zip_reader_extract_to_mem(&zip,index,text.data(),text.size(),0)) fail("archive_metadata_read_failed");
    return text;
}
void verify_slice_metadata(const std::string& text,int plate) {
    boost::property_tree::ptree tree;std::istringstream stream(text);
    boost::property_tree::read_xml(stream,tree);
    size_t plates=0,filaments=0;
    for(const auto& node:tree.get_child("config")) if(node.first=="plate") {
        ++plates;bool matched=false;
        for(const auto& item:node.second) {
            if(item.first=="metadata" && item.second.get<std::string>("<xmlattr>.key","")=="index")
                matched=item.second.get<int>("<xmlattr>.value")==plate;
            if(item.first=="filament") {
                const auto diameter=item.second.get<double>("<xmlattr>.nozzle_diameter");
                if(item.second.get<int>("<xmlattr>.id")<=0 || !std::isfinite(diameter) || diameter<=0) fail("archive_filament_metadata_invalid");
                ++filaments;
            }
        }
        if(!matched) fail("archive_metadata_wrong_plate");
    }
    if(plates!=1 || !filaments) fail("archive_slice_metadata_incomplete");
}
}
void verify_export_archive(const std::string& path,int plate,const ExportDigest& source) {
    mz_zip_archive zip{};
    if(!mz_zip_reader_init_file(&zip,path.c_str(),0)) fail("archive_open_failed");
    struct End { mz_zip_archive* z; ~End(){mz_zip_reader_end(z);} } end{&zip};
    const std::string expected="Metadata/plate_"+std::to_string(plate)+".gcode";
    size_t gcode=0;bool metadata=false,config=false; uint64_t total=0; std::set<std::string> names;
    const auto count=mz_zip_reader_get_num_files(&zip);
    if(count==0 || count>4096) fail("archive_entry_limit");
    for(mz_uint i=0;i<count;++i) {
        mz_zip_archive_file_stat s{};if(!mz_zip_reader_file_stat(&zip,i,&s)) fail("archive_stat_failed");
        const std::string name=s.m_filename;
        if(name.empty() || name[0]=='/' || name.find("..")!=std::string::npos || name.find('\\')!=std::string::npos || !names.insert(name).second)
            fail("archive_member_invalid");
        if(s.m_uncomp_size>max_bytes-total) fail("archive_uncompressed_limit");total+=s.m_uncomp_size;
        if(!mz_zip_validate_file(&zip,i,0)) fail("archive_integrity_failed");
        if(name=="Metadata/slice_info.config") {verify_slice_metadata(archive_text(zip,i,s.m_uncomp_size),plate);metadata=true;}
        if(name=="Metadata/project_settings.config") {
            const auto settings=nlohmann::json::parse(archive_text(zip,i,s.m_uncomp_size));
            if(!settings.is_object()) fail("archive_project_config_invalid");
            for(const char* key:{"print_host","print_host_webui","printhost_apikey","printhost_cafile","printhost_user","printhost_password","printhost_port"})
                if(settings.contains(key)) fail("archive_private_host_config");
            config=true;
        }
        for(const char* prefix:{"Metadata/machine_settings_","Metadata/process_settings_","Metadata/filament_settings_"})
            if(name.find(prefix)==0) fail("archive_embedded_editable_preset_unsupported");
        if(name.size()>=6 && name.compare(name.size()-6,6,".gcode")==0) {
            if(name!=expected) fail("archive_wrong_plate");
            ++gcode;Hash hash;
            auto callback=[](void* p,mz_uint64,const void* buf,size_t n)->size_t { try {static_cast<Hash*>(p)->add(buf,n);return n;}catch(...){return 0;} };
            if(!mz_zip_reader_extract_to_callback(&zip,i,callback,&hash,0)) fail("archive_gcode_read_failed");
            auto actual=hash.finish();if(actual.bytes!=source.bytes || actual.sha256!=source.sha256) fail("archive_gcode_identity_mismatch");
        }
    }
    if(gcode!=1 || !metadata || !config) fail("archive_missing_selected_gcode_or_metadata");
}
struct ExportFiles::Handles {
#ifdef __linux__
    Fd root,stage;
#endif
};
ExportFiles::ExportFiles(const std::string& root):m_handles(std::make_unique<Handles>()),m_root(root) {
#ifdef __linux__
    m_handles->root.n=open_root(root);
    m_stage_name=".orca-export-"+random_token();
    if(::mkdirat(m_handles->root.n,m_stage_name.c_str(),0700)) fail("export_stage_creation_failed");
    m_handles->stage.n=::openat(m_handles->root.n,m_stage_name.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(m_handles->stage.n<0) {::unlinkat(m_handles->root.n,m_stage_name.c_str(),AT_REMOVEDIR);fail("export_stage_open_failed");}
    m_stage_path="/proc/self/fd/"+std::to_string(m_handles->stage.n)+"/artifact.gcode.3mf";
    // The fixed staging name works for both writers; raw G-code does not infer its format from it.
#else
    fail("export_platform_unqualified");
#endif
}
ExportFiles::~ExportFiles() {
#ifdef __linux__
    if(m_handles->stage.n>=0) {
        ::unlinkat(m_handles->stage.n,"native-config.json",0);
        ::unlinkat(m_handles->stage.n,"artifact.gcode.3mf.tmp",0);
        ::unlinkat(m_handles->stage.n,"artifact.gcode.3mf",0);
    }
    if(m_handles->root.n>=0 && !m_stage_name.empty()) ::unlinkat(m_handles->root.n,m_stage_name.c_str(),AT_REMOVEDIR);
#endif
}
std::string ExportFiles::publish(const std::string& name,const ExportDigest& expected) {
#ifdef __linux__
    if(export_filename(name,name.size()>=10 && name.compare(name.size()-10,10,".gcode.3mf")==0?"gcode_3mf":"gcode")!=name)
        fail("export_filename_not_normalized");
    Fd root_check(open_root(m_root));if(!same_directory(root_check.n,m_handles->root.n)) fail("export_root_replaced");
    Fd file(::openat(m_handles->stage.n,"artifact.gcode.3mf",O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));
    const auto actual=digest_fd(file.n);struct stat s{};regular(file.n,s);
    if(s.st_nlink!=1 || actual.bytes!=expected.bytes || actual.sha256!=expected.sha256) fail("export_stage_changed");
    if(::fchmod(file.n,0600) || ::fsync(file.n)) fail("export_stage_sync_failed");
    const std::string pinned="/proc/self/fd/"+std::to_string(file.n);
    if(::linkat(AT_FDCWD,pinned.c_str(),m_handles->root.n,name.c_str(),AT_SYMLINK_FOLLOW)) fail("export_destination_exists_or_publish_failed");
    // From here onward failure may follow publication; remove only our own inode through the pinned directory.
    try {
        Fd check(open_root(m_root));if(!same_directory(check.n,m_handles->root.n)) fail("export_root_replaced");
        struct stat published{};
        if(::fstatat(m_handles->root.n,name.c_str(),&published,AT_SYMLINK_NOFOLLOW) || published.st_dev!=s.st_dev || published.st_ino!=s.st_ino)
            fail("export_publication_changed");
        if(::fsync(m_handles->root.n)) fail("export_directory_sync_failed");
    }catch(...) {
        struct stat published{};
        if(!::fstatat(m_handles->root.n,name.c_str(),&published,AT_SYMLINK_NOFOLLOW) && published.st_dev==s.st_dev && published.st_ino==s.st_ino)
            ::unlinkat(m_handles->root.n,name.c_str(),0);
        throw;
    }
    return m_root+"/"+name;
#else
    fail("export_platform_unqualified");
#endif
}
}}}
