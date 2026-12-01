// VesselCore: propellants and other resources. Amounts are always kilograms.
#pragma once

#include "Vessel/VesselApi.h"

#include <array>
#include <optional>
#include <string_view>

namespace vessel {

enum class Resource : int {
    RP1 = 0,         // kerosene
    LOX,             // liquid oxygen
    LH2,             // liquid hydrogen
    LCH4,            // liquid methane
    NTO,             // nitrogen tetroxide
    UDMH,            // unsymmetrical dimethylhydrazine
    Hydrazine,       // monopropellant
    SolidFuel,       // cast solid propellant (stays in its motor)
    ElectricCharge,  // massless
    Ablator,         // heat-shield material
    Count
};

inline constexpr int kResourceCount = static_cast<int>(Resource::Count);

enum class FlowMode : int {
    StackCrossfeed,  // flows between connected parts, blocked by decouplers
    NoFlow,          // only usable by the part that holds it (solid motors)
};

struct ResourceInfo {
    const char* id;       // JSON key, e.g. "LOX"
    const char* name;
    double density;       // kg/m^3 (for sizing procedural tanks)
    FlowMode flow;
    bool massless;
};

using ResourceAmounts = std::array<double, kResourceCount>;  // kg per resource

VESSELCORE_API const ResourceInfo& GetResource(Resource resource);
VESSELCORE_API std::optional<Resource> FindResource(std::string_view id);

inline double TotalMass(const ResourceAmounts& amounts) {
    double total = 0.0;
    for (int i = 0; i < kResourceCount; ++i) {
        if (!GetResource(static_cast<Resource>(i)).massless) {
            total += amounts[i];
        }
    }
    return total;
}

}  // namespace vessel
