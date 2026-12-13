#include <wx/dcgraph.h>
#include "GUI.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "CalibrationPanel.hpp"
#include "I18N.hpp"
#include "SelectMachine.hpp"
#include "SelectMachinePop.hpp"
#include "Plater.hpp"
#include "Tab.hpp"
#include "Widgets/Label.hpp"
#include <wx/scrolwin.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/button.h>
#include <wx/hyperlink.h>
#include <wx/statbmp.h>
#include <wx/checkbox.h>
#include <wx/clipbrd.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include "libslic3r/XYShrinkageCalibration.hpp"

#include "DeviceCore/DevManager.h"

namespace Slic3r { namespace GUI {

#define REFRESH_INTERVAL       1000

#define INITIAL_NUMBER_OF_MACHINES 0
#define LIST_REFRESH_INTERVAL 200
#define MACHINE_LIST_REFRESH_INTERVAL 2000
wxDEFINE_EVENT(EVT_FINISHED_UPDATE_MLIST, wxCommandEvent);
wxDEFINE_EVENT(EVT_UPDATE_USER_MLIST, wxCommandEvent);

// Local dimensional calibration does not require a connected printer or a
// device wizard. Keep it outside the device-dependent wizard array.
class ContourCompensationPanel : public wxScrolledWindow
{
public:
    explicit ContourCompensationPanel(wxWindow* parent) : wxScrolledWindow(parent, wxID_ANY)
    {
        SetScrollRate(0, FromDIP(10));
        auto* content = new wxBoxSizer(wxVERTICAL);
        auto* title = new wxStaticText(this, wxID_ANY, _L("Contour Compensation Calibration"));
        title->SetFont(Label::Head_14);
        content->Add(title, 0, wxBOTTOM, FromDIP(20));
        m_instructions = new wxStaticText(this, wxID_ANY,
            _L("1. Generate the 50 mm diameter, 3 mm tall cylinder. The Ellis Extrusion Multiplier shell and infill settings apply only to this object. Your process settings, filament flow and cooling remain unchanged.\n\n"
               "2. Slice and print it, then let it cool completely. Take three diameter measurements at different angles above the first-layer edge, avoiding the seam.\n\n"
               "3. Enter all three measurements and the X-Y contour compensation used for that print. Calculate and apply the value to your current process settings, then print again to verify. Save your process preset when satisfied."));
        m_instructions->Wrap(FromDIP(720));
        content->Add(m_instructions, 0, wxBOTTOM, FromDIP(20));

        auto* generate = new wxButton(this, wxID_ANY, _L("Generate test cylinder"));
        content->Add(generate, 0, wxBOTTOM, FromDIP(24));
        auto* grid = new wxFlexGridSizer(2, FromDIP(12), FromDIP(16));
        grid->AddGrowableCol(1);
        auto add_field = [&](const wxString& label, const wxString& value) {
            grid->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
            auto* field = new wxTextCtrl(this, wxID_ANY, value);
            grid->Add(field, 1, wxEXPAND);
            return field;
        };
        m_test_compensation = add_field(_L("Compensation used for test (mm)"), "0.0000");
        m_diameter_1 = add_field(_L("Diameter measurement 1 (mm)"), wxEmptyString);
        m_diameter_2 = add_field(_L("Diameter measurement 2 (mm)"), wxEmptyString);
        m_diameter_3 = add_field(_L("Diameter measurement 3 (mm)"), wxEmptyString);
        content->Add(grid, 0, wxEXPAND | wxBOTTOM, FromDIP(16));
        auto* calculate = new wxButton(this, wxID_ANY, _L("Calculate and apply compensation"));
        content->Add(calculate, 0, wxBOTTOM, FromDIP(16));
        m_result = new wxStaticText(this, wxID_ANY, _L("Enter your measurements to calculate the adjustment."));
        content->Add(m_result, 0, wxBOTTOM, FromDIP(16));
        auto* explanation = new wxStaticText(this, wxID_ANY,
            _L("New compensation = test compensation + (50 - average measured diameter) / 2.\n"
               "The average uses all three measurements. Positive values enlarge the contour; negative values shrink it. A large difference between measurements needs investigation because this setting applies the same correction in every direction."));
        explanation->Wrap(FromDIP(720));
        content->Add(explanation, 0);
        auto* layout = new wxBoxSizer(wxHORIZONTAL);
        layout->AddStretchSpacer();
        layout->Add(content, 0, wxALL, FromDIP(28));
        layout->AddStretchSpacer();
        SetSizerAndFit(layout);
        rescale();
        wxGetApp().UpdateDarkUI(this);

        if (wxGetApp().preset_bundle) {
            const auto* offset = wxGetApp().preset_bundle->prints.get_edited_preset().config.option<ConfigOptionFloat>("xy_contour_compensation");
            if (offset)
                m_test_compensation->ChangeValue(wxString::Format("%.4f", offset->value));
        }
        generate->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            CallAfter([this]() {
                if (auto* plater = wxGetApp().plater()) {
                    plater->calib_contour_compensation();
                    const auto* offset = wxGetApp().preset_bundle->prints.get_edited_preset().config.option<ConfigOptionFloat>("xy_contour_compensation");
                    if (offset)
                        m_test_compensation->ChangeValue(wxString::Format("%.4f", offset->value));
                    m_diameter_1->Clear();
                    m_diameter_2->Clear();
                    m_diameter_3->Clear();
                }
            });
        });
        calculate->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            double d1 = 0.0, d2 = 0.0, d3 = 0.0, offset = 0.0;
            if (!m_diameter_1->GetValue().ToDouble(&d1) || !m_diameter_2->GetValue().ToDouble(&d2) ||
                !m_diameter_3->GetValue().ToDouble(&d3) ||
                !m_test_compensation->GetValue().ToDouble(&offset) ||
                !std::isfinite(d1) || !std::isfinite(d2) || !std::isfinite(d3) || !std::isfinite(offset) ||
                d1 <= 0.0 || d2 <= 0.0 || d3 <= 0.0) {
                m_result->SetLabel(_L("Enter three positive, finite diameter measurements and a valid test compensation."));
            } else {
                const double average = d1 / 3.0 + d2 / 3.0 + d3 / 3.0;
                // Retain the compensation used for this print as the baseline:
                // applying the same measurements again must not compound it.
                const double correction = offset + (50.0 - average) * 0.5;
                // Decimal ties can land just below their boundary after converting
                // inputs and subtracting nearly equal diameters. Correct only noise
                // at the arithmetic's floating-point scale before rounding once.
                const double tolerance = 8. * std::numeric_limits<double>::epsilon() *
                    std::max({50., std::abs(offset), std::abs(average)});
                const double rounded = std::round((correction + std::copysign(tolerance, correction)) * 100.) / 100.;
                const double suggested = rounded == 0. ? 0. : rounded; // Avoid displaying negative zero.
                auto* print_tab = wxGetApp().get_tab(Preset::TYPE_PRINT);
                auto* plater = wxGetApp().plater();
                if (std::isfinite(suggested) && print_tab && plater && wxGetApp().preset_bundle) {
                    DynamicPrintConfig updated = wxGetApp().preset_bundle->prints.get_edited_preset().config;
                    updated.set_key_value("xy_contour_compensation", new ConfigOptionFloat(suggested));
                    print_tab->load_config(updated);
                    plater->on_config_change(wxGetApp().preset_bundle->full_config());
                    m_result->SetLabel(wxString::Format(_L("Average diameter: %s mm\nApplied X-Y contour compensation: %s mm\nSave your process preset to keep this value."),
                        wxString::Format("%.4f", average), wxString::Format("%.2f", suggested)));
                } else {
                    m_result->SetLabel(_L("Unable to apply compensation. Check the measurements and active process preset."));
                }
            }
            m_result->Wrap(FromDIP(720));
            Layout();
            FitInside();
        });
        auto clear_result = [this](wxCommandEvent& event) {
            m_result->SetLabel(_L("Enter your measurements to calculate the adjustment."));
            Layout();
            FitInside();
            event.Skip();
        };
        m_diameter_1->Bind(wxEVT_TEXT, clear_result);
        m_diameter_2->Bind(wxEVT_TEXT, clear_result);
        m_diameter_3->Bind(wxEVT_TEXT, clear_result);
        m_test_compensation->Bind(wxEVT_TEXT, clear_result);
        Bind(wxEVT_SHOW, [this](wxShowEvent& event) {
            if (event.IsShown() && m_diameter_1->IsEmpty() && m_diameter_2->IsEmpty() && m_diameter_3->IsEmpty() && wxGetApp().preset_bundle) {
                const auto* offset = wxGetApp().preset_bundle->prints.get_edited_preset().config.option<ConfigOptionFloat>("xy_contour_compensation");
                if (offset)
                    m_test_compensation->ChangeValue(wxString::Format("%.4f", offset->value));
            }
            event.Skip();
        });
    }

    void rescale()
    {
        m_instructions->Wrap(FromDIP(720));
        Layout();
        FitInside();
    }

