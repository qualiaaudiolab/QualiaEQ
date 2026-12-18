// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "Curves.h"
#include <cstdio>

namespace qeq
{
namespace
{
    constexpr double us = 1.0e-6;

    Factor Z (double tUs) { return { FactorType::Zero, tUs * us }; }
    Factor P (double tUs) { return { FactorType::Pole, tUs * us }; }
    Factor N (double tUs) { return { FactorType::BassNoShelf, tUs * us }; }
    Factor C (double tUs) { return { FactorType::BassCut, tUs * us }; }

    std::vector<Curve> build()
    {
        const auto none = RefMode::None;
        const auto k1   = RefMode::At1kHz;

        // Saved state stores the curve tag (not only the index), so the order can change between versions.
        // Tags must stay stable.
        std::vector<Curve> c {
            { "Flat", "Flat (no EQ)", {}, none, "No equalisation.", "Flat" },

            // ---- Digital emphasis & broadcast ----
            { "Digital emphasis / FM", "CD / DAT emphasis 50/15 us", { Z (15), P (50) }, none,
              "Red Book / IEC 60908 and AES3/DAT emphasis. Playback = de-emphasis.", "CDemph5015" },
            { "Digital emphasis / FM", "FM 50 us (Europe)", { P (50) }, none, "Broadcast FM de-emphasis.", "FM50" },
            { "Digital emphasis / FM", "FM 75 us (USA / Japan)", { P (75) }, none, "Broadcast FM de-emphasis.", "FM75" },
            { "Digital emphasis / FM", "Dolby FM 25 us", { P (25) }, none,
              "Fixed 25 us emphasis used with Dolby B FM. Does NOT decode Dolby B companding.", "DolbyFM25" },

            // ---- RIAA ----
            { "RIAA", "RIAA (1954)", { Z (318), P (3180), P (75) }, k1, "3180 / 318 / 75 us.", "RIAA" },
            { "RIAA", "RIAA + Neumann 3.18 us", { Z (318), P (3180), P (75), Z (3.18) }, k1,
              "RIAA with the cutting-amp 50 kHz pole compensated.", "RIAA-Neumann" },
            { "RIAA", "IEC RIAA (1976, 7950 us)", { Z (318), P (3180), P (75), C (7950) }, k1,
              "RIAA with the IEC 60098 amendment 20 Hz rumble high-pass.", "RIAA-IEC" },

            // ---- Pre-RIAA microgroove ----
            { "Pre-RIAA LP / 45", "Columbia LP (500C-16)", { Z (318), P (1590), P (100) }, k1, "1948-1956.", "ColumbiaLP" },
            { "Pre-RIAA LP / 45", "NAB 1949 / Orthacoustic (500B-16)", { Z (318), P (3180), P (100) }, k1, "1949-1958.", "NAB1949" },
            { "Pre-RIAA LP / 45", "NAB 1942 (500N-16)", { N (318), P (100) }, k1, "1942-1949.", "NAB1942" },
            { "Pre-RIAA LP / 45", "AES 1951 (400N-12)", { N (397.9), P (63.66) }, k1, "1951-1958.", "AES1951" },
            { "Pre-RIAA LP / 45", "RCA Old Orthophonic (500N-13.7)", { N (318), P (75) }, k1, "1947-1952.", "RCAoldOrtho" },
            { "Pre-RIAA LP / 45", "RCA 45 (800N-13.7)", { N (200), P (75) }, k1, "1947-1952.", "RCA45" },
            { "Pre-RIAA LP / 45", "Decca ffrr LP #1 / 78 (500N-0)", { N (318) }, k1, "c.1950-1952; also many 78s.", "ffrrLP1" },
            { "Pre-RIAA LP / 45", "Decca ffrr LP #2 (500N-10.5)", { N (318), P (50) }, k1, "c.1952-1957.", "ffrrLP2" },
            { "Pre-RIAA LP / 45", "London LP (500C-10.5)", { Z (318), P (1590), P (50) }, k1, "1949-1956.", "LondonLP" },
            { "Pre-RIAA LP / 45", "Teldec (500R-11)", { Z (318), P (3180), P (50) }, k1, "1955-c.1962.", "Teldec" },

            // ---- 78 rpm ----
            { "78 rpm", "European 78 (250N-0)", { N (636.6) }, k1, "1926-1946.", "Euro78" },
            { "78 rpm", "Blumlein 300 (300N-0)", { N (530.5) }, k1, "1926-1946.", "Blumlein300" },
            { "78 rpm", "Columbia 78 (300N-16)", { N (530.5), P (100) }, k1, "1938-1948.", "Columbia78" },
            { "78 rpm", "Old RCA 78 (800N-8)", { N (199), P (36.7) }, k1, "1941-1947.", "OldRCA78" },
            { "78 rpm", "Decca 78 ffrr (300N-5.5)", { N (530.5), P (25) }, k1, "1944-1956.", "Decca78" },
            { "78 rpm", "CCIR 78 (350N-10.5)", { N (450), P (50) }, k1, "1952-1955.", "CCIR78" },
            { "78 rpm", "IEC N78 (350A-10.5)", { Z (450), P (3180), P (50) }, k1, "1955 onward.", "IEC-N78" },

            // ---- Reel-to-reel ---- (playback EQ relative to flux-flat reproduction; values per IASA TC-04 5.4.10)
            { "Reel-to-reel tape", "AES / IEC2 30 ips (17.5 us)", { Z (17.5) }, k1, "1981, current.", "AES30ips" },
            { "Reel-to-reel tape", "CCIR / IEC1 30 ips (35 us)", { Z (35) }, k1, "1953-1966 / 1968.", "CCIR30ips" },
            { "Reel-to-reel tape", "IEC1 / CCIR 15 ips (35 us)", { Z (35) }, k1, "1968, current.", "IEC15ips" },
            { "Reel-to-reel tape", "NAB / EIA 15 ips (3180/50 us)", { Z (50), C (3180) }, k1, "1953, current.", "NAB15ips" },
            { "Reel-to-reel tape", "NagraMaster 15 ips US (13.5 us)", { Z (13.5) }, k1, "NagraMaster, US version.", "NagraMaster15" },
            { "Reel-to-reel tape", "IEC1 / CCIR 7.5 ips (70 us)", { Z (70) }, k1, "1968, current.", "IEC7p5ips" },
            { "Reel-to-reel tape", "IEC2 / NAB 7.5 ips (3180/50 us)", { Z (50), C (3180) }, k1, "1965, current.", "NAB7p5ips" },
            { "Reel-to-reel tape", "Ampex home 7.5 ips (50 us)", { Z (50) }, k1, "1967 (EIA proposal).", "Ampex7p5ips" },
            { "Reel-to-reel tape", "CCIR 7.5 ips pre-1966 (100 us)", { Z (100) }, k1, "Up to 1966-68.", "CCIR7p5ips-old" },
            { "Reel-to-reel tape", "IEC2 / NAB 3.75 ips (3180/90 us)", { Z (90), C (3180) }, k1, "1968, current.", "NAB3p75ips" },
            { "Reel-to-reel tape", "IEC 3.75 ips 1962-68 (3180/140 us)", { Z (140), C (3180) }, k1, "", "IEC3p75ips-1962" },
            { "Reel-to-reel tape", "DIN 3.75 ips 1962 (3180/120 us)", { Z (120), C (3180) }, k1, "", "DIN3p75ips" },
            { "Reel-to-reel tape", "DIN 3.75 ips 1955-61 (200 us)", { Z (200) }, k1, "", "DIN3p75ips-1955" },
            { "Reel-to-reel tape", "Ampex 3.75 ips 1953-58 (3180/200 us)", { Z (200), C (3180) }, k1, "", "Ampex3p75ips" },
            { "Reel-to-reel tape", "Ampex home 3.75 ips (100 us)", { Z (100) }, k1, "1967 (EIA proposal).", "Ampex3p75ips-home" },
            { "Reel-to-reel tape", "IEC / DIN 1.875 ips (3180/120 us)", { Z (120), C (3180) }, k1, "1971, current.", "IEC1p875ips" },
            { "Reel-to-reel tape", "IEC / DIN 1.875 ips 1966-71 (1590/120 us)", { Z (120), C (1590) }, k1, "", "IEC1p875ips-1966" },

            // ---- Cassette ----
            { "Cassette", "Cassette Type I (3180/120 us)", { Z (120), C (3180) }, k1, "IEC 1974, current.", "CassTypeI" },
            { "Cassette", "Cassette Type I DIN 1968-74 (1590/120 us)", { Z (120), C (1590) }, k1, "", "CassTypeI-DIN" },
            { "Cassette", "Cassette Type II / IV (3180/70 us)", { Z (70), C (3180) }, k1, "1970, current.", "CassTypeII" },

            // ---- Custom (always last) ----
            { "Custom", "Custom", {}, none, "User-defined time constants.", "Custom" },
        };
        return c;
    }
}

const std::vector<Curve>& curveLibrary()
{
    static const std::vector<Curve> lib = build();
    return lib;
}

int customCurveIndex() { return (int) curveLibrary().size() - 1; }

std::string curveTag (const Curve& c)
{
    if (c.tag != "Custom") return c.tag;
    std::string t = "Custom";
    for (auto& f : c.factors)
    {
        const char* k = f.type == FactorType::Zero ? "R" : f.type == FactorType::Pole ? "F"
                      : f.type == FactorType::BassNoShelf ? "N" : "C";
        char buf[32];
        const double us = f.tau * 1e6;
        if (std::abs (us - std::round (us)) < 0.005) std::snprintf (buf, sizeof (buf), "-%s%d", k, (int) std::lround (us));
        else std::snprintf (buf, sizeof (buf), "-%s%.2f", k, us);
        std::string part (buf);
        for (auto& ch : part) if (ch == '.') ch = 'p';
        t += part;
    }
    return t;
}

std::string factorTypeName (FactorType t)
{
    switch (t)
    {
        case FactorType::Zero:        return "Rise starts (+6 dB/oct)";
        case FactorType::Pole:        return "Fall starts (-6 dB/oct)";
        case FactorType::BassNoShelf: return "Bass rise, no shelf";
        case FactorType::BassCut:     return "Bass cut below";
    }
    return {};
}
}
