#pragma once
#include <stdbool.h>
#include <stddef.h>

// runs dragonfruit-conf2wren on from (an old .conf) and writes
// ~/.config/dragonfruit/config.wren, its path in out. false when it could not
bool config_convert_to_wren(const char *from, char *out, size_t size);