private:
    wxStaticText* m_instructions{ nullptr };
    wxStaticText* m_result{ nullptr };
    wxTextCtrl* m_test_compensation{ nullptr };
    wxTextCtrl* m_diameter_1{ nullptr };
    wxTextCtrl* m_diameter_2{ nullptr };
    wxTextCtrl* m_diameter_3{ nullptr };
};

class XYShrinkagePanel : public wxScrolledWindow
{
public:
    explicit XYShrinkagePanel(wxWindow* parent) : wxScrolledWindow(parent, wxID_ANY)
    {
        SetScrollRate(0, FromDIP(10));
        auto* content = new wxBoxSizer(wxVERTICAL);
        auto* title = new wxStaticText(this, wxID_ANY, _L("Calistar XY Shrinkage and Skew Calibration"));
        title->SetFont(Label::Head_14);
        content->Add(title, 0, wxBOTTOM, FromDIP(16));
        auto* instructions = new wxStaticText(this, wxID_ANY,
            _L("1. Load the Calistar 100 x 2 test. Use one filament and your calibrated flow settings. The test object disables contour and hole compensation without changing your process preset. Keep the model at 100% scale and its original orientation. Record the filament Shrinkage (XY) percentage used for the print.\n\n"
               "2. Let the print cool completely, then remove it from the bed. With the missing wedge in the central disk at the upper right, X is left-right and Y is up-down. Measure above the first-layer edge.\n\n"
               "3. Enter matching outside and inside readings for each position you measure, starting with the outermost (100 mm), then the inner position (50 mm). Leave unused pairs blank; include at least one complete pair on each axis.\n\n"
               "4. Calculate, review X and Y, then apply to the named filament. Orca uses one uniform XY percentage. XY skew is a separate printer correction in the section below; investigate unequal axes or oversized results before applying shrinkage."));
        instructions->Wrap(FromDIP(760));
        content->Add(instructions, 0, wxBOTTOM, FromDIP(16));
        auto* measuring = new wxStaticText(this, wxID_ANY, _L("How to measure the cooled print"));
        measuring->SetFont(Label::Head_14);
        content->Add(measuring, 0, wxBOTTOM, FromDIP(12));
        auto* measuring_steps = new wxStaticText(this, wxID_ANY,
            _L("Place the print top-side up, with the center notch pointing to the upper right. X runs left-right; Y runs bottom-top. Zero your calipers with the jaws closed.\n\n"
               "OUTSIDE (blue arrows): close the large jaws gently around the two matching outside faces. INSIDE (red arrows): open the small jaws against the two matching inside faces. Use the built-in caliper rests and measure from the TOP; measuring inside from underneath gives the wrong contact position.\n\n"
               "Match the labels at both ends: x1 with x1 and x2 with x2; repeat for y1 and y2. Keep the calipers parallel to that axis, with both jaws flat against the faces. Avoid chamfers, corners, seams and the first-layer lip. Do not squeeze the frame.\n\n"
               "For each position, enter BOTH outside and inside readings. They have the SAME nominal length even though they use different contact faces. Do not subtract the frame thickness. Reseat the calipers three times; if readings agree, enter their average. Recheck readings that vary noticeably.\n\n"
               "Use x/y measurements for shrinkage. The D/d diagonal measurements are optional and are used only by the separate XY skew calculator below."));
        measuring_steps->Wrap(FromDIP(760));
        content->Add(measuring_steps, 0, wxBOTTOM, FromDIP(16));
        wxImage guide;
        if (guide.LoadFile(wxString::FromUTF8((Slic3r::resources_dir() + "/calib/xy_shrinkage/measurement_guide_100x2.png").c_str()), wxBITMAP_TYPE_PNG)) {
            // Rendered from upstream's two-position diagram; no three-position labels.
            m_guide = guide;
            m_guide_bitmap = new wxStaticBitmap(this, wxID_ANY, wxBitmap(m_guide));
            content->Add(m_guide_bitmap, 0, wxBOTTOM, FromDIP(12));
        }
        content->Add(new wxHyperlinkCtrl(this, wxID_ANY, _L("Calistar measurement guide and source (GPL-3.0)"),
            "https://github.com/dirtdigger/fleur_de_cali/wiki/Measuring"), 0, wxBOTTOM, FromDIP(16));
        auto* generate = new wxButton(this, wxID_ANY, _L("Load Calistar test model"));
        content->Add(generate, 0, wxBOTTOM, FromDIP(16));
        auto* settings = new wxFlexGridSizer(2, FromDIP(8), FromDIP(12));
        settings->Add(new wxStaticText(this, wxID_ANY, _L("Shrinkage (XY) used for test (%)")), 0, wxALIGN_CENTER_VERTICAL);
        m_test_percent = new wxTextCtrl(this, wxID_ANY, "100.0000");
        settings->Add(m_test_percent);
        settings->Add(new wxStaticText(this, wxID_ANY, _L("Outside jaw accuracy (+/- mm)")), 0, wxALIGN_CENTER_VERTICAL);
        m_outside_accuracy = new wxTextCtrl(this, wxID_ANY, "0.02");
        m_outside_accuracy->SetToolTip(_L("Enter the positive outside-measurement error limit, not the display resolution. Example: enter 0.02 for +/-0.02 mm."));
        settings->Add(m_outside_accuracy);
        settings->Add(new wxStaticText(this, wxID_ANY, _L("Inside jaw accuracy (+/- mm)")), 0, wxALIGN_CENTER_VERTICAL);
        m_inside_accuracy = new wxTextCtrl(this, wxID_ANY, "0.04");
        m_inside_accuracy->SetToolTip(_L("Enter the positive inside-measurement error limit. The defaults, outside 0.02 and inside 0.04 mm, match the Mitutoyo CD-6 inch ASX. Check your instrument specifications."));
        settings->Add(m_inside_accuracy);
        content->Add(settings, 0, wxBOTTOM, FromDIP(16));

        auto* measurements = new wxFlexGridSizer(5, FromDIP(8), FromDIP(12));
        for (const auto& label : {_L("Measuring faces / nominal"), _L("X outside"), _L("X inside"), _L("Y outside"), _L("Y inside")})
            measurements->Add(new wxStaticText(this, wxID_ANY, label));
        for (size_t i = 0; i < m_readings.size(); ++i) {
            const auto label = wxString::Format(_L("x%d / y%d - %.0f mm"), int(i + 1), int(i + 1), calistar_axis_nominals[i]);
            measurements->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
            for (size_t column = 0; column < m_readings[i].size(); ++column) {
                auto*& field = m_readings[i][column];
                field = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(FromDIP(100), -1));
                field->SetToolTip(column % 2 == 0
                    ? _L("Use the large outside jaws on the matching blue-arrow faces. Enter the average measured length in mm, not the error or nominal length.")
                    : _L("Use the small inside jaws from the top, seated on the caliper rests, on the matching red-arrow faces. Enter the average measured length in mm."));
                measurements->Add(field, 0, wxEXPAND);
                field->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { invalidate(); });
            }
        }
        content->Add(measurements, 0, wxBOTTOM, FromDIP(16));
        auto* calculate = new wxButton(this, wxID_ANY, _L("Calculate XY shrinkage"));
        m_apply = new wxButton(this, wxID_ANY, _L("Apply to selected filament (all nozzle variants)"));
        m_apply->Disable();
        content->Add(calculate, 0, wxBOTTOM, FromDIP(8));
        content->Add(m_apply, 0, wxBOTTOM, FromDIP(16));
        m_result = new wxStaticText(this, wxID_ANY, _L("Enter paired measurements to calculate shrinkage."));
        content->Add(m_result, 0, wxBOTTOM, FromDIP(16));
        auto* explanation = new wxStaticText(this, wxID_ANY,
            _L("New Shrinkage (XY) = test percentage x sum of measured lengths / sum of nominal lengths.\n"
               "100% means no shrinkage. A 99% result makes Orca enlarge XY by 100/99. Applying leaves Z shrinkage, flow, contour and hole compensation unchanged. Save the filament preset afterward.\n"
               "The axis comparison uses both jaw accuracy limits as conservative error bounds. These limits do not change the calculated shrinkage and are not reduced by averaging repeated readings. Warping, technique, skew and printer motion can introduce additional error."));
        explanation->Wrap(FromDIP(760));
        content->Add(explanation);
        auto* skew_title = new wxStaticText(this, wxID_ANY, _L("XY Skew - Kalico / Klipper"));
        skew_title->SetFont(Label::Head_14);
        content->Add(skew_title, 0, wxTOP | wxBOTTOM, FromDIP(16));
        auto* skew_guide = new wxStaticText(this, wxID_ANY,
            _L("Skew corrects the angle between printer axes. It is stored in firmware, separately from filament shrinkage.\n\n"
               "For an initial calibration, print with XY skew correction disabled throughout the print, including your start macro. The model loader cannot disable firmware correction. Keep the model unrotated and unscaled.\n\n"
               "With the center notch at the upper right, D runs bottom-left to top-right; d runs top-left to bottom-right. Use the LARGE outside jaws on the blue-arrow diagonal faces in the diagram. Enter the D1/d1 pair (100 mm). This two-position model has only one diagonal measurement pair. Do not use inside jaws or enter X/Y side lengths in these fields.\n\n"
               "Also enter outside X and Y readings in the table above. Calculate to see signed skew and a command preview. If correction was already enabled, use the result only as a residual check; it is not an iterative replacement for your existing correction. This flat model does not measure XZ or YZ skew."));
        skew_guide->Wrap(FromDIP(760));
        content->Add(skew_guide, 0, wxBOTTOM, FromDIP(16));
        auto* diagonal_grid = new wxFlexGridSizer(3, FromDIP(8), FromDIP(12));
        for (const auto& label : {_L("Diagonal faces / nominal"), _L("D outside (mm)"), _L("d outside (mm)")})
            diagonal_grid->Add(new wxStaticText(this, wxID_ANY, label));
        for (size_t row = 0; row < m_diagonals.size(); ++row) {
            const auto label = wxString::Format(_L("D%d / d%d - %.0f mm"), int(row + 1), int(row + 1), calistar_diagonal_nominals[row]);
            diagonal_grid->Add(new wxStaticText(this, wxID_ANY, label));
            for (auto*& field : m_diagonals[row]) {
                field = new wxTextCtrl(this, wxID_ANY);
                diagonal_grid->Add(field);
                field->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { invalidate_skew(); });
            }
        }
        content->Add(diagonal_grid, 0, wxBOTTOM, FromDIP(16));
        m_skew_disabled = new wxCheckBox(this, wxID_ANY, _L("This print was made with XY skew correction disabled"));
        content->Add(m_skew_disabled, 0, wxBOTTOM, FromDIP(12));
        m_skew_disabled->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { invalidate_skew(); });
        auto* calculate_skew = new wxButton(this, wxID_ANY, _L("Calculate XY skew"));
        calculate_skew->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { calculate_skew_result(); });
        content->Add(calculate_skew, 0, wxBOTTOM, FromDIP(12));
        m_skew_result = new wxStaticText(this, wxID_ANY, _L("Enter outside X/Y and paired diagonal readings."));
        content->Add(m_skew_result, 0, wxBOTTOM, FromDIP(12));
        m_skew_command = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(FromDIP(720), -1), wxTE_READONLY);
        content->Add(m_skew_command, 0, wxBOTTOM, FromDIP(12));
        m_copy_skew = new wxButton(this, wxID_ANY, _L("Copy command (does not send to printer)"));
        m_copy_skew->Disable();
        m_copy_skew->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            if (!m_skew_command->IsEmpty() && wxTheClipboard->Open()) {
                wxTheClipboard->SetData(new wxTextDataObject(m_skew_command->GetValue()));
                wxTheClipboard->Close();
            }
        });
        content->Add(m_copy_skew, 0, wxBOTTOM, FromDIP(12));
        auto* firmware_steps = new wxStaticText(this, wxID_ANY,
            _L("To apply manually: enable [skew_correction] in your printer configuration, then run the generated SET_SKEW command in the printer console. Save with SKEW_PROFILE SAVE=calistar_xy followed by SAVE_CONFIG when the printer is idle. SAVE_CONFIG restarts firmware.\n"
               "Load that profile in your start macro after homing and edge/purge moves. Verify with a new print made with correction enabled. SET_SKEW XY changes only XY; existing XZ/YZ values are retained. This page never sends commands, changes firmware or edits your start G-code."));
        firmware_steps->Wrap(FromDIP(760));
        content->Add(firmware_steps);
        auto* layout = new wxBoxSizer(wxVERTICAL);
        layout->Add(content, 0, wxALL, FromDIP(28));
        SetSizerAndFit(layout);
        rescale();
        wxGetApp().UpdateDarkUI(this);
        capture_baseline();
        m_test_percent->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { invalidate(); });
        m_outside_accuracy->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { invalidate(); });
        m_inside_accuracy->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { invalidate(); });
        calculate->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { calculate_result(); });
        m_apply->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { apply_result(); });
        generate->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            CallAfter([this]() {
                auto* plater = wxGetApp().plater();
                if (!plater || plater->new_project(false, false, _L("XY Shrinkage")) == wxID_CANCEL)
                    return;
                wxGetApp().mainframe->select_tab(TAB_ID_PREPARE);
                const auto loaded = plater->load_files(std::vector<std::string>{Slic3r::resources_dir() + "/calib/xy_shrinkage/" + calistar_model_filename}, LoadStrategy::LoadModel);
                if (loaded.empty()) {
                    set_result(_L("Unable to load the Calistar model."));
                    return;
                }
                for (const size_t index : loaded) {
                    auto& config = plater->model().objects[index]->config;
                    config.set_key_value("xy_contour_compensation", new ConfigOptionFloat(0.));
                    config.set_key_value("xy_hole_compensation", new ConfigOptionFloat(0.));
                    config.set_key_value("enable_circle_compensation", new ConfigOptionBool(false));
                }
                plater->changed_objects(loaded);
                for (auto& row : m_readings)
                    for (auto* field : row)
                        field->ChangeValue(wxEmptyString);
                for (auto& row : m_diagonals)
                    for (auto* field : row)
                        field->ChangeValue(wxEmptyString);
                m_skew_disabled->SetValue(false);
                capture_baseline();
                invalidate();
            });
        });
        Bind(wxEVT_SHOW, [this](wxShowEvent& event) {
            if (event.IsShown()) {
                bool empty = true;
                for (const auto& row : m_readings)
                    for (const auto* field : row)
                        empty &= field->IsEmpty();
                if (empty)
                    capture_baseline();
            }
            event.Skip();
        });
    }

    void rescale()
    {
        if (m_guide_bitmap)
            m_guide_bitmap->SetBitmap(wxBitmap(m_guide.Scale(FromDIP(575), FromDIP(575), wxIMAGE_QUALITY_HIGH)));
        Layout();
        FitInside();
    }

