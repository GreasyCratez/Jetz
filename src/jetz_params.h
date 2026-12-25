// jetz_params.h - Jetz's parameter list.
//
// SPDX-License-Identifier: MIT
//
// PARAMETER ORDER IS FROZEN once released (saved projects, the skin and Q-Links depend on it). Only ever append.
// Order: 0 = Level (ours, harmless), the face controls in panel order (COLOR, RANGE, RATE, FILTER MATRIX),
// Engage (the footswitch), then our deck controls, then the eight BENT parameters.

#pragma once

namespace jetp {

enum P
{
    kLevel,                                                     // 0: output trim, dB
    kColor, kRange, kRate, kMatrix, kEngage,                    // the pedal's face
    kManual, kMix, kStereo, kEra, kSync, kDivision, kInvert, kLowKeep, kDrive, kTone, kEnvelope, kGlide,   // ours
    kBLeak, kBStarve, kBLimit, kBDivide, kBAudio, kBWobble, kBWiring, kBend,   // BENT
    kNumParams
};

constexpr int kNumDivs = 10;
constexpr const char* kDivName[kNumDivs] = { "8 bar", "4 bar", "2 bar", "1 bar", "1/2", "1/4D", "1/4", "1/8D", "1/8", "1/16" };
constexpr double kDivQuarters[kNumDivs] = { 32.0, 16.0, 8.0, 4.0, 2.0, 1.5, 1.0, 0.75, 0.5, 0.25 };

}  // namespace jetp
