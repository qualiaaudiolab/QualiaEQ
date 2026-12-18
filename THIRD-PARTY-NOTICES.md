# Third-party software and assets

QualiaEQ includes or links to the following third-party components.

## JUCE 8
Copyright (c) Raw Material Software Limited. https://juce.com
Used under the GNU Affero General Public License v3 (AGPLv3).

## pocketfft (C++ header-only version)
Copyright (C) 2010-2024 Max-Planck-Society; Copyright (C) 2019-2020 Peter Bell; Copyright (C) 2003, 2007-14
Matteo Frigo and Massachusetts Institute of Technology; Copyright (C) 2024 Tan Ping Liang, Peter Bell.
BSD 3-Clause licence; the full text is in
`third_party/pocketfft/LICENSE.md`. QualiaEQ modifies one function to reuse a per-thread scratch
buffer instead of allocating memory on each call, so that the audio thread does not allocate.

## Inter typeface
Copyright 2016-2023 The Inter Project Authors. SIL Open Font License 1.1; the full text is in
`resources/fonts/LICENSE-Inter.txt`.

## Steinberg ASIO SDK (standalone application, Windows)
Copyright (c) Steinberg Media Technologies GmbH. Used under the GNU General Public License v3, which
Steinberg offers for the ASIO SDK as an alternative to its proprietary licence. ASIO is a trademark
and software of Steinberg Media Technologies GmbH.

## VST
VST is a registered trademark of Steinberg Media Technologies GmbH. The VST 3 SDK is MIT-licensed
and is included through JUCE.
