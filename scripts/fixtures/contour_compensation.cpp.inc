#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>

struct wxString {
    std::string value;
    wxString(const char* s) : value(s) {}
    wxString(std::string s = {}) : value(std::move(s)) {}
    bool ToDouble(double* result) const {
        char* end = nullptr;
        *result = std::strtod(value.c_str(), &end);
        return end != value.c_str() && *end == '\0';
    }
    static wxString Format(const char* format, double value) {
        char text[512]; std::snprintf(text, sizeof(text), format, value); return text;
    }
    static wxString Format(const char* format, const wxString& a, const wxString& b) {
        std::string text(format);
        for (const auto* value : {&a, &b}) text.replace(text.find("%s"), 2, value->value);
        return text;
    }
};
#define _L(x) x
struct Field { wxString value; wxString GetValue() const { return value; } };
struct Result { wxString value; void SetLabel(wxString s) { value = std::move(s); } void Wrap(int) {} };
struct ConfigOptionFloat { double value; explicit ConfigOptionFloat(double v) : value(v) {} };
struct DynamicPrintConfig {
    double offset = .25, unrelated = 42;
    void set_key_value(const char*, ConfigOptionFloat* option) { offset = option->value; delete option; }
};
struct Preset {
    enum { TYPE_PRINT };
    DynamicPrintConfig config;
};
struct Bundle {
    struct Prints { Preset preset; Preset& get_edited_preset() { return preset; } } prints;
    DynamicPrintConfig full_config() { return prints.preset.config; }
};
struct Tab {
    Bundle* bundle; int loads = 0;
    void load_config(DynamicPrintConfig config) { bundle->prints.preset.config = config; ++loads; }
};
struct Plater { int changes = 0; double applied = 0; void on_config_change(DynamicPrintConfig c) { ++changes; applied = c.offset; } };
struct App {
    Bundle* preset_bundle = nullptr; Tab* tab = nullptr; Plater* active = nullptr;
    Tab* get_tab(int) { return tab; } Plater* plater() { return active; }
} app;
App& wxGetApp() { return app; }
struct Fixture {
    Bundle bundle; Tab tab{&bundle}; Plater plater;
    Field first, second, third, baseline;
    Field *m_diameter_1 = &first, *m_diameter_2 = &second, *m_diameter_3 = &third, *m_test_compensation = &baseline;
    Result result; Result* m_result = &result;
    Fixture(const char* a, const char* b, const char* c, const char* offset) {
        first.value = a; second.value = b; third.value = c; baseline.value = offset;
        app = {&bundle, &tab, &plater};
    }
    int FromDIP(int n) { return n; } void Layout() {} void FitInside() {}
    void calculate() {
// ACTUAL_CALCULATE_BODY
    }
};
int assertions = 0, failures = 0;
void check(bool value, const char* label) { ++assertions; if (!value) { ++failures; std::cerr << "FAIL " << label << '\n'; } }
int main() {
    struct Case { const char *a, *b, *c, *baseline, *display; double expected; };
    const Case cases[] = {
        {"49.99", "49.99", "49.99", "0", "0.01", .01},
        {"50.01", "50.01", "50.01", "0", "-0.01", -.01},
        {"50", "50", "50", "1.005", "1.01", 1.01},
        {"50", "50", "50", "-1.005", "-1.01", -1.01},
        {"50", "50", "50", "1.0049999999", "1.00", 1.},
        {"50", "50", "50", "1.0050000001", "1.01", 1.01},
        {"50", "50", "50", "-1.0049999999", "-1.00", -1.},
        {"50", "50", "50", "-1.0050000001", "-1.01", -1.01},
        {"49.9900000001", "49.9900000001", "49.9900000001", "0", "0.00", 0.},
        {"49.9899999999", "49.9899999999", "49.9899999999", "0", "0.01", .01},
        {"50.0099999999", "50.0099999999", "50.0099999999", "0", "0.00", 0.},
        {"50.0100000001", "50.0100000001", "50.0100000001", "0", "-0.01", -.01},
        {"50", "50", "50", "-0.0001", "0.00", 0.},
        {"50", "50", "50", "0.125", "0.13", .13},
        {"50", "50", "50", "-0.125", "-0.13", -.13},
        {"50", "50", "50", "0.1249", "0.12", .12},
        {"50", "50", "50", "-0.1249", "-0.12", -.12},
        {"49.973", "49.973", "49.973", "0.0330", "0.05", .05},
        {"49.95", "49.98", "49.99", "0", "0.01", .01},
        {"50.129", "50.129", "50.129", "0", "-0.06", -.06},
        {"50", "50", "50", "0", "0.00", 0.},
    };
    for (const auto& c : cases) {
        Fixture f(c.a, c.b, c.c, c.baseline); f.calculate();
        check(f.tab.loads == 1 && f.plater.changes == 1, "one current-process update");
        check(std::abs(f.bundle.prints.preset.config.offset - c.expected) < 1e-12, "actual applied compensation rounded");
        check(std::abs(f.plater.applied - c.expected) < 1e-12, "rounded value reaches config notification");
        check(f.result.value.value.find(std::string("Applied X-Y contour compensation: ") + c.display + " mm") != std::string::npos, "final label uses two decimals");
        check(f.baseline.value.value == c.baseline, "measurement baseline unchanged");
        check(f.bundle.prints.preset.config.unrelated == 42, "unrelated settings preserved");
        const double first_applied = f.bundle.prints.preset.config.offset;
        f.calculate(); check(std::abs(f.bundle.prints.preset.config.offset - first_applied) < 1e-12, "repeat does not compound correction");
    }
    for (const char* bad : {"", "bad", "0", "-1", "nan", "inf"}) {
        Fixture f("50", bad, "50", "0"); f.calculate();
        check(f.tab.loads == 0 && f.plater.changes == 0, "invalid measurement cannot apply");
        check(f.bundle.prints.preset.config.offset == .25, "invalid measurement leaves config intact");
    }
    Fixture average("49.973", "49.973", "49.973", "0.0330"); average.calculate();
    check(average.result.value.value.find("Average diameter: 49.9730 mm") != std::string::npos, "average keeps input precision");
    Fixture missing("50", "50", "50", "0.125"); app.tab = nullptr; missing.calculate();
    check(missing.plater.changes == 0 && missing.bundle.prints.preset.config.offset == .25, "missing process cannot apply");
    std::cout << (sizeof(cases) / sizeof(cases[0]) + 8) << " cases, " << assertions << " assertions, " << failures << " failures\n";
    return failures ? 1 : 0;
}
