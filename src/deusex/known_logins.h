#pragma once

#include <string>
#include <vector>

namespace dx::knownlogins {
    // Which texts and conversations give away which logins, PINs and door codes, from the
    // generated union table in assets/deusex/known_logins.tsv, and which of them the player
    // has read or heard in the game being played. Sources are named "text:<name>" for
    // datacubes, books, newspapers, emails and bulletins, and "con:<name>" for conversations.
    // The table contains source-backed discoverable rows plus deduced computer logins.

    struct Credential {
        std::string account;
        // Password/PIN/door code expected by the variant that produced this row. The loaded
        // map machine's current value must match for the row to count.
        std::string expected;
    };

    // Records a source as read or heard (reading.h watches for them). The set is part of the
    // game state (game_state.h), so it is saved and loaded with the game.
    void markRead(const std::string& source);
    // The learned entries on a machine, in table order, with their expected values. map is
    // the map's file name and machine the actor name.
    std::vector<Credential> knownCredentials(const std::string& map, const std::string& machine);
    // The accounts on a machine that the player has learnt, in table order; for a keypad, an
    // empty string when its code is known.
    std::vector<std::string> knownAccounts(const std::string& map, const std::string& machine);
    // Whether a keypad's current code matches a learned source-backed row.
    bool keypadKnown(const std::string& map, const std::string& machine, const std::string& code);
}
