#include "Vessel/Resources.h"

namespace vessel {

namespace {

const std::array<ResourceInfo, kResourceCount> kResources = {{
    {"RP1", "RP-1 kerosene", 820.0, FlowMode::StackCrossfeed, false},
    {"LOX", "Liquid oxygen", 1141.0, FlowMode::StackCrossfeed, false},
    {"LH2", "Liquid hydrogen", 70.85, FlowMode::StackCrossfeed, false},
    {"LCH4", "Liquid methane", 422.6, FlowMode::StackCrossfeed, false},
    {"NTO", "Nitrogen tetroxide", 1443.0, FlowMode::StackCrossfeed, false},
    {"UDMH", "UDMH", 791.0, FlowMode::StackCrossfeed, false},
    {"Hydrazine", "Hydrazine", 1004.0, FlowMode::StackCrossfeed, false},
    {"SolidFuel", "Solid propellant", 1800.0, FlowMode::NoFlow, false},
    {"ElectricCharge", "Electric charge", 0.0, FlowMode::StackCrossfeed, true},
    {"Ablator", "Ablator", 270.0, FlowMode::NoFlow, false},
}};

}  // namespace

const ResourceInfo& GetResource(Resource resource) {
    return kResources[static_cast<size_t>(resource)];
}

std::optional<Resource> FindResource(std::string_view id) {
    for (int i = 0; i < kResourceCount; ++i) {
        if (id == kResources[i].id) {
            return static_cast<Resource>(i);
        }
    }
    return std::nullopt;
}

}  // namespace vessel
