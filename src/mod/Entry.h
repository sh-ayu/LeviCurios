#pragma once

#include "ll/api/mod/NativeMod.h"

namespace levicurios {

class LeviCuriosMod {
public:
    static LeviCuriosMod& getInstance();

    LeviCuriosMod() : mSelf(*ll::mod::NativeMod::current()) {}

    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }

    bool load();
    bool enable();
    bool disable();

private:
    ll::mod::NativeMod& mSelf;
};

} // namespace levicurios
