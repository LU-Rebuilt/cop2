#pragma once

#include "../light_samples.h"
#include "cop2/lighting.h"
#include "cop2/visibility.h"
#include <memory>

namespace cop2::gpu {
struct Timings {
    double setup_ms{}, trace_ms{};
    double upload_ms{}, accel_ms{}, dispatch_ms{}, readback_ms{};
};

// Single caller. Device, pipelines and command objects survive across passes.
// Timings describe the last completed pass, excluding session creation.
class Session {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Session();
    ~Session();
    std::string name() const;
    Timings timings() const;
    Mask classify(const lu::brick::Lod& targets, const lu::brick::Lod& blockers,
                  const Settings&, const Visibility&);
    Samples lighting(const lu::brick::Lod&, const Settings&, const Lighting&);
};
}
