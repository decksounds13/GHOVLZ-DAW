#pragma once
#include "host/PluginHost.h"

inline std::shared_ptr<ghovlz::PluginHost> fixtureHost() {
    auto host=std::make_shared<ghovlz::PluginHost>();
    host->setScannerExecutable(GHOVLZ_TEST_SCANNER);
    return host;
}
