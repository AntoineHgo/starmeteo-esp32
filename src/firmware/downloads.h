// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "settings.h"

// Each one puts what it downloads in `state`. Returns false, and keeps the previous data, if it fails.
// Takes a few seconds, or up to about a minute if the server does not answer.
bool downloadForecast(const Settings& settings);
bool downloadAlerts(const Settings& settings);