private:
    std::array<std::array<wxTextCtrl*, 4>, calistar_axis_nominals.size()> m_readings{};
    std::array<std::array<wxTextCtrl*, 2>, calistar_diagonal_nominals.size()> m_diagonals{};
    wxCheckBox* m_skew_disabled{nullptr};
    wxStaticText* m_skew_result{nullptr};
    wxTextCtrl* m_skew_command{nullptr};
    wxButton* m_copy_skew{nullptr};
    wxTextCtrl* m_test_percent{nullptr};
    wxTextCtrl* m_outside_accuracy{nullptr};
    wxTextCtrl* m_inside_accuracy{nullptr};
    wxStaticText* m_result{nullptr};
    wxButton* m_apply{nullptr};
    wxImage m_guide;
    wxStaticBitmap* m_guide_bitmap{nullptr};
    double m_suggested = 100.;
    std::string m_target_name;
    std::string m_target_shrink;

    void set_result(const wxString& text)
    {
        m_result->SetLabel(text);
        m_result->Wrap(FromDIP(760));
        Layout();
        FitInside();
    }

    void invalidate()
    {
        invalidate_skew();
        m_apply->Disable();
        set_result(_L("Enter paired measurements to calculate shrinkage."));
    }

    void invalidate_skew()
    {
        if (m_skew_command)
            m_skew_command->ChangeValue(wxEmptyString);
        if (m_copy_skew)
            m_copy_skew->Disable();
        if (m_skew_result)
            m_skew_result->SetLabel(_L("Enter outside X/Y and paired diagonal readings."));
        Layout();
        FitInside();
    }

    void calculate_skew_result()
    {
        invalidate_skew();
        auto report = [this](const wxString& text) {
            m_skew_result->SetLabel(text);
            m_skew_result->Wrap(FromDIP(760));
            Layout();
            FitInside();
        };
        std::array<XYShrinkagePair, 3> x{}, y{};
        for (size_t row = 0; row < m_readings.size(); ++row) {
            for (size_t axis = 0; axis < 2; ++axis) {
                const auto* field = m_readings[row][axis * 2];
                if (field->IsEmpty())
                    continue;
                auto& pair = axis == 0 ? x[row] : y[row];
                pair.nominal = calistar_axis_nominals[row];
                if (!field->GetValue().ToDouble(&pair.outside)) {
                    report(_L("Enter valid outside X and Y measurements in the table above."));
                    return;
                }
            }
        }
        std::array<XYShrinkagePair, 2> diagonals{};
        for (size_t row = 0; row < m_diagonals.size(); ++row) {
            if (m_diagonals[row][0]->IsEmpty() && m_diagonals[row][1]->IsEmpty())
                continue;
            auto& pair = diagonals[row];
            pair.nominal = calistar_diagonal_nominals[row];
            if (!m_diagonals[row][0]->GetValue().ToDouble(&pair.outside) ||
                !m_diagonals[row][1]->GetValue().ToDouble(&pair.inside)) {
                report(_L("Each diagonal position needs both its D and d outside readings."));
                return;
            }
        }
        try {
            const auto skew = calculate_calistar_xy_skew(x, y, diagonals);
            wxString message = wxString::Format(_L("XY skew correction angle: %.6f degrees\nSkew factor: %.8f\n"), skew.degrees, skew.factor);
            if (m_skew_disabled->GetValue()) {
                m_skew_command->ChangeValue(wxString::FromUTF8(skew.command.c_str()));
                m_copy_skew->Enable();
                message += _L("The command uses equivalent reference lengths calculated from the angle, not your raw Calistar readings. Review before applying to the printer.");
            } else {
                message += _L("Residual measurement only. Command export requires a print made with XY skew correction disabled, including in the start macro.");
            }
            report(message);
        } catch (const std::invalid_argument&) {
            report(_L("Check the outside X/Y readings, D/d pairing, orientation and nominal spans. Measurements must be positive and finite, with plausible geometry and skew within five degrees."));
        }
    }

    void capture_baseline()
    {
        if (!wxGetApp().preset_bundle)
            return;
        const auto* shrink = wxGetApp().preset_bundle->filaments.get_edited_preset().config.option<ConfigOptionPercents>("filament_shrink");
        if (shrink && !shrink->values.empty()) {
            const double first = shrink->values.front();
            const bool uniform = std::all_of(shrink->values.begin(), shrink->values.end(),
                [first](double value) { return value == first; });
            // A variant-specific preset needs the actual value used for the
            // test, not an arbitrary first nozzle's value.
            m_test_percent->ChangeValue(uniform ? wxString::Format("%.6f", first) : wxString());
        }
    }

    void calculate_result()
    {
        m_apply->Disable();
        std::array<XYShrinkagePair, 3> x{}, y{};
        double baseline = 0., outside_accuracy = 0., inside_accuracy = 0.;
        if (!m_test_percent->GetValue().ToDouble(&baseline) ||
            !m_outside_accuracy->GetValue().ToDouble(&outside_accuracy) ||
            !m_inside_accuracy->GetValue().ToDouble(&inside_accuracy)) {
            set_result(_L("Enter a valid test percentage and both jaw accuracy limits."));
            return;
        }
        for (size_t i = 0; i < m_readings.size(); ++i) {
            for (size_t axis = 0; axis < 2; ++axis) {
                const auto* outside = m_readings[i][axis * 2];
                const auto* inside = m_readings[i][axis * 2 + 1];
                if (outside->IsEmpty() && inside->IsEmpty())
                    continue;
                auto& pair = axis == 0 ? x[i] : y[i];
                pair.nominal = calistar_axis_nominals[i];
                if (!outside->GetValue().ToDouble(&pair.outside) || !inside->GetValue().ToDouble(&pair.inside)) {
                    set_result(_L("Each used position needs both outside and inside measurements."));
                    return;
                }
            }
        }
        try {
            const auto result = calculate_xy_shrinkage(x, y, baseline, outside_accuracy, inside_accuracy);
            if (!wxGetApp().preset_bundle)
                return;
            const auto& preset = wxGetApp().preset_bundle->filaments.get_edited_preset();
            m_target_name = preset.name;
            m_target_shrink = preset.config.opt_serialize("filament_shrink");
            // Apply the same two-decimal percentage that is shown in the result.
            m_suggested = std::round(result.xy_percent * 100.) / 100.;
            wxString message = wxString::Format(_L("X: %.2f%%\nY: %.2f%%\nCombined Shrinkage (XY): %.2f%%\nTarget filament: %s\n"),
                result.x_percent, result.y_percent, m_suggested, wxString::FromUTF8(m_target_name.c_str()));
            if (std::abs(result.x_percent - result.y_percent) > result.axis_difference_bound) {
                message += _L("X and Y differ beyond the entered caliper accuracy bound. Recheck measurements, skew, motion and warping before using uniform shrinkage compensation.");
            } else if (result.x_percent > baseline || result.y_percent > baseline) {
                message += _L("The print is oversized. Check measurements, flow and printer motion before treating this as material shrinkage.");
            } else if (result.xy_percent < baseline * 0.95) {
                message += _L("Apparent shrinkage exceeds 5%. Check the model size, orientation, measurements and printer motion before applying a correction.");
            } else {
                message += _L("Apply changes only the selected filament's XY shrinkage, across all its nozzle variants. Save the filament preset and print again to verify.");
                m_apply->Enable();
            }
            set_result(message);
        } catch (const std::invalid_argument&) {
            set_result(_L("Enter positive, finite paired readings on both axes, a test percentage from 50 to 150, and positive, finite outside and inside jaw accuracy limits. The calculated percentage must also be from 50 to 150."));
        }
    }

    void apply_result()
    {
        auto* tab = wxGetApp().get_tab(Preset::TYPE_FILAMENT);
        auto* plater = wxGetApp().plater();
        if (!tab || !plater || !wxGetApp().preset_bundle)
            return;
        const auto& preset = wxGetApp().preset_bundle->filaments.get_edited_preset();
        // A preset switch or another edit must never redirect a pending result.
        if (preset.name != m_target_name || preset.config.opt_serialize("filament_shrink") != m_target_shrink) {
            m_apply->Disable();
            set_result(_L("The selected filament or its shrinkage changed. Calculate again before applying."));
            return;
        }
        DynamicPrintConfig updated = preset.config;
        auto* shrink = updated.option<ConfigOptionPercents>("filament_shrink");
        if (!shrink || shrink->values.empty())
            return;
        for (double& value : shrink->values)
            value = m_suggested;
        tab->load_config(updated);
        plater->on_config_change(wxGetApp().preset_bundle->full_config());
        m_apply->Disable();
        set_result(wxString::Format(_L("Applied Shrinkage (XY): %.2f%% to %s. Save your filament preset to keep this value."),
            m_suggested, wxString::FromUTF8(m_target_name.c_str())));
    }
};

