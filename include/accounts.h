#ifndef ACCOUNTS_H
#define ACCOUNTS_H
#include <string>
#include <vector>

// Templates for the main screen's LEADERBOARD and FRIENDS pages.
//
// Both pages are already laid out in golf_main.cpp (menuPage 3 and 4). Until
// players can make accounts, signedIn stays false: the pages show placeholder
// rows and greyed-out buttons, and the main screen tags them SOON.
//
// To fill them in once account creation is set up:
//   1. sign the player in and set signedIn, name and friendCode
//   2. fill leaderboard[] and friends from the backend (golf_main.cpp keeps one
//      Accounts called `accounts`; refresh it when a page opens)
//   3. hook up the buttons marked "TODO(accounts)" in golf_main.cpp
// Nothing else needs to change: the pages draw whatever is in these lists.

struct LeaderboardRow {
    std::string name;     // as it shows on the board
    int toPar = 0;        // strokes over (+) or under (-) the course's par
    int strokes = 0;      // total for the round
    bool isYou = false;   // this player's own row, highlighted
};

struct Friend {
    std::string name;
    bool online = false;
    bool inRoom = false;   // already in a game, so no invite button
    std::string lastSeen;  // shown when offline, e.g. "2 days ago"
};

struct Accounts {
    bool signedIn = false;
    std::string name;        // the signed-in player
    std::string friendCode;  // what a friend types to add this player
    // the leaderboard's tabs, best round first:
    // 0 = everyone, 1 = friends, 2 = this player's own best rounds
    std::vector<LeaderboardRow> leaderboard[3];
    std::vector<Friend> friends;
};

#endif
