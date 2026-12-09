#pragma once

#include "mango/config/parse.h"
#include <stdbool.h>

// the parser reports where each border key definition sits
void migrate_borders_forget(void);
void migrate_borders_note(int key, const char *path, int line);

// which fixes a config has not been through yet
bool migrate_borders_pending(const char *config_path);
bool migrate_placement_pending(const char *config_path);

// rewrites a pending config for borders and the renamed placement mode.
// config is it read the old way
// returns 1 if files changed and need reading again, -1 if they should have
// but could not be written, 0 if there was nothing to do
int migrate_borders(const char *config_path, const Config *config);

// whole file in and out, for the one time config fixes
char *migrate_slurp(const char *path, size_t *len);
bool migrate_spill(const char *path, const char *data, size_t len);
