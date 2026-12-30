// The public half of the key that update files are signed with, as tools/make_key.sh writes it: 04, X, Y. The
// private half stays with whoever signs and never goes in the repository. All zeros: no updates over Bluetooth.
#pragma once
#include <cstdint>

namespace puckbox {

inline constexpr uint8_t UPDATE_KEY[65] = {};

} // namespace puckbox
