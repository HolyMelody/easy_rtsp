#pragma once

#include <string>
#include <vector>

namespace nccs {

struct NetworkInterface {
    std::string name;
    std::string ipAddress;
};

using NetworkInterfaceList = std::vector<NetworkInterface>;

} // namespace nccs
