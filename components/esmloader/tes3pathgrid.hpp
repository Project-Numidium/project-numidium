#pragma once

#include <components/esm3/loadpgrd.hpp>
#include <components/navigation/pathnetwork.hpp>

namespace EsmLoader
{
    inline std::shared_ptr<const Navigation::PathNetwork> convertPathgrid(const ESM::Pathgrid& source)
    {
        auto network = std::make_shared<Navigation::PathNetwork>();
        network->mPoints.reserve(source.mPoints.size());
        for (const auto& point : source.mPoints)
            network->mPoints.emplace_back(static_cast<float>(point.mX), static_cast<float>(point.mY), static_cast<float>(point.mZ));
        network->mEdges.reserve(source.mEdges.size());
        for (const auto& edge : source.mEdges)
            network->mEdges.emplace_back(edge.mV0, edge.mV1);
        return network;
    }
}
