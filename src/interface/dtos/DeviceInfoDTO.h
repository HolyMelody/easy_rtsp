#pragma once

#include <string>
#include <vector>

namespace nccs {

struct DeviceInfo {
    std::string id;
    std::string name;
    std::string ip;
    std::string mac;
};

using DeviceList = std::vector<DeviceInfo>;

} // namespace nccs
