// SPDX-License-Identifier: MPL-2.0
/* The catalogue edition: this application only reads. No request that
 * writes, switches an output, runs a routine or opens a session is in this
 * program (src/controls.cpp is not compiled), its package asks for the
 * `read` class alone, and the pages and keys that asked for them are gone. */
#include "data.hpp"

namespace track {

void DiagSource::lights_run(int) { lights_state_ = kLightsNotAllowed; }

void DiagSource::flap_run(int) { flap_state_ = kFlapNotAllowed; }

}  // namespace track
