// SPDX-License-Identifier: GPL-3.0-only
// The two web pages, as HTML. Neither ever contains the Wi-Fi password or the Météo-France key.
#pragma once

#include <string>
#include <vector>

#include "settings.h"

std::string statusPage(const Settings& settings);

// `message` is shown at the top, for example what is wrong in the form.
std::string setupPage(const Settings& settings, const std::vector<std::string>& networks,
                      const char* message);

// A page with just a message.
std::string messagePage(const char* message);
