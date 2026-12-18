#include "Curves.h"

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

        // ORDER IS PART OF THE SAVED STATE FORMAT. Only append before "Custom".
        std::vector<Curve> c {
            { "Flat", "Flat (no EQ)", {}, none, "No equalisation." },

            // ---- Digital emphasis & broadcast ----
            { "Digital emphasis / FM", "CD / DAT emphasis 50/15 us", { Z (15), P (50) }, none,
              "Red Book / IEC 60908 and AES3/DAT emphasis. Playback = de-emphasis." },
            { "Digital emphasis / FM", "FM 50 us (Europe)", { P (50) }, none, "Broadcast FM de-emphasis." },
            { "Digital emphasis / FM", "FM 75 us (USA / Japan)", { P (75) }, none, "Broadcast FM de-emphasis." },
            { "Digital emphasis / FM", "Dolby FM 25 us", { P (25) }, none,
              "Fixed 25 us emphasis used with Dolby B FM. Does NOT decode Dolby B companding." },

            // ---- RIAA ----
            { "RIAA", "RIAA (1954)", { Z (318), P (3180), P (75) }, k1, "3180 / 318 / 75 us." },
            { "RIAA", "RIAA + Neumann 3.18 us", { Z (318), P (3180), P (75), Z (3.18) }, k1,
              "RIAA with the cutting-amp 50 kHz pole compensated." },
            { "RIAA", "IEC RIAA (1976, 7950 us)", { Z (318), P (3180), P (75), C (7950) }, k1,
              "RIAA with the IEC 60098 amendment 20 Hz rumble high-pass." },

            // ---- Pre-RIAA microgroove ----
            { "Pre-RIAA LP / 45", "Columbia LP (500C-16)", { Z (318), P (1590), P (100) }, k1, "1948-1956." },
            { "Pre-RIAA LP / 45", "NAB 1949 / Orthacoustic (500B-16)", { Z (318), P (3180), P (100) }, k1, "1949-1958." },
            { "Pre-RIAA LP / 45", "NAB 1942 (500N-16)", { N (318), P (100) }, k1, "1942-1949." },
            { "Pre-RIAA LP / 45", "AES 1951 (400N-12)", { N (397.9), P (63.66) }, k1, "1951-1958." },
            { "Pre-RIAA LP / 45", "RCA Old Orthophonic (500N-13.7)", { N (318), P (75) }, k1, "1947-1952." },
            { "Pre-RIAA LP / 45", "RCA 45 (800N-13.7)", { N (200), P (75) }, k1, "1947-1952." },
            { "Pre-RIAA LP / 45", "Decca ffrr LP #1 / 78 (500N-0)", { N (318) }, k1, "c.1950-1952; also many 78s." },
            { "Pre-RIAA LP / 45", "Decca ffrr LP #2 (500N-10.5)", { N (318), P (50) }, k1, "c.1952-1957." },
            { "Pre-RIAA LP / 45", "London LP (500C-10.5)", { Z (318), P (1590), P (50) }, k1, "1949-1956." },
            { "Pre-RIAA LP / 45", "Teldec (500R-11)", { Z (318), P (3180), P (50) }, k1, "1955-c.1962." },

            // ---- 78 rpm ----
            { "78 rpm", "European 78 (250N-0)", { N (636.6) }, k1, "1926-1946." },
            { "78 rpm", "Blumlein 300 (300N-0)", { N (530.5) }, k1, "1926-1946." },
            { "78 rpm", "Columbia 78 (300N-16)", { N (530.5), P (100) }, k1, "1938-1948." },
            { "78 rpm", "Old RCA 78 (800N-8)", { N (199), P (36.7) }, k1, "1941-1947." },
            { "78 rpm", "Decca 78 ffrr (300N-5.5)", { N (530.5), P (25) }, k1, "1944-1956." },
            { "78 rpm", "CCIR 78 (350N-10.5)", { N (450), P (50) }, k1, "1952-1955." },
            { "78 rpm", "IEC N78 (350A-10.5)", { Z (450), P (3180), P (50) }, k1, "1955 onward." },

            // ---- Reel-to-reel ---- (playback EQ relative to flux-flat reproduction)
            { "Reel-to-reel tape", "NAB / IEC2 15 ips (3180/50 us)", { Z (50), C (3180) }, k1, "" },
            { "Reel-to-reel tape", "NAB / IEC2 7.5 ips (3180/50 us)", { Z (50), C (3180) }, k1, "" },
            { "Reel-to-reel tape", "NAB / IEC2 3.75 ips (3180/90 us)", { Z (90), C (3180) }, k1, "" },
            { "Reel-to-reel tape", "IEC1 / CCIR 15 ips (35 us)", { Z (35) }, k1, "" },
            { "Reel-to-reel tape", "IEC1 / CCIR 7.5 ips (70 us)", { Z (70) }, k1, "" },
            { "Reel-to-reel tape", "CCIR 7.5 ips pre-1966 (100 us)", { Z (100) }, k1, "" },
            { "Reel-to-reel tape", "AES / IEC2 30 ips (17.5 us)", { Z (17.5) }, k1, "" },
            { "Reel-to-reel tape", "NagraMaster 15 ips (3180/13.5 us)", { Z (13.5), C (3180) }, k1, "" },
            { "Reel-to-reel tape", "DIN 3.75 ips 1962 (3180/120 us)", { Z (120), C (3180) }, k1, "" },
            { "Reel-to-reel tape", "IEC 3.75 ips 1962-68 (3180/140 us)", { Z (140), C (3180) }, k1, "" },

            // ---- Cassette ----
            { "Cassette", "Cassette Type I (3180/120 us)", { Z (120), C (3180) }, k1, "" },
            { "Cassette", "Cassette Type II / IV (3180/70 us)", { Z (70), C (3180) }, k1, "" },

            // ---- Custom (always last) ----
            { "Custom", "Custom", {}, none, "User-defined time constants." },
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
