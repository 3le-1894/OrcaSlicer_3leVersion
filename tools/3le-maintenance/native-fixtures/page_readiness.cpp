// Actual production constructor/readiness methods with a synthetic event backend.
// The factory can finish navigation before returning, as a cached page can do.
#include <atomic>
#include <cassert>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#define BOOST_LOG_TRIVIAL(level) std::ostringstream()
static int errors = 0;
inline void wxLogError(const char*) { ++errors; }
struct wxString : std::string {
    using std::string::string;
    wxString() = default;
    wxString(const std::string& value) : std::string(value) {}
    static wxString FromUTF8(const std::string& value) { return value; }
};
struct wxURI {
    std::string value;
    explicit wxURI(const wxString& url) : value(url) {}
    bool operator==(const wxURI& other) const { return value == other.value; }
};
struct wxWebViewEvent {
    wxString url;
    wxString GetURL() const { return url; }
    void Skip() {}
};
constexpr int wxID_ANY = 0, wxDefaultPosition = 0, wxDefaultSize = 0, wxVERTICAL = 0;
constexpr int wxEVT_WEBVIEW_LOADED = 1, wxEVT_WEBVIEW_ERROR = 2;
constexpr int wxEVT_WEBVIEW_NEWWINDOW = 3, wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED = 4;
struct wxWindow {};
struct wxWebView;
struct wxSizerFlags { wxSizerFlags& Expand() { return *this; } wxSizerFlags& Proportion(int) { return *this; } };
struct wxBoxSizer { explicit wxBoxSizer(int) {} void Add(wxWebView*, const wxSizerFlags&) {} };
struct wxPanel : wxWindow {
    wxWebView* child = nullptr;
    std::unique_ptr<wxBoxSizer> sizer;
    wxPanel(wxWindow*, int, int, int) {}
    ~wxPanel();
    void SetSizer(wxBoxSizer* value) { sizer.reset(value); }
};
struct App {
    std::vector<std::function<void()>> posted;
    void CallAfter(std::function<void()> f) { posted.push_back(std::move(f)); }
    void flush() { auto batch = std::move(posted); posted.clear(); for (auto& f : batch) f(); }
};
static App app;
static App* wxTheApp = &app;
namespace GUI {
inline App& wxGetApp() { return app; }
struct WebViewHostDialog {
    static std::string theme_user_script() { return "theme"; }
    static std::string plugin_defaults_user_script() { return "defaults"; }
};
}
static const char PLUGIN_PAGE_BRIDGE_JS[] = "bridge";
struct PagesPluginCapability {
    std::function<void(const std::string&)> sender;
    std::string get_ui() { return "generated"; }
    std::string name() { return "fixture"; }
    void clear_message_sender() { sender = {}; }
    void set_message_sender(std::function<void(const std::string&)> f) { sender = std::move(f); }
};
static bool defer_bootstrap = false, registration_success = true;
struct wxWebView {
    int loads = 0, scripts = 0, explicit_navigations = 0;
    wxString requested;
    std::map<int, std::function<void(wxWebViewEvent&)>> handlers;
    template<class T> void Bind(int kind, void(T::*method)(wxWebViewEvent&), T* owner) {
        handlers[kind] = [owner, method](wxWebViewEvent& e) { (owner->*method)(e); };
    }
    void AddUserScript(const wxString&) { ++scripts; }
    void emit(int kind, const wxString& url) {
        auto it = handlers.find(kind);
        if (it != handlers.end()) { wxWebViewEvent e{url}; it->second(e); }
    }
    void SetPage(const wxString&, const wxString&) { assert(scripts == 3); ++loads; }
};
inline wxPanel::~wxPanel() { delete child; }
struct WebView {
    static wxWebView* CreateWebView(wxPanel* parent, const wxString& initial, std::function<void(bool)> ready) {
        auto* browser = parent->child = new wxWebView;
        // Deliberately finish before the caller can attach handlers: the original lost-event case.
        browser->emit(wxEVT_WEBVIEW_LOADED, initial.empty() ? wxString("about:blank") : initial);
        const bool success = registration_success;
        app.CallAfter([ready, success] { ready(success); });
        return browser;
    }
    static void LoadUrl(wxWebView* browser, const wxString& url) {
        ++browser->explicit_navigations;
        browser->requested = url;
        assert(browser->scripts == 3);
        if (!defer_bootstrap) browser->emit(wxEVT_WEBVIEW_LOADED, url);
    }
};
class PluginPage : public wxPanel {
public:
    PluginPage(wxWindow*, std::shared_ptr<PagesPluginCapability>);
    ~PluginPage() { detach_capability(); }
    wxWebView* m_browser = nullptr;
    std::shared_ptr<PagesPluginCapability> m_cap;
    std::shared_ptr<std::atomic<PluginPage*>> m_lifetime;
    bool m_content_loaded = false, m_bootstrap_ready = false, m_handler_ready = false;
    wxString bootstrap_url() const { return "file:///fixture/PluginWebDialog/blank.html"; }
    wxString web_base_url() const { return "file:///fixture/web/"; }
    void detach_capability();
    void load_plugin_content();
    void on_bootstrap_event(wxWebViewEvent&);
    void on_new_window(wxWebViewEvent&) {}
    void on_script_message(wxWebViewEvent&) {}
    void push_message(const std::string&) {}
};

