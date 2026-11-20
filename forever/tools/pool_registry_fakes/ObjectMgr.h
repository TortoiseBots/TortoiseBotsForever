// The name check ForeverCore's ObjectMgr carries and the WL0 compat header calls; the pool itself only needs it to compile.
#pragma once

#include <string>

enum LocaleConstant : int
{
    LOCALE_enUS = 0,
};

enum CharNameResult : int
{
    CHAR_NAME_SUCCESS = 0,
    CHAR_NAME_FAILURE = 1,
};

class ObjectMgr
{
public:
    static int CheckPlayerName(std::string const& /*name*/, LocaleConstant /*locale*/, bool /*create*/) { return CHAR_NAME_SUCCESS; }
};
