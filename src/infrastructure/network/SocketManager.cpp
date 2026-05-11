#include "infrastructure/network/SocketManager.h"

#include <iostream>

#ifdef _WIN32
#include <winsock2.h>
#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#else
#include <ifaddrs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#endif

namespace nccs {

bool SocketManager::SelectInterface(const std::string& interfaceName) {
    if (interfaceName.empty()) {
        return false;
    }
    m_activeInterface = interfaceName;
    std::cout << "Active interface set to: " << m_activeInterface << '\n';
    return true;
}

const std::string& SocketManager::ActiveInterface() const {
    return m_activeInterface;
}

NetworkInterfaceList SocketManager::GetAvailableInterfaces() const {
    NetworkInterfaceList interfaces;
    
#ifdef _WIN32
    PIP_ADAPTER_INFO adapterInfo = nullptr;
    ULONG bufferSize = 0;
    DWORD result = GetAdaptersInfo(adapterInfo, &bufferSize);
    
    if (result == ERROR_BUFFER_OVERFLOW) {
        adapterInfo = (PIP_ADAPTER_INFO)malloc(bufferSize);
        result = GetAdaptersInfo(adapterInfo, &bufferSize);
        
        if (result == NO_ERROR) {
            PIP_ADAPTER_INFO adapter = adapterInfo;
            while (adapter) {
                NetworkInterface iface;
                iface.name = adapter->Description;
                iface.ipAddress = adapter->IpAddressList.IpAddress.String;
                interfaces.push_back(iface);
                adapter = adapter->Next;
            }
        }
        
        free(adapterInfo);
    }
    
    // If no interfaces found, add default
    if (interfaces.empty()) {
        NetworkInterface defaultIf;
        defaultIf.name = "Ethernet";
        defaultIf.ipAddress = "192.168.2.223";
        interfaces.push_back(defaultIf);
    }
#else
    struct ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) == 0) {
        for (struct ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
            if (ifa->ifa_addr && ifa->ifa_addr->sa_family == AF_INET) {
                NetworkInterface iface;
                iface.name = ifa->ifa_name;
                struct sockaddr_in* sin = (struct sockaddr_in*)ifa->ifa_addr;
                iface.ipAddress = inet_ntoa(sin->sin_addr);
                interfaces.push_back(iface);
            }
        }
        freeifaddrs(ifaddr);
    }
    
    // If no interfaces found, add default
    if (interfaces.empty()) {
        NetworkInterface defaultIf;
        defaultIf.name = "eth0";
        defaultIf.ipAddress = "192.168.2.223";
        interfaces.push_back(defaultIf);
    }
#endif
    
    return interfaces;
}

}  // namespace nccs