PluginPage::PluginPage(wxWindow* parent, std::shared_ptr<PagesPluginCapability> capability)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize)
    , m_cap(std::move(capability))
    , m_lifetime(std::make_shared<std::atomic<PluginPage*>>(this))
{
    auto* topsizer = new wxBoxSizer(wxVERTICAL);
    SetSizer(topsizer);

    const std::shared_ptr<std::atomic<PluginPage*>> lifetime = m_lifetime;
    m_browser = WebView::CreateWebView(this, wxString(), [lifetime](bool success) {
        if (PluginPage* page = lifetime->load(std::memory_order_acquire)) {
            if (!success) {
                page->detach_capability();
                wxLogError("Could not register plugin page message handler");
                return;
            }
            page->m_handler_ready = true;
            page->load_plugin_content();
        }
    });
    if (m_browser == nullptr) {
        wxLogError("Could not initialize plugin page web view");
        return;
    }

    topsizer->Add(m_browser, wxSizerFlags().Expand().Proportion(1));
    m_browser->Bind(wxEVT_WEBVIEW_LOADED, &PluginPage::on_bootstrap_event, this);
    m_browser->Bind(wxEVT_WEBVIEW_ERROR, &PluginPage::on_bootstrap_event, this);
    m_browser->Bind(wxEVT_WEBVIEW_NEWWINDOW, &PluginPage::on_new_window, this);
    m_browser->Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &PluginPage::on_script_message, this);
    m_browser->AddUserScript(wxString::FromUTF8(GUI::WebViewHostDialog::theme_user_script()));
    m_browser->AddUserScript(wxString::FromUTF8(GUI::WebViewHostDialog::plugin_defaults_user_script()));
    m_browser->AddUserScript(PLUGIN_PAGE_BRIDGE_JS);

    m_cap->set_message_sender([lifetime](const std::string& message) {
        if (wxTheApp == nullptr)
            return;

        GUI::wxGetApp().CallAfter([lifetime, message] {
            if (PluginPage* page = lifetime->load(std::memory_order_acquire))
                page->push_message(message);
        });
    });

    // A cached bootstrap can finish during CreateWebView, before the bindings
    // above exist. Start its navigation only after handlers and scripts are ready.
    WebView::LoadUrl(m_browser, bootstrap_url());
}

void PluginPage::detach_capability()
{
    if (m_lifetime)
        m_lifetime->store(nullptr, std::memory_order_release);
    if (m_cap)
        m_cap->clear_message_sender();
    m_cap.reset();
}

