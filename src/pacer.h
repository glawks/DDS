// SPDX-License-Identifier: GPL-3.0-or-later
//
// When waves come: a build-up, a wave, then a rest, after Left 4 Dead 2's director. No game memory
// here, so it can be tested alone. The numbers to tune are the constants at the top of pacer.cpp.

#pragma once

namespace dds {

class Pacer {
public:
    enum class Phase { Build, Wave, Rest };

    struct Now {
        double level = 0.0;     // The director's, -1 to 1,
        double strength = 1.0;  // and how far its changes go.
        double rate = 1.0;      // Times the wait between waves.
        double health = 1.0;    // Ratchet's, 0 to 1.
        bool ready = false;     // Someone is waiting near him, and he can be attacked.
        int alive = 0;          // Of this wave.
    };

    static constexpr double kNoWaves = -0.6;  // From this level down none come.

    // From the start: a new level, or a respawn.
    void reset();

    // What happened to the player.
    void hurt(double share_of_max_health);
    void killed();

    // A wave as soon as one can come, whatever the difficulty or his health.
    void ask() { m_asked = true; }

    // `seconds` more of play. True when one more enemy should come now: answer with came() or
    // nobody().
    bool step(double seconds, const Now& now);
    void came();    // One did.
    void nobody();  // None could: the wave is as big as it gets.

    Phase phase() const { return m_phase; }
    double wait() const;  // Seconds left of the build-up or the rest.
    int sent() const { return m_sent; }

    // Enemies in a wave, and seconds of build-up before one. None (0) when the game is easing off.
    static int size(double level, double strength);
    static double build_up(double level, double rate);

private:
    void rest();

    Phase m_phase = Phase::Build;
    double m_time = 0.0;    // In this phase.
    double m_gap = 0.0;     // Until the next enemy of the wave.
    double m_need = 0.0;    // The build-up that is due.
    double m_tension = 0.0; // How hard the fighting is now, 0 to 1.
    int m_size = 0;
    int m_sent = 0;
    bool m_full = false;    // The whole wave came, or all that could.
    bool m_asked = false;
};

}  // namespace dds
