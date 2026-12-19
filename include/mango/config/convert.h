#pragma once
#include <stdbool.h>
#include <stddef.h>

// runs dragonfruit-conf2wren on from (an old .conf or .toml) and writes
// ~/.config/dragonfruit/config.wren, its path in out. false when it could
// not, or when an earlier config.wren.failed is there
bool config_convert_to_wren(const char *from, char *out, size_t size);
// the written config.wren did not parse: renamed to config.wren.failed, the
// message for the user in note (shown by the next parse)
void config_convert_failed(const char *wren, const char *from, char *note,
						   size_t size);