wxString get_calibration_type_name(CalibMode cali_mode)
{
    switch (cali_mode) {
    case CalibMode::Calib_PA_Line:
        return _L("Flow Dynamics");
    case CalibMode::Calib_Flow_Rate:
        return _L("Flow ratio");
    case CalibMode::Calib_Vol_speed_Tower:
        return _L("Max Volumetric Speed");
    case CalibMode::Calib_Temp_Tower:
        return _L("Temperature");
    case CalibMode::Calib_Fan_Speed_Tower:
        return _L("Fan Speed");
    case CalibMode::Calib_Bridge_Speed:
        return _L("Bridge Speed");
    case CalibMode::Calib_Bridge_Flow_Density:
        return _L("Bridge Flow / Density Matrix");
    case CalibMode::Calib_Bridge_Cooling:
        return _L("Bridge Cooling");
    case CalibMode::Calib_Scarf_Joint_Speed:
        return _L("Scarf Joint Speed");
    case CalibMode::Calib_Scarf_Length_Steps:
        return _L("Scarf Length / Steps");
    case CalibMode::Calib_Scarf_Conditional:
        return _L("Conditional Scarf Joint");
    case CalibMode::Calib_Scarf_Wipe_Speed:
        return _L("Scarf Seam Wipe Speed");
    case CalibMode::Calib_Scarf_Seam_Gap:
        return _L("Scarf Seam Gap");
    case CalibMode::Calib_Retraction_tower:
        return _L("Retraction");
    default:
        return "";
    }
}

