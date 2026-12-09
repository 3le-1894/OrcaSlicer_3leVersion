#ifndef slic3r_GUI_CustomPlateDialog_hpp_
#define slic3r_GUI_CustomPlateDialog_hpp_
#include "libslic3r/CustomPlate.hpp"
#include "I18N.hpp"
#include <nlohmann/json.hpp>
#include <wx/dialog.h>
#include <wx/grid.h>
#include <wx/listbox.h>
#include <wx/textdlg.h>
#include <wx/textctrl.h>
#include <wx/stattext.h>
#include <wx/sizer.h>
#include <wx/button.h>
#include <wx/msgdlg.h>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>

namespace Slic3r::GUI {
// Work on a private copy until OK. Stored IDs never depend on row order or display names.
class CustomPlateDialog final : public wxDialog {
    std::vector<CustomPlate> m_plates;
    wxListBox *m_list;
    wxTextCtrl *m_name;
    wxGrid *m_grid;
    int m_current = wxNOT_FOUND;

    bool save_current()
    {
        if (m_current == wxNOT_FOUND) return true;
        try {
            m_grid->SaveEditControlValue();
            CustomPlate plate = m_plates.at(m_current);
            plate.name = m_name->GetValue().ToUTF8().data();
            plate.materials.clear();
            for (int i = 0; i < m_grid->GetNumberRows(); ++i) {
                const auto type = custom_plate_material_type(std::string(m_grid->GetCellValue(i, 0).ToUTF8()));
                long first, other;
                double z;
                if (!m_grid->GetCellValue(i, 1).ToLong(&first) || !m_grid->GetCellValue(i, 2).ToLong(&other) ||
                    !m_grid->GetCellValue(i, 3).ToCDouble(&z) || first < 0 || first > 300 || other < 0 || other > 300)
                    throw std::invalid_argument("Enter bed temperatures from 0 to 300 C and a numeric Z adjustment for every material row.");
                if (!plate.materials.emplace(type, CustomPlateMaterial{int(first), int(other), z}).second)
                    throw std::invalid_argument("Each material type may occur only once per plate.");
            }
            auto copy = m_plates;
            copy[m_current] = plate;
            serialize_custom_plates(copy);
            m_plates = std::move(copy);
            m_list->SetString(m_current, wxString::FromUTF8(plate.name));
            return true;
        } catch (const std::exception &e) {
            wxMessageBox(wxString::FromUTF8(e.what()), _L("Custom build plate types"), wxOK | wxICON_ERROR, this);
            return false;
        }
    }
    void load_current(int index)
    {
        m_current = index;
        m_name->Enable(index != wxNOT_FOUND);
        m_grid->Enable(index != wxNOT_FOUND);
        if (m_grid->GetNumberRows()) m_grid->DeleteRows(0, m_grid->GetNumberRows());
        m_name->SetValue(index == wxNOT_FOUND ? wxString() : wxString::FromUTF8(m_plates[index].name));
        if (index == wxNOT_FOUND) return;
        int i = 0;
        for (const auto &[type, row] : m_plates[index].materials) {
            m_grid->AppendRows();
            m_grid->SetCellValue(i, 0, wxString::FromUTF8(type));
            m_grid->SetCellValue(i, 1, wxString::Format("%d", row.first_layer_temperature));
            m_grid->SetCellValue(i, 2, wxString::Format("%d", row.temperature));
            m_grid->SetCellValue(i++, 3, wxString::FromUTF8(nlohmann::json(row.z_adjustment).dump()));
        }
    }
public:
    CustomPlateDialog(wxWindow *parent, const std::string &profiles)
        : wxDialog(parent, wxID_ANY, _L("Custom build plate types"), wxDefaultPosition, wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER), m_plates(parse_custom_plates(profiles))
    {
        auto *outer = new wxBoxSizer(wxVERTICAL);
        auto *body = new wxBoxSizer(wxHORIZONTAL);
        m_list = new wxListBox(this, wxID_ANY, wxDefaultPosition, wxSize(210, 250));
        body->Add(m_list, 0, wxEXPAND | wxALL, 8);
        auto *right = new wxBoxSizer(wxVERTICAL);
        right->Add(new wxStaticText(this, wxID_ANY, _L("Plate name")), 0, wxBOTTOM, 4);
        m_name = new wxTextCtrl(this, wxID_ANY);
        right->Add(m_name, 0, wxEXPAND | wxBOTTOM, 8);
        m_grid = new wxGrid(this, wxID_ANY, wxDefaultPosition, wxSize(560, 220));
        m_grid->CreateGrid(0, 4);
        m_grid->SetColLabelValue(0, _L("Material type"));
        m_grid->SetColLabelValue(1, _L("First layer (C)"));
        m_grid->SetColLabelValue(2, _L("Other layers (C)"));
        m_grid->SetColLabelValue(3, _L("Z adjustment (mm)"));
        for (int i = 0; i < 4; ++i) m_grid->SetColSize(i, 130);
        right->Add(m_grid, 1, wxEXPAND);
        auto *row_buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *add_row = new wxButton(this, wxID_ANY, _L("Add material"));
        auto *remove_row = new wxButton(this, wxID_ANY, _L("Remove material"));
        row_buttons->Add(add_row, 0, wxALL, 4); row_buttons->Add(remove_row, 0, wxALL, 4);
        right->Add(row_buttons);
        right->Add(new wxStaticText(this, wxID_ANY, _L("Values are shared by material type on this printer. Positive Z prints higher; probe calibration is unchanged.")), 0, wxTOP, 6);
        body->Add(right, 1, wxEXPAND | wxALL, 8);
        outer->Add(body, 1, wxEXPAND);
        auto *plate_buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *add_plate = new wxButton(this, wxID_ANY, _L("Add plate type"));
        auto *remove_plate = new wxButton(this, wxID_ANY, _L("Remove plate type"));
        plate_buttons->Add(add_plate, 0, wxALL, 4); plate_buttons->Add(remove_plate, 0, wxALL, 4);
        outer->Add(plate_buttons, 0, wxLEFT, 4);
        outer->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxALL, 8);
        SetSizerAndFit(outer);
        for (const auto &plate : m_plates) m_list->Append(wxString::FromUTF8(plate.name));
        if (!m_plates.empty()) m_list->SetSelection(0);
        load_current(m_plates.empty() ? wxNOT_FOUND : 0);
        m_list->Bind(wxEVT_LISTBOX, [this](wxCommandEvent &e) {
            if (save_current()) load_current(e.GetSelection());
            else m_list->SetSelection(m_current);
        });
        add_plate->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
            if (!save_current()) return;
            wxTextEntryDialog name(this, _L("Enter a name for this build plate type."), _L("Add plate type"));
            if (name.ShowModal() != wxID_OK) return;
            CustomPlate plate {boost::uuids::to_string(boost::uuids::random_generator()()), std::string(name.GetValue().ToUTF8()), {}};
            auto copy = m_plates; copy.push_back(plate);
            try { serialize_custom_plates(copy); }
            catch (const std::exception &e) { wxMessageBox(wxString::FromUTF8(e.what()), _L("Custom build plate types"), wxOK | wxICON_ERROR, this); return; }
            m_plates = std::move(copy); m_list->Append(wxString::FromUTF8(plate.name));
            m_list->SetSelection(int(m_plates.size()) - 1); load_current(int(m_plates.size()) - 1);
        });
        remove_plate->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
            if (m_current == wxNOT_FOUND) return;
            m_plates.erase(m_plates.begin() + m_current); m_list->Delete(m_current);
            load_current(m_plates.empty() ? wxNOT_FOUND : 0);
            if (!m_plates.empty()) m_list->SetSelection(0);
        });
        add_row->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
            if (m_current == wxNOT_FOUND) return;
            m_grid->AppendRows(); m_grid->SetCellValue(m_grid->GetNumberRows() - 1, 3, "0");
        });
        remove_row->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
            const int row = m_grid->GetGridCursorRow();
            if (row >= 0 && row < m_grid->GetNumberRows()) m_grid->DeleteRows(row);
        });
        Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { if (save_current()) EndModal(wxID_OK); }, wxID_OK);
    }
    std::string profiles() const { return serialize_custom_plates(m_plates); }
};
} // namespace Slic3r::GUI
#endif
