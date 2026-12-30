// SPDX-License-Identifier: GPL-3.0-only
// What survives a power cut. Stored in flash, not encrypted.
#pragma once

#include <ctime>
#include <string>

#include "settings.h"

namespace storage {

// False if there are no usable settings.
bool loadSettings(Settings& settings);
bool saveSettings(const Settings& settings);

// Password of the setup network. Created at random the first time.
std::string setupPassword();

time_t loadLastSent();
bool saveLastSent(time_t planned);

}  // namespace storage