MObjectPanel::MObjectPanel(wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style, const wxString& name)
{
    wxPanel::Create(parent, id, pos, SELECT_MACHINE_ITEM_SIZE, style, name);
    Bind(wxEVT_PAINT, &MObjectPanel::OnPaint, this);
    SetBackgroundColour(StateColor::darkModeColorFor(*wxWHITE));


    m_printer_status_offline = ScalableBitmap(this, "printer_status_offline", 12);
    m_printer_status_busy = ScalableBitmap(this, "printer_status_busy", 12);
    m_printer_status_idle = ScalableBitmap(this, "printer_status_idle", 12);
    m_printer_status_lock = ScalableBitmap(this, "printer_status_lock", 16);
    m_printer_in_lan = ScalableBitmap(this, "printer_in_lan", 16);

    Bind(wxEVT_ENTER_WINDOW, &MObjectPanel::on_mouse_enter, this);
    Bind(wxEVT_LEAVE_WINDOW, &MObjectPanel::on_mouse_leave, this);
    Bind(wxEVT_LEFT_UP, &MObjectPanel::on_mouse_left_up, this);
}


MObjectPanel::~MObjectPanel() {}


void MObjectPanel::set_printer_state(PrinterState state)
{
    m_state = state;
    Refresh();
}

void MObjectPanel::OnPaint(wxPaintEvent & event)
{
    wxPaintDC dc(this);
    doRender(dc);
}

void MObjectPanel::render(wxDC& dc)
{
#ifdef __WXMSW__
    wxSize     size = GetSize();
    wxMemoryDC memdc;
    wxBitmap   bmp(size.x, size.y);
    memdc.SelectObject(bmp);
    memdc.Blit({ 0, 0 }, size, &dc, { 0, 0 });

    {
        wxGCDC dc2(memdc);
        doRender(dc2);
    }

    memdc.SelectObject(wxNullBitmap);
    dc.DrawBitmap(bmp, 0, 0);
#else
    doRender(dc);
#endif
}

void MObjectPanel::doRender(wxDC& dc)
{
    auto   left = 10;
    wxSize size = GetSize();
    dc.SetPen(*wxTRANSPARENT_PEN);

    auto dwbitmap = m_printer_status_offline;
    if (m_state == PrinterState::IDLE) { dwbitmap = m_printer_status_idle; }
    if (m_state == PrinterState::BUSY) { dwbitmap = m_printer_status_busy; }
    if (m_state == PrinterState::OFFLINE) { dwbitmap = m_printer_status_offline; }
    if (m_state == PrinterState::LOCK) { dwbitmap = m_printer_status_lock; }
    if (m_state == PrinterState::IN_LAN) { dwbitmap = m_printer_in_lan; }

    // dc.DrawCircle(left, size.y / 2, 3);
    dc.DrawBitmap(dwbitmap.bmp(), wxPoint(left, (size.y - dwbitmap.GetBmpSize().y) / 2));

    left += dwbitmap.GetBmpSize().x + 8;
    dc.SetFont(Label::Body_13);
    dc.SetBackgroundMode(wxTRANSPARENT);
    dc.SetTextForeground(StateColor::darkModeColorFor(SELECT_MACHINE_GREY900));
    wxString dev_name = "";
    if (m_info) {
        dev_name = from_u8(m_info->get_dev_name());

        if (m_state == PrinterState::IN_LAN) {
            dev_name += _L("(LAN)");
        }
    }
    auto        sizet = dc.GetTextExtent(dev_name);
    auto        text_end = size.x - FromDIP(15);

    wxString finally_name = dev_name;
    if (sizet.x > (text_end - left)) {
        auto limit_width = text_end - left - dc.GetTextExtent("...").x - 15;
        for (auto i = 0; i < dev_name.length(); i++) {
            auto curr_width = dc.GetTextExtent(dev_name.substr(0, i));
            if (curr_width.x >= limit_width) {
                finally_name = dev_name.substr(0, i) + "...";
                break;
            }
        }
    }

    dc.DrawText(finally_name, wxPoint(left, (size.y - sizet.y) / 2));


    if (m_hover) {
        dc.SetPen(SELECT_MACHINE_BRAND);
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        dc.DrawRectangle(0, 0, size.x, size.y);
    }

}

