#pragma once

#include "mango/config/parse.h"
#include <stdbool.h>

// true for a config that has not been through the select box fix yet
bool migrate_select_pending(const char *config_path);

// rewrites a pending config so canvas_select draws the box its move binds
// drew on empty canvas. returns 1 if files changed and need reading again,
// -1 if they should have but could not be written, 0 if there was nothing
// to do
int migrate_select(const char *config_path, const Config *config);
