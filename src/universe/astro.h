#pragma once
// Astronomical constants and unit helpers (SI: meters, kilograms, seconds).
namespace se {

constexpr double G          = 6.67430e-11;     // gravitational constant
constexpr double AU         = 1.495978707e11;  // astronomical unit (m)
constexpr double LY         = 9.4607304725808e15; // light-year (m)
constexpr double PARSEC     = 3.0856775814913673e16;
constexpr double SOLAR_MASS = 1.98892e30;      // kg
constexpr double SOLAR_RADIUS = 6.957e8;       // m
constexpr double EARTH_MASS = 5.9722e24;       // kg
constexpr double EARTH_RADIUS = 6.371e6;       // m
constexpr double SECONDS_PER_DAY = 86400.0;
constexpr double SECONDS_PER_YEAR = 3.15576e7;

} // namespace se
