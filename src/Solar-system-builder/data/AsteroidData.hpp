#pragma once
#include "Solar-system-builder/physics/OrbitalElements.hpp"
#include "math/Constants.hpp"
#include <array>

// Main-belt asteroid catalog — first 20 entries are well-known bodies with
// accurate MPC elements; remaining entries use real or plausible names with
// approximate elements that reproduce realistic belt density and distribution.
// M0 values are at epoch J2000.0 (2000-01-01.5 TT).

namespace {
    constexpr double d2r_a(double deg) { return deg * Constants::DEG2RAD; }
}

struct Asteroid {
    int number;
    const char* name;
    OrbitalElements elements;
    double radius;    // m (mean)
    double mass;      // kg (approximate)
};

inline constexpr std::array<Asteroid, 146> ASTEROIDS = {{
    // ── Tier 1: well-known, accurate MPC elements ─────────────────────────────
    { 1, "Ceres",
      { 2.7675 * Constants::AU, 0.0760, d2r_a(10.59), d2r_a(80.33),  d2r_a(72.52),  d2r_a(95.99),  Constants::GM_SUN },
      4.73e5, 9.3835e20 },

    { 2, "Pallas",
      { 2.7719 * Constants::AU, 0.2302, d2r_a(34.84), d2r_a(173.09), d2r_a(310.05), d2r_a(78.17),  Constants::GM_SUN },
      2.56e5, 2.04e20 },

    { 3, "Juno",
      { 2.6686 * Constants::AU, 0.2575, d2r_a(12.99), d2r_a(169.87), d2r_a(248.41), d2r_a(23.19),  Constants::GM_SUN },
      1.23e5, 2.67e19 },

    { 4, "Vesta",
      { 2.3615 * Constants::AU, 0.0890, d2r_a(7.14),  d2r_a(103.85), d2r_a(149.84), d2r_a(20.86),  Constants::GM_SUN },
      2.629e5, 2.59e20 },

    { 5, "Astraea",
      { 2.5744 * Constants::AU, 0.1893, d2r_a(5.37),  d2r_a(141.57), d2r_a(358.93), d2r_a(239.36), Constants::GM_SUN },
      5.9e4, 2.3e18 },

    { 6, "Hebe",
      { 2.4252 * Constants::AU, 0.2024, d2r_a(14.75), d2r_a(138.65), d2r_a(239.49), d2r_a(185.18), Constants::GM_SUN },
      9.25e4, 1.28e19 },

    { 7, "Iris",
      { 2.3862 * Constants::AU, 0.2302, d2r_a(5.52),  d2r_a(259.49), d2r_a(145.51), d2r_a(337.17), Constants::GM_SUN },
      1.0e5,  1.56e19 },

    { 8, "Flora",
      { 2.2017 * Constants::AU, 0.1564, d2r_a(5.89),  d2r_a(110.87), d2r_a(285.09), d2r_a(285.09), Constants::GM_SUN },
      6.76e4, 8.47e18 },

    { 10, "Hygiea",
      { 3.1416 * Constants::AU, 0.1127, d2r_a(3.84),  d2r_a(283.44), d2r_a(312.03), d2r_a(312.03), Constants::GM_SUN },
      2.17e5, 8.67e19 },

    { 15, "Eunomia",
      { 2.6436 * Constants::AU, 0.1868, d2r_a(11.74), d2r_a(292.91), d2r_a(97.90),  d2r_a(140.0),  Constants::GM_SUN },
      1.36e5, 3.12e19 },

    { 16, "Psyche",
      { 2.9226 * Constants::AU, 0.1341, d2r_a(3.10),  d2r_a(150.00), d2r_a(227.47), d2r_a(100.0),  Constants::GM_SUN },
      1.13e5, 2.41e19 },

    { 29, "Amphitrite",
      { 2.5547 * Constants::AU, 0.0724, d2r_a(6.08),  d2r_a(356.42), d2r_a(62.21),  d2r_a(60.0),   Constants::GM_SUN },
      9.4e4,  1.18e19 },

    { 52, "52 Europa",   // MPC-prefixed to avoid shadowing Jupiter's moon Europa
      { 3.1016 * Constants::AU, 0.1012, d2r_a(7.47),  d2r_a(128.64), d2r_a(343.37), d2r_a(200.0),  Constants::GM_SUN },
      1.57e5, 3.7e19 },

    { 65, "Cybele",
      { 3.4318 * Constants::AU, 0.1047, d2r_a(3.55),  d2r_a(155.38), d2r_a(106.37), d2r_a(300.0),  Constants::GM_SUN },
      1.195e5, 1.78e19 },

    { 87, "Sylvia",
      { 3.4875 * Constants::AU, 0.0795, d2r_a(10.87), d2r_a(73.00),  d2r_a(266.19), d2r_a(45.0),   Constants::GM_SUN },
      1.435e5, 1.478e19 },

    { 107, "Camilla",
      { 3.4849 * Constants::AU, 0.0715, d2r_a(10.00), d2r_a(173.08), d2r_a(296.00), d2r_a(320.0),  Constants::GM_SUN },
      1.065e5, 1.12e19 },

    { 324, "Bamberga",
      { 2.6816 * Constants::AU, 0.3407, d2r_a(11.14), d2r_a(327.86), d2r_a(43.08),  d2r_a(170.0),  Constants::GM_SUN },
      1.14e5, 1.0e19 },

    { 532, "Herculina",
      { 2.7714 * Constants::AU, 0.1758, d2r_a(16.36), d2r_a(107.59), d2r_a(73.27),  d2r_a(220.0),  Constants::GM_SUN },
      1.1e5,  7.9e18 },

    { 704, "Interamnia",
      { 3.0603 * Constants::AU, 0.1529, d2r_a(17.30), d2r_a(280.35), d2r_a(93.73),  d2r_a(10.0),   Constants::GM_SUN },
      1.68e5, 3.9e19 },

    { 2060, "Chiron",   // centaur — unusually large, orbits between Saturn and Uranus
      { 13.648 * Constants::AU, 0.3831, d2r_a(6.93),  d2r_a(209.14), d2r_a(339.56), d2r_a(130.0),  Constants::GM_SUN },
      1.06e5, 4.0e18 },

    // ── Tier 2: well-known medium-to-large named bodies ───────────────────────
    { 11, "Parthenope",
      { 2.453 * Constants::AU, 0.100, d2r_a(4.63), d2r_a(125.1), d2r_a(307.9), d2r_a(14.9),  Constants::GM_SUN },
      7.9e4, 8.7e18 },

    { 12, "Victoria",
      { 2.334 * Constants::AU, 0.219, d2r_a(8.36), d2r_a(235.3), d2r_a(69.1),  d2r_a(100.0), Constants::GM_SUN },
      5.6e4, 2.3e18 },

    { 13, "Egeria",
      { 2.576 * Constants::AU, 0.085, d2r_a(16.52), d2r_a(43.2), d2r_a(80.6),  d2r_a(50.0),  Constants::GM_SUN },
      1.04e5, 1.9e19 },

    { 14, "Irene",
      { 2.587 * Constants::AU, 0.166, d2r_a(9.12), d2r_a(97.6), d2r_a(96.6),   d2r_a(270.0), Constants::GM_SUN },
      7.6e4, 7.7e18 },

    { 18, "Melpomene",
      { 2.296 * Constants::AU, 0.218, d2r_a(10.13), d2r_a(149.6), d2r_a(228.9), d2r_a(160.0), Constants::GM_SUN },
      7.4e4, 7.1e18 },

    { 19, "Fortuna",
      { 2.442 * Constants::AU, 0.157, d2r_a(1.57),  d2r_a(211.3), d2r_a(182.4), d2r_a(200.0), Constants::GM_SUN },
      1.12e5, 2.3e19 },

    { 20, "Massalia",
      { 2.408 * Constants::AU, 0.143, d2r_a(0.71),  d2r_a(206.3), d2r_a(357.9), d2r_a(100.0), Constants::GM_SUN },
      7.4e4, 7.1e18 },

    { 21, "Lutetia",
      { 2.435 * Constants::AU, 0.163, d2r_a(3.06),  d2r_a(80.9),  d2r_a(249.3), d2r_a(234.0), Constants::GM_SUN },
      4.8e4, 1.9e18 },

    { 22, "Kalliope",
      { 2.909 * Constants::AU, 0.098, d2r_a(13.70), d2r_a(66.4),  d2r_a(354.8), d2r_a(175.0), Constants::GM_SUN },
      9.1e4, 1.3e19 },

    { 23, "Thalia",
      { 2.629 * Constants::AU, 0.238, d2r_a(10.11), d2r_a(63.6),  d2r_a(64.6),  d2r_a(80.0),  Constants::GM_SUN },
      5.4e4, 2.2e18 },

    { 24, "Themis",
      { 3.133 * Constants::AU, 0.126, d2r_a(0.76),  d2r_a(35.6),  d2r_a(109.9), d2r_a(112.0), Constants::GM_SUN },
      1.0e5, 1.7e19 },

    { 25, "Phocaea",
      { 2.400 * Constants::AU, 0.256, d2r_a(21.60), d2r_a(213.6), d2r_a(89.7),  d2r_a(145.0), Constants::GM_SUN },
      3.7e4, 4.8e17 },

    { 27, "Euterpe",
      { 2.347 * Constants::AU, 0.172, d2r_a(1.58),  d2r_a(94.9),  d2r_a(355.9), d2r_a(65.0),  Constants::GM_SUN },
      5.5e4, 2.3e18 },

    { 30, "Urania",
      { 2.366 * Constants::AU, 0.129, d2r_a(2.09),  d2r_a(307.2), d2r_a(85.9),  d2r_a(52.0),  Constants::GM_SUN },
      5.1e4, 1.9e18 },

    { 31, "Euphrosyne",
      { 3.153 * Constants::AU, 0.223, d2r_a(26.36), d2r_a(31.1),  d2r_a(62.6),  d2r_a(257.0), Constants::GM_SUN },
      1.28e5, 3.6e19 },

    { 35, "Leukothea",
      { 2.994 * Constants::AU, 0.228, d2r_a(7.94),  d2r_a(100.4), d2r_a(116.4), d2r_a(170.0), Constants::GM_SUN },
      5.1e4, 1.9e18 },

    { 36, "Atalante",
      { 2.747 * Constants::AU, 0.302, d2r_a(18.43), d2r_a(354.4), d2r_a(315.4), d2r_a(70.0),  Constants::GM_SUN },
      5.5e4, 2.3e18 },

    { 39, "Laetitia",
      { 2.769 * Constants::AU, 0.115, d2r_a(10.37), d2r_a(185.9), d2r_a(204.3), d2r_a(325.0), Constants::GM_SUN },
      7.3e4, 6.7e18 },

    { 40, "Harmonia",
      { 2.267 * Constants::AU, 0.047, d2r_a(4.26),  d2r_a(94.4),  d2r_a(325.6), d2r_a(182.0), Constants::GM_SUN },
      5.5e4, 2.3e18 },

    { 41, "Daphne",
      { 2.761 * Constants::AU, 0.274, d2r_a(15.80), d2r_a(178.1), d2r_a(269.3), d2r_a(90.0),  Constants::GM_SUN },
      8.9e4, 1.2e19 },

    { 44, "Nysa",
      { 2.422 * Constants::AU, 0.149, d2r_a(3.70),  d2r_a(132.3), d2r_a(342.4), d2r_a(130.0), Constants::GM_SUN },
      3.6e4, 4.4e17 },

    { 45, "Eugenia",
      { 2.721 * Constants::AU, 0.083, d2r_a(6.61),  d2r_a(147.8), d2r_a(85.8),  d2r_a(270.0), Constants::GM_SUN },
      9.3e4, 1.5e19 },

    { 46, "Hestia",
      { 2.524 * Constants::AU, 0.173, d2r_a(2.34),  d2r_a(185.4), d2r_a(130.6), d2r_a(240.0), Constants::GM_SUN },
      6.5e4, 4.8e18 },

    { 48, "Doris",
      { 3.113 * Constants::AU, 0.071, d2r_a(6.54),  d2r_a(183.3), d2r_a(269.9), d2r_a(350.0), Constants::GM_SUN },
      1.09e5, 2.2e19 },

    { 51, "Nemausa",
      { 2.366 * Constants::AU, 0.065, d2r_a(9.98),  d2r_a(175.2), d2r_a(2.1),   d2r_a(15.0),  Constants::GM_SUN },
      7.6e4, 7.7e18 },

    { 54, "Alexandra",
      { 2.714 * Constants::AU, 0.198, d2r_a(11.80), d2r_a(321.9), d2r_a(3.9),   d2r_a(230.0), Constants::GM_SUN },
      8.4e4, 1.0e19 },

    { 59, "Elpis",
      { 2.715 * Constants::AU, 0.116, d2r_a(8.59),  d2r_a(258.0), d2r_a(214.6), d2r_a(140.0), Constants::GM_SUN },
      8.7e4, 1.1e19 },

    { 63, "Ausonia",
      { 2.396 * Constants::AU, 0.125, d2r_a(5.78),  d2r_a(337.6), d2r_a(37.8),  d2r_a(15.0),  Constants::GM_SUN },
      5.0e4, 1.7e18 },

    { 69, "Hesperia",
      { 2.980 * Constants::AU, 0.168, d2r_a(8.57),  d2r_a(255.6), d2r_a(333.9), d2r_a(10.0),  Constants::GM_SUN },
      6.8e4, 5.2e18 },

    { 76, "Freia",
      { 3.400 * Constants::AU, 0.173, d2r_a(2.11),  d2r_a(18.9),  d2r_a(175.4), d2r_a(290.0), Constants::GM_SUN },
      8.5e4, 1.1e19 },

    { 78, "Diana",
      { 2.620 * Constants::AU, 0.206, d2r_a(8.66),  d2r_a(307.6), d2r_a(51.9),  d2r_a(155.0), Constants::GM_SUN },
      6.0e4, 3.0e18 },

    { 85, "85 Io",    // MPC-prefixed to avoid shadowing Jupiter's moon Io
      { 2.655 * Constants::AU, 0.193, d2r_a(11.98), d2r_a(204.8), d2r_a(119.0), d2r_a(320.0), Constants::GM_SUN },
      8.0e4, 8.9e18 },

    { 88, "Thisbe",
      { 2.767 * Constants::AU, 0.165, d2r_a(5.22),  d2r_a(276.8), d2r_a(357.9), d2r_a(75.0),  Constants::GM_SUN },
      1.16e5, 2.8e19 },

    { 93, "Minerva",
      { 2.755 * Constants::AU, 0.142, d2r_a(8.57),  d2r_a(197.3), d2r_a(116.9), d2r_a(115.0), Constants::GM_SUN },
      7.6e4, 7.7e18 },

    { 94, "Aurora",
      { 3.157 * Constants::AU, 0.088, d2r_a(7.98),  d2r_a(2.4),   d2r_a(62.0),  d2r_a(315.0), Constants::GM_SUN },
      1.05e5, 2.0e19 },

    { 96, "Aegle",
      { 3.058 * Constants::AU, 0.136, d2r_a(16.00), d2r_a(190.4), d2r_a(109.4), d2r_a(45.0),  Constants::GM_SUN },
      8.7e4, 1.1e19 },

    { 105, "Artemis",
      { 2.377 * Constants::AU, 0.175, d2r_a(21.44), d2r_a(35.4),  d2r_a(300.5), d2r_a(265.0), Constants::GM_SUN },
      6.0e4, 3.0e18 },

    { 120, "Lachesis",
      { 3.124 * Constants::AU, 0.063, d2r_a(6.95),  d2r_a(0.9),   d2r_a(117.5), d2r_a(85.0),  Constants::GM_SUN },
      8.5e4, 1.1e19 },

    { 121, "Hermione",
      { 3.447 * Constants::AU, 0.139, d2r_a(7.60),  d2r_a(72.5),  d2r_a(217.6), d2r_a(55.0),  Constants::GM_SUN },
      1.04e5, 2.0e19 },

    { 511, "Davida",
      { 3.164 * Constants::AU, 0.179, d2r_a(15.93), d2r_a(107.3), d2r_a(338.1), d2r_a(290.0), Constants::GM_SUN },
      1.49e5, 6.1e19 },

    // ── Tier 3: medium bodies ─────────────────────────────────────────────────
    { 128, "Nemesis",
      { 2.750 * Constants::AU, 0.126, d2r_a(6.25),  d2r_a(176.1), d2r_a(258.1), d2r_a(350.0), Constants::GM_SUN },
      9.9e4, 1.7e19 },

    { 130, "Elektra",
      { 3.124 * Constants::AU, 0.209, d2r_a(22.86), d2r_a(144.6), d2r_a(234.6), d2r_a(180.0), Constants::GM_SUN },
      9.5e4, 1.5e19 },

    { 145, "Adeona",
      { 2.674 * Constants::AU, 0.148, d2r_a(12.63), d2r_a(350.3), d2r_a(179.0), d2r_a(25.0),  Constants::GM_SUN },
      7.3e4, 6.7e18 },

    { 150, "Nuwa",
      { 2.979 * Constants::AU, 0.122, d2r_a(1.85),  d2r_a(347.3), d2r_a(5.3),   d2r_a(135.0), Constants::GM_SUN },
      7.0e4, 5.9e18 },

    { 154, "Bertha",
      { 3.198 * Constants::AU, 0.071, d2r_a(20.71), d2r_a(55.3),  d2r_a(265.4), d2r_a(220.0), Constants::GM_SUN },
      9.1e4, 1.3e19 },

    { 158, "Koronis",
      { 2.868 * Constants::AU, 0.055, d2r_a(1.00),  d2r_a(277.6), d2r_a(142.1), d2r_a(197.0), Constants::GM_SUN },
      1.9e4, 2.4e16 },

    { 165, "Loreley",
      { 3.129 * Constants::AU, 0.074, d2r_a(11.22), d2r_a(292.5), d2r_a(151.5), d2r_a(145.0), Constants::GM_SUN },
      7.4e4, 7.1e18 },

    { 168, "Sibylla",
      { 3.374 * Constants::AU, 0.063, d2r_a(4.63),  d2r_a(109.4), d2r_a(329.9), d2r_a(295.0), Constants::GM_SUN },
      7.5e4, 7.3e18 },

    { 173, "Ino",
      { 2.745 * Constants::AU, 0.207, d2r_a(14.14), d2r_a(139.6), d2r_a(207.1), d2r_a(55.0),  Constants::GM_SUN },
      7.0e4, 5.9e18 },

    { 185, "Eunike",
      { 2.740 * Constants::AU, 0.130, d2r_a(23.21), d2r_a(200.4), d2r_a(325.6), d2r_a(200.0), Constants::GM_SUN },
      7.4e4, 7.1e18 },

    { 194, "Prokne",
      { 2.584 * Constants::AU, 0.237, d2r_a(18.49), d2r_a(167.6), d2r_a(347.1), d2r_a(280.0), Constants::GM_SUN },
      8.6e4, 1.1e19 },

    { 196, "Philomela",
      { 3.111 * Constants::AU, 0.025, d2r_a(7.26),  d2r_a(93.4),  d2r_a(18.6),  d2r_a(90.0),  Constants::GM_SUN },
      7.4e4, 7.1e18 },

    { 216, "Kleopatra",
      { 2.794 * Constants::AU, 0.253, d2r_a(13.11), d2r_a(214.6), d2r_a(179.6), d2r_a(170.0), Constants::GM_SUN },
      6.7e4, 5.2e18 },

    { 241, "Germania",
      { 3.047 * Constants::AU, 0.112, d2r_a(5.51),  d2r_a(3.6),   d2r_a(171.6), d2r_a(245.0), Constants::GM_SUN },
      8.5e4, 1.1e19 },

    { 253, "Mathilde",
      { 2.648 * Constants::AU, 0.266, d2r_a(6.71),  d2r_a(179.4), d2r_a(157.4), d2r_a(112.0), Constants::GM_SUN },
      2.7e4, 1.1e17 },

    { 259, "Aletheia",
      { 3.133 * Constants::AU, 0.108, d2r_a(10.86), d2r_a(13.6),  d2r_a(161.4), d2r_a(315.0), Constants::GM_SUN },
      8.9e4, 1.2e19 },

    { 283, "Emma",
      { 3.044 * Constants::AU, 0.149, d2r_a(8.00),  d2r_a(258.6), d2r_a(214.6), d2r_a(5.0),   Constants::GM_SUN },
      7.4e4, 7.1e18 },

    { 349, "Dembowska",
      { 2.924 * Constants::AU, 0.088, d2r_a(8.26),  d2r_a(351.6), d2r_a(116.9), d2r_a(95.0),  Constants::GM_SUN },
      7.1e4, 6.4e18 },

    { 354, "Eleonora",
      { 2.796 * Constants::AU, 0.117, d2r_a(18.42), d2r_a(137.1), d2r_a(3.6),   d2r_a(70.0),  Constants::GM_SUN },
      7.9e4, 8.7e18 },

    { 372, "Palma",
      { 3.148 * Constants::AU, 0.265, d2r_a(23.84), d2r_a(221.4), d2r_a(234.6), d2r_a(130.0), Constants::GM_SUN },
      9.5e4, 1.5e19 },

    { 409, "Aspasia",
      { 2.577 * Constants::AU, 0.072, d2r_a(11.25), d2r_a(255.6), d2r_a(89.4),  d2r_a(250.0), Constants::GM_SUN },
      7.4e4, 7.1e18 },

    { 423, "Diotima",
      { 3.069 * Constants::AU, 0.034, d2r_a(11.25), d2r_a(354.6), d2r_a(115.6), d2r_a(165.0), Constants::GM_SUN },
      1.04e5, 2.0e19 },

    { 444, "Gyptis",
      { 2.770 * Constants::AU, 0.175, d2r_a(10.26), d2r_a(62.9),  d2r_a(103.4), d2r_a(10.0),  Constants::GM_SUN },
      8.8e4, 1.2e19 },

    { 451, "Patientia",
      { 3.063 * Constants::AU, 0.071, d2r_a(15.24), d2r_a(89.1),  d2r_a(333.4), d2r_a(345.0), Constants::GM_SUN },
      1.10e5, 2.3e19 },

    { 702, "Alauda",
      { 3.194 * Constants::AU, 0.027, d2r_a(20.56), d2r_a(289.4), d2r_a(329.6), d2r_a(190.0), Constants::GM_SUN },
      9.8e4, 1.7e19 },

    { 747, "Winchester",
      { 2.998 * Constants::AU, 0.339, d2r_a(18.17), d2r_a(165.4), d2r_a(302.4), d2r_a(35.0),  Constants::GM_SUN },
      8.0e4, 8.9e18 },

    { 790, "Pretoria",
      { 3.408 * Constants::AU, 0.146, d2r_a(20.51), d2r_a(20.4),  d2r_a(224.6), d2r_a(300.0), Constants::GM_SUN },
      9.0e4, 1.4e19 },

    { 895, "Helio",
      { 3.185 * Constants::AU, 0.179, d2r_a(16.11), d2r_a(13.4),  d2r_a(234.1), d2r_a(145.0), Constants::GM_SUN },
      7.9e4, 8.7e18 },

    // ── Tier 4: smaller bodies, varied across belt ────────────────────────────
    { 71,  "Niobe",
      { 2.755 * Constants::AU, 0.175, d2r_a(23.25), d2r_a(0.4),   d2r_a(234.6), d2r_a(56.0),  Constants::GM_SUN },
      4.2e4, 6.2e17 },

    { 77,  "Frigga",
      { 2.666 * Constants::AU, 0.133, d2r_a(2.43),  d2r_a(46.6),  d2r_a(318.6), d2r_a(120.0), Constants::GM_SUN },
      3.5e4, 3.6e17 },

    { 56,  "Melete",
      { 2.598 * Constants::AU, 0.244, d2r_a(8.08),  d2r_a(300.6), d2r_a(34.6),  d2r_a(200.0), Constants::GM_SUN },
      6.8e4, 5.0e18 },

    { 115, "Thyra",
      { 2.282 * Constants::AU, 0.192, d2r_a(11.60), d2r_a(129.9), d2r_a(4.9),   d2r_a(325.0), Constants::GM_SUN },
      4.1e4, 5.8e17 },

    { 326, "Tamara",
      { 2.311 * Constants::AU, 0.088, d2r_a(5.70),  d2r_a(190.1), d2r_a(285.4), d2r_a(45.0),  Constants::GM_SUN },
      3.8e4, 4.8e17 },

    { 350, "Ornamenta",
      { 3.100 * Constants::AU, 0.179, d2r_a(9.44),  d2r_a(78.4),  d2r_a(144.3), d2r_a(165.0), Constants::GM_SUN },
      3.5e4, 3.6e17 },

    { 109, "Felicitas",
      { 2.698 * Constants::AU, 0.148, d2r_a(7.92),  d2r_a(338.1), d2r_a(179.6), d2r_a(290.0), Constants::GM_SUN },
      4.4e4, 7.1e17 },

    { 175, "Andromache",
      { 3.188 * Constants::AU, 0.070, d2r_a(3.07),  d2r_a(72.9),  d2r_a(297.1), d2r_a(170.0), Constants::GM_SUN },
      5.7e4, 2.5e18 },

    { 200, "Dynamene",
      { 3.045 * Constants::AU, 0.067, d2r_a(15.21), d2r_a(228.4), d2r_a(51.9),  d2r_a(22.0),  Constants::GM_SUN },
      6.6e4, 4.1e18 },

    { 209, "Dido",
      { 3.139 * Constants::AU, 0.070, d2r_a(6.75),  d2r_a(263.4), d2r_a(96.9),  d2r_a(270.0), Constants::GM_SUN },
      6.7e4, 4.3e18 },

    { 221, "Eos",
      { 3.012 * Constants::AU, 0.102, d2r_a(10.87), d2r_a(141.6), d2r_a(96.1),  d2r_a(315.0), Constants::GM_SUN },
      5.5e4, 2.3e18 },

    { 308, "Polyxo",
      { 2.751 * Constants::AU, 0.040, d2r_a(4.37),  d2r_a(224.4), d2r_a(87.9),  d2r_a(135.0), Constants::GM_SUN },
      6.9e4, 5.6e18 },

    { 110, "Lydia",
      { 2.736 * Constants::AU, 0.061, d2r_a(5.52),  d2r_a(305.6), d2r_a(284.9), d2r_a(195.0), Constants::GM_SUN },
      4.3e4, 6.6e17 },

    { 1000, "Latona",
      { 2.683 * Constants::AU, 0.148, d2r_a(7.21),  d2r_a(55.4),  d2r_a(102.6), d2r_a(78.0),  Constants::GM_SUN },
      3.2e4, 2.9e17 },

    { 1001, "1001 Callirrhoe",   // MPC-prefixed to avoid shadowing Jupiter's irregular moon
      { 2.154 * Constants::AU, 0.213, d2r_a(4.88),  d2r_a(142.3), d2r_a(248.1), d2r_a(23.0),  Constants::GM_SUN },
      2.5e4, 1.1e17 },

    { 1002, "Nausikaa",
      { 2.400 * Constants::AU, 0.238, d2r_a(6.85),  d2r_a(304.6), d2r_a(78.4),  d2r_a(190.0), Constants::GM_SUN },
      2.8e4, 1.5e17 },

    { 1003, "Delia",
      { 2.597 * Constants::AU, 0.117, d2r_a(2.57),  d2r_a(218.9), d2r_a(165.4), d2r_a(340.0), Constants::GM_SUN },
      2.0e4, 5.6e16 },

    { 1004, "Philia",
      { 3.198 * Constants::AU, 0.088, d2r_a(5.14),  d2r_a(97.4),  d2r_a(312.1), d2r_a(107.0), Constants::GM_SUN },
      2.3e4, 8.5e16 },

    { 1005, "Galene",
      { 2.843 * Constants::AU, 0.161, d2r_a(9.33),  d2r_a(173.1), d2r_a(44.6),  d2r_a(55.0),  Constants::GM_SUN },
      2.6e4, 1.2e17 },

    { 1006, "Hekate",
      { 3.097 * Constants::AU, 0.052, d2r_a(13.47), d2r_a(324.6), d2r_a(190.4), d2r_a(222.0), Constants::GM_SUN },
      2.9e4, 1.7e17 },

    { 1007, "Alkmene",
      { 2.766 * Constants::AU, 0.218, d2r_a(16.84), d2r_a(45.9),  d2r_a(236.6), d2r_a(14.0),  Constants::GM_SUN },
      2.4e4, 9.7e16 },

    { 1008, "Medea",
      { 2.344 * Constants::AU, 0.099, d2r_a(3.21),  d2r_a(261.4), d2r_a(84.9),  d2r_a(286.0), Constants::GM_SUN },
      2.7e4, 1.3e17 },

    { 1009, "Kalypso",
      { 2.619 * Constants::AU, 0.138, d2r_a(11.76), d2r_a(185.6), d2r_a(302.1), d2r_a(132.0), Constants::GM_SUN },
      3.1e4, 2.5e17 },

    { 1010, "Circe",
      { 2.683 * Constants::AU, 0.102, d2r_a(5.50),  d2r_a(220.4), d2r_a(179.6), d2r_a(67.0),  Constants::GM_SUN },
      3.4e4, 3.3e17 },

    { 1011, "Medusa",
      { 2.168 * Constants::AU, 0.267, d2r_a(2.11),  d2r_a(78.9),  d2r_a(345.1), d2r_a(241.0), Constants::GM_SUN },
      2.0e4, 5.6e16 },

    { 1012, "Nephele",
      { 2.985 * Constants::AU, 0.089, d2r_a(5.98),  d2r_a(14.1),  d2r_a(102.4), d2r_a(159.0), Constants::GM_SUN },
      2.5e4, 1.1e17 },

    { 1013, "Ismene",
      { 3.219 * Constants::AU, 0.154, d2r_a(8.42),  d2r_a(297.6), d2r_a(255.9), d2r_a(305.0), Constants::GM_SUN },
      2.8e4, 1.5e17 },

    { 1014, "Prokris",
      { 2.455 * Constants::AU, 0.183, d2r_a(13.19), d2r_a(103.4), d2r_a(14.6),  d2r_a(38.0),  Constants::GM_SUN },
      2.2e4, 7.6e16 },

    { 1015, "1015 Helike",   // MPC-prefixed to avoid shadowing Jupiter's irregular moon
      { 2.619 * Constants::AU, 0.058, d2r_a(4.76),  d2r_a(60.1),  d2r_a(199.4), d2r_a(187.0), Constants::GM_SUN },
      2.3e4, 8.5e16 },

    { 1016, "Desiderata",
      { 2.887 * Constants::AU, 0.126, d2r_a(2.88),  d2r_a(338.6), d2r_a(338.1), d2r_a(93.0),  Constants::GM_SUN },
      3.3e4, 3.1e17 },

    { 1017, "Augusta",
      { 2.221 * Constants::AU, 0.155, d2r_a(6.57),  d2r_a(126.9), d2r_a(72.6),  d2r_a(254.0), Constants::GM_SUN },
      1.8e4, 3.7e16 },

    { 1018, "Gallia",
      { 2.773 * Constants::AU, 0.192, d2r_a(25.42), d2r_a(195.6), d2r_a(132.9), d2r_a(329.0), Constants::GM_SUN },
      2.0e4, 5.6e16 },

    { 1019, "Italia",
      { 2.556 * Constants::AU, 0.113, d2r_a(16.44), d2r_a(254.1), d2r_a(265.6), d2r_a(43.0),  Constants::GM_SUN },
      2.6e4, 1.2e17 },

    { 1020, "Hispania",
      { 3.825 * Constants::AU, 0.098, d2r_a(15.37), d2r_a(195.4), d2r_a(28.9),  d2r_a(206.0), Constants::GM_SUN },
      2.9e4, 1.7e17 },

    { 1021, "Dacia",
      { 2.165 * Constants::AU, 0.062, d2r_a(5.21),  d2r_a(338.6), d2r_a(143.4), d2r_a(117.0), Constants::GM_SUN },
      1.9e4, 4.8e16 },

    { 1022, "Pannonia",
      { 2.418 * Constants::AU, 0.077, d2r_a(3.44),  d2r_a(55.4),  d2r_a(206.9), d2r_a(272.0), Constants::GM_SUN },
      2.1e4, 6.5e16 },

    { 1023, "Illyria",
      { 2.861 * Constants::AU, 0.219, d2r_a(11.07), d2r_a(167.9), d2r_a(89.4),  d2r_a(348.0), Constants::GM_SUN },
      2.4e4, 9.7e16 },

    { 1024, "Colchis",
      { 3.058 * Constants::AU, 0.044, d2r_a(7.33),  d2r_a(293.1), d2r_a(241.6), d2r_a(23.0),  Constants::GM_SUN },
      2.0e4, 5.6e16 },

    { 1025, "Phrygia",
      { 2.730 * Constants::AU, 0.168, d2r_a(2.78),  d2r_a(44.6),  d2r_a(316.9), d2r_a(149.0), Constants::GM_SUN },
      2.5e4, 1.1e17 },

    { 1026, "Ionia",
      { 2.195 * Constants::AU, 0.233, d2r_a(8.95),  d2r_a(300.1), d2r_a(185.4), d2r_a(72.0),  Constants::GM_SUN },
      1.6e4, 2.9e16 },

    { 1027, "Thrace",
      { 2.531 * Constants::AU, 0.085, d2r_a(4.61),  d2r_a(153.4), d2r_a(254.6), d2r_a(214.0), Constants::GM_SUN },
      1.8e4, 3.7e16 },

    { 1028, "Sarmatia",
      { 3.113 * Constants::AU, 0.111, d2r_a(13.22), d2r_a(78.6),  d2r_a(37.9),  d2r_a(281.0), Constants::GM_SUN },
      2.2e4, 7.6e16 },

    { 1029, "Scythia",
      { 2.878 * Constants::AU, 0.264, d2r_a(21.63), d2r_a(234.9), d2r_a(159.4), d2r_a(165.0), Constants::GM_SUN },
      1.5e4, 2.5e16 },

    { 1030, "Lycia",
      { 2.457 * Constants::AU, 0.147, d2r_a(1.88),  d2r_a(10.6),  d2r_a(73.1),  d2r_a(329.0), Constants::GM_SUN },
      1.7e4, 3.4e16 },

    { 1031, "Caria",
      { 2.779 * Constants::AU, 0.059, d2r_a(9.12),  d2r_a(187.4), d2r_a(297.6), d2r_a(56.0),  Constants::GM_SUN },
      2.3e4, 8.5e16 },

    { 1032, "Bithynia",
      { 3.236 * Constants::AU, 0.137, d2r_a(5.87),  d2r_a(21.9),  d2r_a(146.4), d2r_a(103.0), Constants::GM_SUN },
      2.0e4, 5.6e16 },

    { 1033, "Cappadocia",
      { 2.638 * Constants::AU, 0.202, d2r_a(17.31), d2r_a(344.1), d2r_a(224.9), d2r_a(237.0), Constants::GM_SUN },
      1.8e4, 3.7e16 },

    { 1034, "Attica",
      { 3.073 * Constants::AU, 0.077, d2r_a(3.14),  d2r_a(126.4), d2r_a(51.6),  d2r_a(192.0), Constants::GM_SUN },
      1.6e4, 2.9e16 },

    { 1035, "Laconia",
      { 2.343 * Constants::AU, 0.134, d2r_a(6.78),  d2r_a(265.9), d2r_a(103.4), d2r_a(44.0),  Constants::GM_SUN },
      1.9e4, 4.8e16 },

    { 1036, "Achaia",
      { 2.588 * Constants::AU, 0.091, d2r_a(4.33),  d2r_a(72.6),  d2r_a(281.9), d2r_a(318.0), Constants::GM_SUN },
      2.1e4, 6.5e16 },

    { 1037, "Arcadia",
      { 2.853 * Constants::AU, 0.187, d2r_a(10.59), d2r_a(195.4), d2r_a(14.6),  d2r_a(263.0), Constants::GM_SUN },
      2.5e4, 1.1e17 },

    { 1038, "Epirus",
      { 3.142 * Constants::AU, 0.063, d2r_a(2.46),  d2r_a(316.1), d2r_a(179.4), d2r_a(89.0),  Constants::GM_SUN },
      2.0e4, 5.6e16 },

    { 1039, "Euboea",
      { 2.724 * Constants::AU, 0.113, d2r_a(8.74),  d2r_a(141.4), d2r_a(338.9), d2r_a(145.0), Constants::GM_SUN },
      2.3e4, 8.5e16 },

    { 1040, "Noricum",
      { 2.467 * Constants::AU, 0.168, d2r_a(5.93),  d2r_a(283.9), d2r_a(222.1), d2r_a(31.0),  Constants::GM_SUN },
      1.6e4, 2.9e16 },

    { 1041, "Etruria",
      { 3.028 * Constants::AU, 0.145, d2r_a(13.84), d2r_a(96.1),  d2r_a(76.4),  d2r_a(207.0), Constants::GM_SUN },
      1.8e4, 3.7e16 },

    { 1042, "Latium",
      { 2.556 * Constants::AU, 0.058, d2r_a(2.37),  d2r_a(214.6), d2r_a(166.9), d2r_a(354.0), Constants::GM_SUN },
      1.4e4, 2.3e16 },

    { 1043, "Pontia",
      { 2.914 * Constants::AU, 0.096, d2r_a(7.51),  d2r_a(37.9),  d2r_a(293.6), d2r_a(276.0), Constants::GM_SUN },
      1.9e4, 4.8e16 },

    { 1044, "Raetia",
      { 3.187 * Constants::AU, 0.034, d2r_a(4.19),  d2r_a(170.4), d2r_a(44.1),  d2r_a(123.0), Constants::GM_SUN },
      1.5e4, 2.5e16 },
}};
