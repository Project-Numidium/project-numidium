#ifndef NUMIDIUM_COMPONENTS_FX_UNIFORMS_HPP
#define NUMIDIUM_COMPONENTS_FX_UNIFORMS_HPP

#include <components/std140/ubo.hpp>

namespace Fx
{
    // Preserve the uniform declarations accepted by existing postprocessing techniques.
    namespace Uniforms
    {
        inline constexpr int sPointLightSlots = 40 * 3;

        struct ProjectionMatrix : Std140::Mat4
        {
            static constexpr std::string_view sName = "projectionMatrix";
        };

        struct InvProjectionMatrix : Std140::Mat4
        {
            static constexpr std::string_view sName = "invProjectionMatrix";
        };

        struct ViewMatrix : Std140::Mat4
        {
            static constexpr std::string_view sName = "viewMatrix";
        };

        struct PrevViewMatrix : Std140::Mat4
        {
            static constexpr std::string_view sName = "prevViewMatrix";
        };

        struct InvViewMatrix : Std140::Mat4
        {
            static constexpr std::string_view sName = "invViewMatrix";
        };

        struct EyePos : Std140::Vec4
        {
            static constexpr std::string_view sName = "eyePos";
        };

        struct EyeVec : Std140::Vec4
        {
            static constexpr std::string_view sName = "eyeVec";
        };

        struct AmbientColor : Std140::Vec4
        {
            static constexpr std::string_view sName = "ambientColor";
        };

        struct SkyColor : Std140::Vec4
        {
            static constexpr std::string_view sName = "skyColor";
        };

        struct FogColor : Std140::Vec4
        {
            static constexpr std::string_view sName = "fogColor";
        };

        struct SunColor : Std140::Vec4
        {
            static constexpr std::string_view sName = "sunColor";
        };

        struct SunPos : Std140::Vec4
        {
            static constexpr std::string_view sName = "sunPos";
        };

        struct SunVec : Std140::Vec4
        {
            static constexpr std::string_view sName = "sunVec";
        };

        struct Resolution : Std140::Vec2
        {
            static constexpr std::string_view sName = "resolution";
        };

        struct RcpResolution : Std140::Vec2
        {
            static constexpr std::string_view sName = "rcpResolution";
        };

        struct FogNear : Std140::Float
        {
            static constexpr std::string_view sName = "fogNear";
        };

        struct FogFar : Std140::Float
        {
            static constexpr std::string_view sName = "fogFar";
        };

        struct Near : Std140::Float
        {
            static constexpr std::string_view sName = "near";
        };

        struct Far : Std140::Float
        {
            static constexpr std::string_view sName = "far";
        };

        struct Fov : Std140::Float
        {
            static constexpr std::string_view sName = "fov";
        };

        struct GameHour : Std140::Float
        {
            static constexpr std::string_view sName = "gameHour";
        };

        struct SunVis : Std140::Float
        {
            static constexpr std::string_view sName = "sunVis";
        };

        struct WaterHeight : Std140::Float
        {
            static constexpr std::string_view sName = "waterHeight";
        };

        struct IsWaterEnabled : Std140::Bool
        {
            static constexpr std::string_view sName = "isWaterEnabled";
        };

        struct SimulationTime : Std140::Float
        {
            static constexpr std::string_view sName = "simulationTime";
        };

        struct DeltaSimulationTime : Std140::Float
        {
            static constexpr std::string_view sName = "deltaSimulationTime";
        };

        struct FrameNumber : Std140::Int
        {
            static constexpr std::string_view sName = "frameNumber";
        };

        struct WindSpeed : Std140::Float
        {
            static constexpr std::string_view sName = "windSpeed";
        };

        struct WeatherTransition : Std140::Float
        {
            static constexpr std::string_view sName = "weatherTransition";
        };

        struct WeatherID : Std140::Int
        {
            static constexpr std::string_view sName = "weatherID";
        };

        struct NextWeatherID : Std140::Int
        {
            static constexpr std::string_view sName = "nextWeatherID";
        };

        struct IsUnderwater : Std140::Bool
        {
            static constexpr std::string_view sName = "isUnderwater";
        };

        struct IsInterior : Std140::Bool
        {
            static constexpr std::string_view sName = "isInterior";
        };

        using UniformData = Std140::UBO<ProjectionMatrix, InvProjectionMatrix, ViewMatrix, PrevViewMatrix,
            InvViewMatrix, EyePos, EyeVec, FogColor, AmbientColor, SkyColor, SunColor, SunPos, SunVec, Resolution,
            RcpResolution, FogNear, FogFar, Near, Far, Fov, GameHour, SunVis, WaterHeight, IsWaterEnabled,
            SimulationTime, DeltaSimulationTime, FrameNumber, WindSpeed, WeatherTransition, WeatherID, NextWeatherID,
            IsUnderwater, IsInterior>;

        inline const std::string& definition()
        {
            static const auto value = UniformData::getDefinition("_numidium_data");
            return value;
        }
    }
}

#endif