void MObjectPanel::update_machine_info(MachineObject* info, bool is_my_devices)
{
    m_info = info;
    m_is_my_devices = is_my_devices;
    Refresh();
}

void MObjectPanel::on_mouse_enter(wxMouseEvent& evt)
{
    m_hover = true;
    Refresh();
}

void MObjectPanel::on_mouse_leave(wxMouseEvent& evt)
{
    m_hover = false;
    Refresh();
}

void MObjectPanel::on_mouse_left_up(wxMouseEvent& evt)
{
    if (m_is_my_devices) {
        if (m_info && m_info->is_lan_mode_printer()) {
            if (m_info->has_access_right() && m_info->is_avaliable()) {
                Slic3r::DeviceManager* dev = Slic3r::GUI::wxGetApp().getDeviceManager();
                if (!dev) return;
                dev->set_selected_machine(m_info->get_dev_id());
            }
        }
        else {
            Slic3r::DeviceManager* dev = Slic3r::GUI::wxGetApp().getDeviceManager();
            if (!dev) return;
            dev->set_selected_machine(m_info->get_dev_id());
        }
        wxCommandEvent event(EVT_DISSMISS_MACHINE_LIST);
        event.SetEventObject(this->GetParent()->GetParent());
        wxPostEvent(this, event);
    }
}

SelectMObjectPopup::SelectMObjectPopup(wxWindow* parent)
    :PopupWindow(parent, wxBORDER_NONE | wxPU_CONTAINS_CONTROLS), m_dismiss(false)
{
#ifdef __WINDOWS__
    SetDoubleBuffered(true);
#endif //__WINDOWS__


    SetSize(SELECT_MACHINE_POPUP_SIZE);
    SetMinSize(SELECT_MACHINE_POPUP_SIZE);
    SetMaxSize(SELECT_MACHINE_POPUP_SIZE);

    Freeze();
    wxBoxSizer* m_sizer_main = new wxBoxSizer(wxVERTICAL);
    SetBackgroundColour(SELECT_MACHINE_GREY400);



    m_scrolledWindow = new wxScrolledWindow(this, wxID_ANY, wxDefaultPosition, SELECT_MACHINE_LIST_SIZE, wxHSCROLL | wxVSCROLL);
    m_scrolledWindow->SetBackgroundColour(*wxWHITE);
    m_scrolledWindow->SetMinSize(SELECT_MACHINE_LIST_SIZE);
    m_scrolledWindow->SetScrollRate(0, 5);
    auto m_sizxer_scrolledWindow = new wxBoxSizer(wxVERTICAL);
    m_scrolledWindow->SetSizer(m_sizxer_scrolledWindow);
    m_scrolledWindow->Layout();
    m_sizxer_scrolledWindow->Fit(m_scrolledWindow);

    m_sizer_my_devices = new wxBoxSizer(wxVERTICAL);
    m_sizxer_scrolledWindow->Add(m_sizer_my_devices, 0, wxEXPAND, 0);


    m_sizer_main->Add(m_scrolledWindow, 0, wxALL | wxEXPAND, FromDIP(2));

    SetSizer(m_sizer_main);
    Layout();
    Thaw();

#ifdef __APPLE__
    m_scrolledWindow->Bind(wxEVT_LEFT_UP, &SelectMObjectPopup::OnLeftUp, this);
#endif // __APPLE__

    m_refresh_timer = new wxTimer();
    m_refresh_timer->SetOwner(this);
    Bind(EVT_UPDATE_USER_MLIST, &SelectMObjectPopup::update_machine_list, this);
    Bind(wxEVT_TIMER, &SelectMObjectPopup::on_timer, this);
    Bind(EVT_DISSMISS_MACHINE_LIST, &SelectMObjectPopup::on_dissmiss_win, this);
}

SelectMObjectPopup::~SelectMObjectPopup() { delete m_refresh_timer; }

void SelectMObjectPopup::Popup(wxWindow* WXUNUSED(focus))
{
    BOOST_LOG_TRIVIAL(trace) << "get_print_info: start";
    if (m_refresh_timer) {
        m_refresh_timer->Stop();
        m_refresh_timer->Start(MACHINE_LIST_REFRESH_INTERVAL);
    }

    const std::string provider = wxGetApp().get_printer_cloud_provider();
    if (wxGetApp().is_user_login(provider)) {
        if (!get_print_info_thread) {
            get_print_info_thread = new boost::thread(Slic3r::create_thread([this, token = std::weak_ptr<int>(m_token), provider] {
                NetworkAgent* agent = wxGetApp().getAgent();
                unsigned int http_code;
                std::string body;
                int result = agent->get_user_print_info(&http_code, &body, provider);

                wxGetApp().CallAfter([token, this, result, body]() {
                    if (token.expired()) {return;}
                    if (result == 0) {
                        m_print_info = body;
                    }
                    else {
                        m_print_info = "";
                    }

                    wxCommandEvent event(EVT_UPDATE_USER_MLIST);
                    event.SetEventObject(this);
                    wxPostEvent(this, event);
                });
            }));
        }
    }

    wxPostEvent(this, wxTimerEvent(*m_refresh_timer));
    PopupWindow::Popup();
}

void SelectMObjectPopup::OnDismiss()
{
    BOOST_LOG_TRIVIAL(trace) << "get_print_info: dismiss";
    m_dismiss = true;

    if (m_refresh_timer) {
        m_refresh_timer->Stop();
    }
    if (get_print_info_thread) {
        if (get_print_info_thread->joinable()) {
            get_print_info_thread->join();
            delete get_print_info_thread;
            get_print_info_thread = nullptr;
        }
    }

    wxCommandEvent event(EVT_FINISHED_UPDATE_MLIST);
    event.SetEventObject(this);
    wxPostEvent(this, event);
}

bool SelectMObjectPopup::ProcessLeftDown(wxMouseEvent& event) {
    return PopupWindow::ProcessLeftDown(event);
}

bool SelectMObjectPopup::Show(bool show) {
    if (show) {
        for (int i = 0; i < m_user_list_machine_panel.size(); i++) {
            m_user_list_machine_panel[i]->mPanel->update_machine_info(nullptr);
            m_user_list_machine_panel[i]->mPanel->Hide();
        }
    }
    return PopupWindow::Show(show);
}

void SelectMObjectPopup::on_timer(wxTimerEvent& event)
{
    BOOST_LOG_TRIVIAL(trace) << "SelectMObjectPopup on_timer";
    wxCommandEvent user_event(EVT_UPDATE_USER_MLIST);
    user_event.SetEventObject(this);
    wxPostEvent(this, user_event);
}

