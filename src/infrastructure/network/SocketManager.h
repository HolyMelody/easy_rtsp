#pragma once

#include "common/Types.h"

#include <string>
#include <vector>

namespace nccs {

class SocketManager {
public:
    bool SelectInterface(const std::string& interfaceName);
    [[nodiscard]] const std::string& ActiveInterface() const;
    NetworkInterfaceList GetAvailableInterfaces() const;

private:
    std::string m_activeInterface{};
};

}  // namespace nccs

