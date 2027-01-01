// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whether a frame of an animation can be one of a class with so many joints. The game unpacks frames without
// looking: one of another class, with more joints, makes it follow numbers as if they were addresses, and it
// crashes. No game memory here, so it can be tested alone.

#pragma once

#include <cstdint>

namespace dds {

// A frame: f32 its rate, s16 its size in 16 bytes at 6, s16s how many scales and moves it has at 10 and 14;
// from 16 on 8 bytes for each joint, and then for each scale and move, whose seventh byte is its joint.
// (Read from the game's own unpacking, capture_moby_blend_pose in rac2-decomp.)
inline constexpr std::uint32_t kPoseHead = 16u;
inline constexpr std::uint32_t kPoseMost = 0x800u;  // What a kept one has room for.

// `byte(off)`: the frame's byte there, below kPoseHead + kPoseMost.
template <class Byte>
bool pose_fits(int joints, Byte&& byte) {
    const auto half = [&](std::uint32_t off) {
        return static_cast<int>(static_cast<std::int16_t>(byte(off) | byte(off + 1u) << 8));
    };
    const int room = half(6u) * 16;
    const int scales = half(10u);
    const int moves = half(14u);

    if (joints <= 0 || scales < 0 || moves < 0 || scales > joints || moves > joints
        || room > static_cast<int>(kPoseMost) || (joints + scales + moves) * 8 > room) {
        return false;
    }

    for (int i = 0; i < scales + moves; ++i) {
        if (static_cast<int>(byte(kPoseHead + static_cast<std::uint32_t>(joints + i) * 8u + 6u)) >= joints) {
            return false;
        }
    }

    return true;
}

}  // namespace dds