void PluginPage::on_bootstrap_event(wxWebViewEvent& event)
{
    // Ignore the factory's initial empty/about:blank document and its cancellation
    // events; only our explicit bootstrap navigation can release this gate.
    if (!(wxURI(event.GetURL()) == wxURI(bootstrap_url()))) {
        event.Skip();
        return;
    }
    m_bootstrap_ready = true;
    load_plugin_content();
    event.Skip();
}

void PluginPage::load_plugin_content()
{
    if (m_content_loaded || !m_bootstrap_ready || !m_handler_ready || m_browser == nullptr || m_cap == nullptr)
        return;

    m_content_loaded = true;
    try {
        m_browser->SetPage(wxString::FromUTF8(m_cap->get_ui()), web_base_url());
    } catch (const std::exception& error) {
        BOOST_LOG_TRIVIAL(error) << "Failed to load plugin page '" << m_cap->name() << "': " << error.what();
        detach_capability();
    } catch (...) {
        BOOST_LOG_TRIVIAL(error) << "Failed to load plugin page '" << m_cap->name() << "'";
        detach_capability();
    }
}

int main() {
    auto cap = [] { return std::make_shared<PagesPluginCapability>(); };
    // Cached bootstrap completion before factory return cannot be lost.
    { PluginPage p(nullptr, cap()); app.flush(); assert(p.m_browser->loads == 1); }
    // Registration first: unrelated initial/foreign documents must not release the gate.
    defer_bootstrap = true;
    { PluginPage p(nullptr, cap()); app.flush(); assert(p.m_browser->loads == 0);
      p.m_browser->emit(wxEVT_WEBVIEW_LOADED, "about:blank");
      p.m_browser->emit(wxEVT_WEBVIEW_ERROR, "about:blank");
      p.m_browser->emit(wxEVT_WEBVIEW_LOADED, "file:///other.html");
      assert(p.m_browser->loads == 0);
      p.m_browser->emit(wxEVT_WEBVIEW_LOADED, p.bootstrap_url());
      p.m_browser->emit(wxEVT_WEBVIEW_LOADED, p.bootstrap_url());
      assert(p.m_browser->loads == 1); }
    // Bootstrap first; repeated signals still load only once.
    { PluginPage p(nullptr, cap()); p.m_browser->emit(wxEVT_WEBVIEW_LOADED, p.bootstrap_url());
      assert(p.m_browser->loads == 0); app.flush(); assert(p.m_browser->loads == 1); }
    // A failed bootstrap still permits SetPage after successful registration.
    { PluginPage p(nullptr, cap()); p.m_browser->emit(wxEVT_WEBVIEW_ERROR, p.bootstrap_url());
      app.flush(); assert(p.m_browser->loads == 1); }
    registration_success = false;
    { PluginPage p(nullptr, cap()); p.m_browser->emit(wxEVT_WEBVIEW_LOADED, p.bootstrap_url());
      app.flush(); assert(!p.m_cap); assert(p.m_browser->loads == 0); }
    registration_success = true;
    { PluginPage p(nullptr, cap()); p.detach_capability(); app.flush();
      p.m_browser->emit(wxEVT_WEBVIEW_LOADED, p.bootstrap_url()); assert(p.m_browser->loads == 0); }
    { auto p = std::make_unique<PluginPage>(nullptr, cap()); p.reset(); app.flush(); }
    { auto old = std::make_unique<PluginPage>(nullptr, cap()); old.reset();
      PluginPage fresh(nullptr, cap()); app.flush(); assert(fresh.m_browser->loads == 0);
      fresh.m_browser->emit(wxEVT_WEBVIEW_LOADED, fresh.bootstrap_url()); assert(fresh.m_browser->loads == 1); }
    assert(errors == 1);
    std::cout << "PASS actual page constructor/readiness methods: early, late, stale, failure and lifetime cases\n";
}