void SelectMObjectPopup::update_user_devices()
{
    Slic3r::DeviceManager* dev = Slic3r::GUI::wxGetApp().getDeviceManager();
    if (!dev) return;

    if (!m_print_info.empty()) {
        dev->parse_user_print_info(m_print_info);
        m_print_info = "";
    }

    m_bind_machine_list.clear();
    m_bind_machine_list = dev->get_my_machine_list();

    //sort list
    std::vector<std::pair<std::string, MachineObject*>> user_machine_list;
    for (auto& it : m_bind_machine_list) {
        user_machine_list.push_back(it);
    }

    std::sort(user_machine_list.begin(), user_machine_list.end(), [&](auto& a, auto& b) {
        if (a.second && b.second) {
            return a.second->get_dev_name().compare(b.second->get_dev_name()) < 0;
        }
        return false;
        });

    BOOST_LOG_TRIVIAL(trace) << "SelectMObjectPopup update_machine_list start";
    this->Freeze();
    m_scrolledWindow->Freeze();
    int i = 0;

    for (auto& elem : user_machine_list) {
        MachineObject* mobj = elem.second;
        MObjectPanel* op = nullptr;
        if (i < m_user_list_machine_panel.size()) {
            op = m_user_list_machine_panel[i]->mPanel;
            op->Show();
        }
        else {
            op = new MObjectPanel(m_scrolledWindow, wxID_ANY);
            MPanel* mpanel = new MPanel();
            mpanel->mIndex = wxString::Format("%d", i);
            mpanel->mPanel = op;
            m_user_list_machine_panel.push_back(mpanel);
            m_sizer_my_devices->Add(op, 0, wxEXPAND, 0);
        }
        i++;
        op->update_machine_info(mobj, true);
        //set in lan
        if (mobj->is_lan_mode_printer()) {
            if (!mobj->is_online()) {
                continue;
            }
            else {
                if (mobj->has_access_right() && mobj->is_avaliable()) {
                    op->set_printer_state(PrinterState::IN_LAN);
                    op->SetToolTip(_L("Online"));
                }
                else {
                    op->set_printer_state(PrinterState::LOCK);
                }
            }
        }
        else {
            if (!mobj->is_online()) {
                op->SetToolTip(_L("Offline"));
                op->set_printer_state(PrinterState::OFFLINE);
            }
            else {
                if (mobj->is_in_printing()) {
                    op->SetToolTip(_L("Busy"));
                    op->set_printer_state(PrinterState::BUSY);
                }
                else {
                    op->SetToolTip(_L("Online"));
                    op->set_printer_state(PrinterState::IDLE);
                }
            }
        }
    }

    for (int j = i; j < m_user_list_machine_panel.size(); j++) {
        m_user_list_machine_panel[j]->mPanel->update_machine_info(nullptr);
        m_user_list_machine_panel[j]->mPanel->Hide();
    }
    //m_sizer_my_devices->Layout();

    if (m_my_devices_count != i) {
        m_scrolledWindow->Fit();
    }
    m_scrolledWindow->Layout();
    m_scrolledWindow->Thaw();
    Layout();
    Fit();
    this->Thaw();
    m_my_devices_count = i;
}

void SelectMObjectPopup::on_dissmiss_win(wxCommandEvent& event)
{
    Dismiss();
}

void SelectMObjectPopup::update_machine_list(wxCommandEvent& event)
{
    update_user_devices();
    BOOST_LOG_TRIVIAL(trace) << "SelectMObjectPopup update_machine_list end";
}

void SelectMObjectPopup::OnLeftUp(wxMouseEvent& event)
{
    auto mouse_pos = ClientToScreen(event.GetPosition());
    auto wxscroll_win_pos = m_scrolledWindow->ClientToScreen(wxPoint(0, 0));

    if (mouse_pos.x > wxscroll_win_pos.x && mouse_pos.y > wxscroll_win_pos.y && mouse_pos.x < (wxscroll_win_pos.x + m_scrolledWindow->GetSize().x) &&
        mouse_pos.y < (wxscroll_win_pos.y + m_scrolledWindow->GetSize().y)) {

        for (MPanel* p : m_user_list_machine_panel) {
            auto p_rect = p->mPanel->ClientToScreen(wxPoint(0, 0));
            if (mouse_pos.x > p_rect.x && mouse_pos.y > p_rect.y && mouse_pos.x < (p_rect.x + p->mPanel->GetSize().x) && mouse_pos.y < (p_rect.y + p->mPanel->GetSize().y)) {
                wxMouseEvent event(wxEVT_LEFT_UP);
                auto         tag_pos = p->mPanel->ScreenToClient(mouse_pos);
                event.SetPosition(tag_pos);
                event.SetEventObject(p->mPanel);
                wxPostEvent(p->mPanel, event);
            }
        }
    }
}


CalibrationPanel::CalibrationPanel(wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style)
    : wxPanel(parent, id, pos, size, style),
    m_mobjectlist_popup(SelectMObjectPopup(this))
{
    SetBackgroundColour(*wxWHITE);

    init_tabpanel();

    wxBoxSizer* sizer_main = new wxBoxSizer(wxVERTICAL);
    sizer_main->Add(m_tabpanel, 1, wxEXPAND, 0);

    SetSizerAndFit(sizer_main);
    Layout();

    init_timer();
    Bind(wxEVT_TIMER, &CalibrationPanel::on_timer, this);
}

void CalibrationPanel::init_tabpanel() {
    m_side_tools = new SideTools(this, wxID_ANY);
    m_side_tools->get_panel()->Connect(wxEVT_LEFT_DOWN, wxMouseEventHandler(CalibrationPanel::on_printer_clicked), NULL, this);


    wxBoxSizer* sizer_side_tools = new wxBoxSizer(wxVERTICAL);
    sizer_side_tools->Add(m_side_tools, 1, wxEXPAND, 0);

    m_tabpanel = new Tabbook(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, sizer_side_tools, wxNB_LEFT | wxTAB_TRAVERSAL | wxNB_NOPAGETHEME);
    m_side_tools->set_table_panel(m_tabpanel);
    m_tabpanel->SetBackgroundColour(wxColour("#FEFFFF")); // ORCA match sidebar background color

    m_cali_panels[0] = new PressureAdvanceWizard(m_tabpanel);
    m_cali_panels[1] = new FlowRateWizard(m_tabpanel);
    //m_cali_panels[2] = new MaxVolumetricSpeedWizard(m_tabpanel);

    for (int i = 0; i < (int)CALI_MODE_COUNT; i++) {
        bool selected = false;
        if (i == 0)
            selected = true;
        m_tabpanel->AddPage(m_cali_panels[i],
            get_calibration_type_name(m_cali_panels[i]->get_calibration_mode()),
            selected);
    }

    m_contour_panel = new ContourCompensationPanel(m_tabpanel);
    m_tabpanel->AddPage(m_contour_panel, _L("Contour Compensation"), false);
    m_xy_shrinkage_panel = new XYShrinkagePanel(m_tabpanel);
    m_tabpanel->AddPage(m_xy_shrinkage_panel, _L("XY Shrinkage / Skew"), false);

    // ORCA use standard paddings and keep arrow icon for consistent look between sidebars
    //for (int i = 0; i < (int)CALI_MODE_COUNT; i++)
    //    m_tabpanel->SetPageImage(i, "");

    //auto padding_size = m_tabpanel->GetBtnsListCtrl()->GetPaddingSize(0);
    //m_tabpanel->GetBtnsListCtrl()->SetPaddingSize({ FromDIP(15), padding_size.y });

    m_initialized = true;
}

void CalibrationPanel::init_timer()
{
    m_refresh_timer = new wxTimer();
    m_refresh_timer->SetOwner(this);
    m_refresh_timer->Start(REFRESH_INTERVAL);
    wxPostEvent(this, wxCommandEvent(wxEVT_TIMER));
}

