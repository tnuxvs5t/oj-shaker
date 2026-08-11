#pragma once

namespace api {

inline int leaf() { return 4; }

inline int used() { return leaf(); }

inline int dead_extension() {
    __int128 value = 9;
    return static_cast<int>(value);
}

} // namespace api
