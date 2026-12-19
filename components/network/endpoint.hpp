#ifndef NUMIDIUM_NETWORK_ENDPOINT_H
#define NUMIDIUM_NETWORK_ENDPOINT_H

#include <cstdint>
#include <stdexcept>
#include <string>
#include <steam/steamnetworkingsockets.h>

namespace Network
{
    inline SteamNetworkingIPAddr parseEndpoint(const std::string& host, std::uint16_t port, bool listen)
    {
        SteamNetworkingIPAddr address;
        if (host == "localhost")
            address.SetIPv4(0x7f000001, port);
        else
        {
            // The port is always supplied separately. Reject host:port and embedded NULs.
            if (host.empty() || host.size() >= SteamNetworkingIPAddr::k_cchMaxString
                || host.find_first_not_of("0123456789abcdefABCDEF.:") != std::string::npos
                || (host.find(':') != std::string::npos && host.find(':') == host.rfind(':'))
                || !address.ParseString(host.c_str()) || address.m_port != 0)
                throw std::invalid_argument("Expected an IPv4 or IPv6 address without a port");
            address.m_port = port;
        }
        if (!listen && (address.IsIPv6AllZeros() || (address.IsIPv4() && address.GetIPv4() == 0)))
            throw std::invalid_argument("Specify a destination address to join");
        return address;
    }
}

#endif
