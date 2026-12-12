#include "core/settings/config_migrator.h"

namespace lume::settings {

SettingsSnapshot ConfigMigrator::Migrate(SettingsSnapshot value) {
    if (value.schemaVersion == 0) value.schemaVersion = 1;
    if (!clock::ValidStyle(value.clock.style)) {
        value.clock.style = "welfare";
    }
    const auto defaults = clock::DefaultProfiles();
    for (std::size_t i = 0; i < value.clock.profiles.size(); ++i) {
        if (!clock::ValidAppearance(value.clock.profiles[i])) value.clock.profiles[i] = defaults[i];
        if (!clock::ValidMaterial(static_cast<clock::Style>(i), value.clock.profiles[i].material))
            value.clock.profiles[i].material = defaults[i].material;
    }
    for (auto& widget : value.widgets) {
        if (widget.width < 1) widget.width = 320;
        if (widget.height < 1) widget.height = 152;
    }
    value.schemaVersion = kCurrentSchemaVersion;
    return value;
}

}  // namespace lume::settings