void CalibrationPanel::on_timer(wxTimerEvent& event) {
    update_all();
}

void CalibrationPanel::update_print_error_info(int code, std::string msg, std::string extra) {
    // update current wizard only
    int curr_selected = m_tabpanel->GetSelection();
    if (curr_selected >= 0 && curr_selected < CALI_MODE_COUNT) {
        if (m_cali_panels[curr_selected]) {
            auto page = m_cali_panels[curr_selected]->get_curr_step()->page;
            if (page) {
                if (page->get_page_type() == CaliPageType::CALI_PAGE_PRESET) {
                    auto preset_page = static_cast<CalibrationPresetPage*>(page);
                    preset_page->update_print_error_info(code, msg, extra);
                }
                if (page->get_page_type() == CaliPageType::CALI_PAGE_COARSE_SAVE) {
                    auto corase_page = static_cast<CalibrationFlowCoarseSavePage*>(page);
                    corase_page->update_print_error_info(code, msg, extra);
                }
            }
        }
    }
}

void CalibrationPanel::update_all() {

    NetworkAgent* m_agent = wxGetApp().getAgent();
    Slic3r::DeviceManager* dev = Slic3r::GUI::wxGetApp().getDeviceManager();
    if (!dev) return;
    obj = dev->get_selected_machine();

    // check valid machine
    if (obj && dev->get_my_machine(obj->get_dev_id()) == nullptr) {
        dev->set_selected_machine("", false);
        if (m_agent) m_agent->set_user_selected_machine("");
        show_status((int) MONITOR_NO_PRINTER);
        return;
    }

    // update current wizard only
    int curr_selected = m_tabpanel->GetSelection();

    if (curr_selected >= 0 && curr_selected < CALI_MODE_COUNT) {
        if (m_cali_panels[curr_selected])
            m_cali_panels[curr_selected]->update(obj);
    }

    if (obj) {
        if (last_obj != obj && obj->is_info_ready()) {
            for (int i = 0; i < CALI_MODE_COUNT; i++) {
                m_cali_panels[i]->on_device_connected(obj);
            }
            last_obj = obj;
        }
    }

    if (obj && obj->connection_type() != last_conn_type) {
        last_conn_type = obj->connection_type();
    }

    m_side_tools->update_status(obj);

    if (!obj) {
        show_status((int)MONITOR_NO_PRINTER);
        return;
    }

    if (obj->is_connecting()) {
        show_status(MONITOR_CONNECTING);
        return;
    }
    else if (!obj->is_connected()) {
        int server_status = 0;
        // only disconnected server in cloud mode
        if (obj->connection_type() != "lan") {
            if (m_agent) {
                server_status = m_agent->is_server_connected(wxGetApp().get_printer_cloud_provider()) ? 0 : (int)MONITOR_DISCONNECTED_SERVER;
            }
        }
        show_status((int)MONITOR_DISCONNECTED + server_status);
        return;
    }

    show_status(MONITOR_NORMAL);
}

void CalibrationPanel::show_status(int status)
{
    if (!m_initialized) return;
    if (last_status == status)return;
    last_status = status;

    BOOST_LOG_TRIVIAL(info) << "monitor: show_status = " << status;


    Freeze();
    // update panels
    if (m_side_tools) { m_side_tools->show_status(status); };

    if ((status & (int)MonitorStatus::MONITOR_NO_PRINTER) != 0) {
        set_default();
        m_tabpanel->Layout();
    }
    else if (((status & (int)MonitorStatus::MONITOR_NORMAL) != 0)
        || ((status & (int)MonitorStatus::MONITOR_DISCONNECTED) != 0)
        || ((status & (int)MonitorStatus::MONITOR_DISCONNECTED_SERVER) != 0)
        || ((status & (int)MonitorStatus::MONITOR_CONNECTING) != 0))
    {

        if (((status & (int)MonitorStatus::MONITOR_DISCONNECTED) != 0)
            || ((status & (int)MonitorStatus::MONITOR_DISCONNECTED_SERVER) != 0)
            || ((status & (int)MonitorStatus::MONITOR_CONNECTING) != 0))
        {
            set_default();
        }
        m_tabpanel->Layout();
    }
    Layout();
    Thaw();
}

bool CalibrationPanel::Show(bool show) {
    if (show) {
        m_refresh_timer->Stop();
        m_refresh_timer->SetOwner(this);
        m_refresh_timer->Start(REFRESH_INTERVAL);
        wxPostEvent(this, wxCommandEvent(wxEVT_TIMER));

        DeviceManager* dev = Slic3r::GUI::wxGetApp().getDeviceManager();
        if (dev) {
            //set a default machine when obj is null
            obj = dev->get_selected_machine();
            if (obj == nullptr) {
                dev->load_last_machine();
            }
            else {
                obj->reset_update_time();
            }
        }

    }
    else {
        m_refresh_timer->Stop();
    }
    return wxPanel::Show(show);
}

void CalibrationPanel::on_printer_clicked(wxMouseEvent& event)
{
    auto mouse_pos = ClientToScreen(event.GetPosition());
    wxPoint rect = m_side_tools->ClientToScreen(wxPoint(0, 0));

    if (!m_side_tools->is_in_interval()) {
        wxPoint pos = m_side_tools->ClientToScreen(wxPoint(0, 0));
        pos.y += m_side_tools->GetRect().height;
        m_mobjectlist_popup.Move(pos);

#ifdef __linux__
        m_mobjectlist_popup.SetSize(wxSize(m_side_tools->GetSize().x, -1));
        m_mobjectlist_popup.SetMaxSize(wxSize(m_side_tools->GetSize().x, -1));
        m_mobjectlist_popup.SetMinSize(wxSize(m_side_tools->GetSize().x, -1));
#endif

        m_mobjectlist_popup.Popup();
    }
}

void CalibrationPanel::set_default()
{
    obj = nullptr;
    last_conn_type = "undefined";
}

void CalibrationPanel::msw_rescale()
{
    for (int i = 0; i < (int)CALI_MODE_COUNT; i++) {
        m_cali_panels[i]->msw_rescale();
    }
    if (m_contour_panel)
        static_cast<ContourCompensationPanel*>(m_contour_panel)->rescale();
    if (m_xy_shrinkage_panel)
        static_cast<XYShrinkagePanel*>(m_xy_shrinkage_panel)->rescale();
}

void CalibrationPanel::show_xy_shrinkage()
{
    const int page = m_tabpanel->FindPage(m_xy_shrinkage_panel);
    if (page != wxNOT_FOUND)
        m_tabpanel->SetSelection(page);
}

void CalibrationPanel::on_sys_color_changed()
{
    for (int i = 0; i < (int)CALI_MODE_COUNT; i++) {
        m_cali_panels[i]->on_sys_color_changed();
    }
    if (m_contour_panel) {
        wxGetApp().UpdateDarkUI(m_contour_panel);
        m_contour_panel->Refresh();
    }
    if (m_xy_shrinkage_panel) {
        wxGetApp().UpdateDarkUI(m_xy_shrinkage_panel);
        m_xy_shrinkage_panel->Refresh();
    }
}

CalibrationPanel::~CalibrationPanel() {
    m_side_tools->get_panel()->Disconnect(wxEVT_LEFT_DOWN, wxMouseEventHandler(CalibrationPanel::on_printer_clicked), NULL, this);
    if (m_refresh_timer)
        m_refresh_timer->Stop();
    delete m_refresh_timer;
}

}}
