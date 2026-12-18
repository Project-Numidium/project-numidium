#include "session.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <arpa/inet.h>
#include <net/if.h>
#endif

#include "endpoint.hpp"

#include <set>

namespace Network
{
    bool validAddress(const std::string& host, bool listen)
    {
        try
        {
            parseEndpoint(host, 0, listen);
            return true;
        }
        catch (const std::invalid_argument&)
        {
            return false;
        }
    }

    std::vector<std::string> listenAddresses()
    {
        std::set<std::string> addresses;
        const auto add = [&](const sockaddr* address) {
            if (!address)
                return;
            char text[INET6_ADDRSTRLEN];
            if (address->sa_family == AF_INET)
            {
                const auto& ip = reinterpret_cast<const sockaddr_in*>(address)->sin_addr;
                if ((ntohl(ip.s_addr) >> 24) != 127 && ip.s_addr && inet_ntop(AF_INET, &ip, text, sizeof(text)))
                    addresses.insert(text);
            }
            else if (address->sa_family == AF_INET6)
            {
                const auto& ip = reinterpret_cast<const sockaddr_in6*>(address)->sin6_addr;
                if (!IN6_IS_ADDR_LOOPBACK(&ip) && !IN6_IS_ADDR_LINKLOCAL(&ip) && !IN6_IS_ADDR_UNSPECIFIED(&ip)
                    && inet_ntop(AF_INET6, &ip, text, sizeof(text)))
                    addresses.insert(text);
            }
        };
#ifdef _WIN32
        ULONG size = 16384;
        std::vector<unsigned char> bytes(size);
        auto* first = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(bytes.data());
        auto result = GetAdaptersAddresses(AF_UNSPEC, 0, nullptr, first, &size);
        if (result == ERROR_BUFFER_OVERFLOW)
        {
            bytes.resize(size);
            first = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(bytes.data());
            result = GetAdaptersAddresses(AF_UNSPEC, 0, nullptr, first, &size);
        }
        if (result == NO_ERROR)
            for (auto* adapter = first; adapter; adapter = adapter->Next)
                if (adapter->OperStatus == IfOperStatusUp)
                    for (auto* row = adapter->FirstUnicastAddress; row; row = row->Next)
                        add(row->Address.lpSockaddr);
#else
        ifaddrs* first = nullptr;
        if (getifaddrs(&first) == 0)
        {
            std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> guard(first, freeifaddrs);
            for (auto* row = first; row; row = row->ifa_next)
                if (row->ifa_flags & IFF_UP)
                    add(row->ifa_addr);
        }
#endif
        return { addresses.begin(), addresses.end() };
    }
}
