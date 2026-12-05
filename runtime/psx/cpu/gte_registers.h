// gte_registers.h — GTE (COP2) register numbers and the command words native bodies issue.
#pragma once

#include <array>
#include <cstdint>

namespace psx::gte {

// Data registers.
inline constexpr std::uint32_t kVxy0 = 0;
inline constexpr std::uint32_t kVz0 = 1;
inline constexpr std::uint32_t kVxy1 = 2;
inline constexpr std::uint32_t kVz1 = 3;
inline constexpr std::uint32_t kVxy2 = 4;
inline constexpr std::uint32_t kVz2 = 5;
inline constexpr std::uint32_t kRgbc = 6;
inline constexpr std::uint32_t kOtz = 7;
inline constexpr std::uint32_t kIr0 = 8;
inline constexpr std::uint32_t kIr1 = 9;
inline constexpr std::uint32_t kIr2 = 10;
inline constexpr std::uint32_t kIr3 = 11;
inline constexpr std::uint32_t kSxy0 = 12;
inline constexpr std::uint32_t kSxy1 = 13;
inline constexpr std::uint32_t kSxy2 = 14;
inline constexpr std::uint32_t kSxyP = 15; // a write pushes the FIFO
inline constexpr std::uint32_t kSz0 = 16;
inline constexpr std::uint32_t kSz1 = 17;
inline constexpr std::uint32_t kSz2 = 18;
inline constexpr std::uint32_t kSz3 = 19;
inline constexpr std::uint32_t kRgb0 = 20;
inline constexpr std::uint32_t kRgb1 = 21;
inline constexpr std::uint32_t kRgb2 = 22;
inline constexpr std::uint32_t kMac0 = 24;
inline constexpr std::uint32_t kMac1 = 25;
inline constexpr std::uint32_t kMac2 = 26;
inline constexpr std::uint32_t kMac3 = 27;
inline constexpr std::uint32_t kIrgb = 28;
inline constexpr std::uint32_t kOrgb = 29;
inline constexpr std::uint32_t kLzcs = 30;
inline constexpr std::uint32_t kLzcr = 31;

// Control registers: 0..4 the rotation matrix, 5..7 the translation, 8..12 the light matrix,
// 13..15 the background colour, 16..20 the light colour matrix.
inline constexpr std::uint32_t kRotation = 0;
inline constexpr std::uint32_t kRotationWords = 5;
using RotationWords = std::array<std::uint32_t, kRotationWords>;
inline constexpr std::uint32_t kTranslationX = 5;
inline constexpr std::uint32_t kTranslationY = 6;
inline constexpr std::uint32_t kTranslationZ = 7;
inline constexpr std::uint32_t kTranslationWords = 3;
using TranslationWords = std::array<std::uint32_t, kTranslationWords>;
inline constexpr std::uint32_t kLight0 = 8;
inline constexpr std::uint32_t kLight1 = 9;
inline constexpr std::uint32_t kLight2 = 10;
inline constexpr std::uint32_t kLight3 = 11;
inline constexpr std::uint32_t kLight4 = 12;
inline constexpr std::uint32_t kBackRed = 13;
inline constexpr std::uint32_t kBackGreen = 14;
inline constexpr std::uint32_t kBackBlue = 15;
inline constexpr std::uint32_t kLightColour = 16;
inline constexpr std::uint32_t kLightColourWords = 5;
inline constexpr std::uint32_t kFarRed = 21;
inline constexpr std::uint32_t kFarGreen = 22;
inline constexpr std::uint32_t kFarBlue = 23;
inline constexpr std::uint32_t kOfx = 24; // 16.16 screen offset
inline constexpr std::uint32_t kOfy = 25;
inline constexpr std::uint32_t kH = 26; // projection plane distance
inline constexpr std::uint32_t kDqa = 27;
inline constexpr std::uint32_t kDqb = 28;
inline constexpr std::uint32_t kZsf3 = 29;
inline constexpr std::uint32_t kZsf4 = 30;
inline constexpr std::uint32_t kFlag = 31; // bit 31 is the error summary

// Commands as the guests encode them.
inline constexpr std::uint32_t kRtps = 0x4A180001u; // sf=1 lm=0
inline constexpr std::uint32_t kRtpt = 0x4A280030u;
inline constexpr std::uint32_t kNclip = 0x4B400006u;
inline constexpr std::uint32_t kAvsz3 = 0x4B58002Du;
inline constexpr std::uint32_t kAvsz4 = 0x4B68002Eu;
inline constexpr std::uint32_t kDpcs = 0x4A780010u;
inline constexpr std::uint32_t kDpct = 0x4AF8002Au;
inline constexpr std::uint32_t kDcpl = 0x4A680029u;
inline constexpr std::uint32_t kCc = 0x4B38041Cu;          // lm=1
inline constexpr std::uint32_t kNccs = 0x4B08041Bu;        // sf lm=1
inline constexpr std::uint32_t kNcct = 0x4B18043Fu;        // sf lm=1
inline constexpr std::uint32_t kMvmvaRtIr = 0x4A49E012u;   // sf, RT * IR, no offset
inline constexpr std::uint32_t kMvmvaRtV0 = 0x4A486012u;   // sf, RT * V0, no offset
inline constexpr std::uint32_t kMvmvaRtIrTr = 0x4A498012u; // sf, RT * IR + TR
inline constexpr std::uint32_t kMvmvaRtV0Tr = 0x4A480012u; // sf, RT * V0 + TR
inline constexpr std::uint32_t kMvmvaLlmIr = 0x4A43E012u;  // LLM * IR, no offset
inline constexpr std::uint32_t kMvmvaLcmIr = 0x4A45E012u;  // LCM * IR, no offset
inline constexpr std::uint32_t kSqr = 0x4AA00428u;         // lm=1, IR squared
inline constexpr std::uint32_t kOp = 0x4B70000Cu;          // outer product of the RT diagonal and IR
inline constexpr std::uint32_t kGpf = 0x4B90003Du;         // MAC = IR0 * IR
inline constexpr std::uint32_t kGpl = 0x4BA0003Eu;         // MAC += IR0 * IR
inline constexpr std::uint32_t kGplSf = 0x4BA8003Eu;       // sf, MAC += IR0 * IR >> 12
inline constexpr std::uint32_t kGpfSf = 0x4B98003Du;       // sf, MAC = IR0 * IR >> 12
inline constexpr std::uint32_t kIntpl = 0x4A980011u;       // IR toward FC by IR0

} // namespace psx::gte
