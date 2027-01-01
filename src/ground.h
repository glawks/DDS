// SPDX-License-Identifier: GPL-3.0-or-later
//
// Lines against the collision triangles round a place. OpenRAC's own line query (collision_line) is not
// there for Going Commando, only the triangles in a box. No game memory here, so it can be tested alone.

#pragma once

#include <cmath>

namespace dds {

// Where the segment from `a` to `b` meets the triangle, from 0 at `a` to 1 at `b`, from either side; -1
// when it doesn't. Its edges count, so that no line slips between two triangles.
inline float meets(const float (&corners)[3][3], const float a[3], const float b[3]) {
    // Most are nowhere near.
    for (int k = 0; k < 3; ++k) {
        const float low = (a[k] < b[k] ? a[k] : b[k]) - 0.001f;
        const float high = (a[k] < b[k] ? b[k] : a[k]) + 0.001f;
        const float c0 = corners[0][k], c1 = corners[1][k], c2 = corners[2][k];

        if ((c0 < low && c1 < low && c2 < low) || (c0 > high && c1 > high && c2 > high)) {
            return -1.0f;
        }
    }

    float d[3], e1[3], e2[3], s[3];

    for (int k = 0; k < 3; ++k) {
        d[k] = b[k] - a[k];
        e1[k] = corners[1][k] - corners[0][k];
        e2[k] = corners[2][k] - corners[0][k];
        s[k] = a[k] - corners[0][k];
    }

    const float p[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
    const float det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];

    // Along it, or no triangle.
    if (std::fabs(det) < 1e-7f) {
        return -1.0f;
    }

    constexpr float kEdge = 1e-4f;
    const float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) / det;
    const float q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
    const float v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
    const float t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
    return u >= -kEdge && v >= -kEdge && u + v <= 1.0f + kEdge && t >= 0.0f && t <= 1.0f ? t : -1.0f;
}

// The nearest of `count` triangles on the way from `a` to `b`, and how far along in `at`. Null for none.
// A Triangle has `corners` and `normal`, as OpenRAC's openrac_collision_triangle.
template <class Triangle>
const Triangle* first_on_line(
    const Triangle* triangles, int count, const float a[3], const float b[3], float& at
) {
    const Triangle* first = nullptr;
    at = 2.0f;

    for (int i = 0; i < count; ++i) {
        const float t = meets(triangles[i].corners, a, b);

        if (t >= 0.0f && t < at) {
            at = t;
            first = &triangles[i];
        }
    }

    return first;
}

// Whether there is room to stand at the floor `at` for one `radius` wide and `height` high: no wall in it
// or round it, and nothing over its head. Of the `count` triangles the first `level` are the level's, and
// only they can be over it. A slope it could walk up (its normal `flat` or more up) is no wall.
template <class Triangle>
bool room_for(
    const Triangle* triangles, int count, int level, const float at[3], float radius, float height, float flat
) {
    constexpr int kSides = 8;
    float round[2][kSides][3];  // At the height of its legs and of its chest.

    for (int i = 0; i < kSides; ++i) {
        const float turn = 6.2831853f * static_cast<float>(i) / kSides;

        for (int k = 0; k < 2; ++k) {
            round[k][i][0] = at[0] + radius * std::cos(turn);
            round[k][i][1] = at[1] + radius * std::sin(turn);
            round[k][i][2] = at[2] + height * (k == 0 ? 0.3f : 0.8f);
        }
    }

    const float low[3] = {at[0], at[1], at[2] + 0.3f};
    const float high[3] = {at[0], at[1], at[2] + height};

    for (int n = 0; n < count; ++n) {
        const Triangle& one = triangles[n];

        if (n < level && meets(one.corners, low, high) >= 0.0f) {
            return false;
        }

        if (std::fabs(one.normal[2]) >= flat) {
            continue;
        }

        for (const auto& ring : round) {
            const float middle[3] = {at[0], at[1], ring[0][2]};

            for (int i = 0; i < kSides; ++i) {
                if (meets(one.corners, middle, ring[i]) >= 0.0f
                    || meets(one.corners, ring[i], ring[(i + 1) % kSides]) >= 0.0f) {
                    return false;
                }
            }
        }
    }

    return true;
}

}  // namespace dds
