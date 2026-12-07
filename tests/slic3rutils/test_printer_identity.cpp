#include <catch2/catch_all.hpp>

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "slic3r/Utils/MoonrakerPrinterAgent.hpp"
#include "plugin_test_utils.hpp"

using namespace Slic3r;

namespace {

class IdentityAgent : public MoonrakerPrinterAgent
{
public:
    IdentityAgent() : MoonrakerPrinterAgent("") {}
    using MoonrakerPrinterAgent::device_info;
    using MoonrakerPrinterAgent::init_device_model;
};

struct IdentityFixture
{
    ScopedDataDir data{"printer-identity"};
    AppConfig config;
    PresetBundle bundle;
    IdentityAgent agent;
    const std::string dev_id = "192.0.2.10:7125";

    IdentityFixture()
    {
        VendorProfile::PrinterModel saved;
        saved.name = "Saved printer";
        saved.model_id = "saved-model";
        VendorProfile::PrinterModel edited;
        edited.name = "Edited printer";
        edited.model_id = "edited-model";
        bundle.vendors["identity-test"].models = {saved, edited};
        bundle.printers.get_edited_preset().config.set_key_value("printer_model", new ConfigOptionString(edited.name));

        agent.device_info.dev_id = dev_id;
        agent.device_info.dev_ip = dev_id;
        agent.device_info.base_url = "https://192.0.2.10:7125";
        agent.device_info.api_key = "synthetic-live-key";
        agent.device_info.dev_name = "Existing hostname";
        agent.device_info.version = "synthetic-version";
        agent.device_info.klippy_state = "ready";
        agent.device_info.use_ssl = true;
    }

    void save(const std::string& type, const std::string& owner = "moonraker")
    {
        BBLocalMachine machine;
        machine.dev_id = dev_id;
        machine.dev_ip = dev_id;
        machine.dev_name = "Saved connection";
        machine.printer_type = type;
        machine.printer_agent_id = owner;
        machine.access_code = "synthetic-saved-key";
        config.update_local_machine(machine);
        config.set_str("access_code", dev_id, "synthetic-legacy-key");
    }

    void resolve(const AppConfig* source)
    {
        const auto machines = config.get_local_machines();
        const auto device = agent.device_info;
        const auto model = bundle.printers.get_edited_preset().config.opt_string("printer_model");
        agent.init_device_model(dev_id, source, bundle);

        CHECK(config.get_local_machines() == machines);
        if (!machines.empty())
            CHECK(config.get("access_code", dev_id) == "synthetic-legacy-key");
        CHECK(bundle.printers.get_edited_preset().config.opt_string("printer_model") == model);
        CHECK(agent.device_info.dev_id == device.dev_id);
        CHECK(agent.device_info.dev_ip == device.dev_ip);
        CHECK(agent.device_info.base_url == device.base_url);
        CHECK(agent.device_info.api_key == device.api_key);
        CHECK(agent.device_info.dev_name == device.dev_name);
        CHECK(agent.device_info.version == device.version);
        CHECK(agent.device_info.klippy_state == device.klippy_state);
        CHECK(agent.device_info.use_ssl == device.use_ssl);
    }
};

} // namespace

TEST_CASE("A saved Moonraker printer keeps its own model while another preset is edited", "[PrinterIdentity][Regression]")
{
    const auto saved = GENERATE(std::string("saved-model"), std::string("Saved printer"), std::string("custom-model"));
    IdentityFixture f;
    f.save(saved);
    f.resolve(&f.config);

    CHECK(f.agent.device_info.model_id == (saved == "custom-model" ? saved : "saved-model"));
    CHECK(f.agent.device_info.model_name == (saved == "custom-model" ? saved : "Saved printer"));
}

TEST_CASE("Moonraker uses the edited preset when no saved entry belongs to its agent", "[PrinterIdentity]")
{
    const auto scenario = GENERATE(std::string("unsaved"), std::string("missing config"),
                                   std::string("other agent"), std::string("legacy empty agent"), std::string("other device"));
    CAPTURE(scenario);
    IdentityFixture f;
    if (scenario != "unsaved")
        f.save("saved-model", scenario == "other agent" ? "bbl" : scenario == "legacy empty agent" ? "" : "moonraker");
    if (scenario == "other device") {
        auto machine = f.config.get_local_machines().at(f.dev_id);
        f.config.erase_local_machine(f.dev_id);
        machine.dev_id = "192.0.2.11:7125";
        f.config.update_local_machine(machine);
    }
    f.resolve(scenario == "missing config" ? nullptr : &f.config);

    CHECK(f.agent.device_info.model_id == "edited-model");
    CHECK(f.agent.device_info.model_name == "Edited printer");
}

TEST_CASE("Saved Moonraker identity survives an absent catalog or model id", "[PrinterIdentity]")
{
    const auto scenario = GENERATE(std::string("catalog missing"), std::string("model id empty"), std::string("saved model empty"));
    CAPTURE(scenario);
    IdentityFixture f;
    f.save(scenario == "saved model empty" ? "" : "Saved printer");
    if (scenario == "catalog missing")
        f.bundle.vendors.clear();
    if (scenario == "model id empty")
        f.bundle.vendors.at("identity-test").models.front().model_id.clear();
    f.resolve(&f.config);

    const std::string expected = scenario == "saved model empty" ? "" : "Saved printer";
    CHECK(f.agent.device_info.model_id == expected);
    CHECK(f.agent.device_info.model_name == expected);
}

TEST_CASE("Resolving a changed saved Moonraker entry replaces stale identity", "[PrinterIdentity]")
{
    IdentityFixture f;
    f.save("saved-model");
    f.resolve(&f.config);
    REQUIRE(f.agent.device_info.model_id == "saved-model");

    f.save("custom-model");
    f.resolve(&f.config);
    CHECK(f.agent.device_info.model_id == "custom-model");
    CHECK(f.agent.device_info.model_name == "custom-model");

    f.config.erase_local_machine(f.dev_id);
    f.resolve(&f.config);
    CHECK(f.agent.device_info.model_id == "edited-model");
    CHECK(f.agent.device_info.model_name == "Edited printer");
}
