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
    bool request = false;  // hasn't been accepted yet: they asked to be your friend
};

struct Accounts {
    bool signedIn = false;
    std::string name;        // the signed-in player
    std::string friendCode;  // what a friend types to add this player
    // picked on the website's account page
    std::string style = "balanced";  // power, shaper, balanced or short
    std::string ballColor = "white";
    std::string trail = "red";       // the shot tracer: red, white, gold or off
    // the leaderboard's tabs, best round first:
    // 0 = everyone, 1 = friends, 2 = this player's own best rounds
    std::vector<LeaderboardRow> leaderboard[3];
    std::vector<Friend> friends;
};

// Talks to the website's /api/friends/ (server/game/api.py). Replies arrive
// between frames, so call poll() every frame to apply them. Browser version
// only; on the desktop these do nothing and signedIn stays false.
namespace accountsApi {
    void refresh();                                  // ask for your code, friends and requests
    void addFriend(const std::string& code);
    void acceptFriend(const std::string& name);
    void refreshLeaderboard();                       // fills accounts.leaderboard
    // a finished round goes on the board (only when signed in)
    void saveRound(const std::vector<int>& strokes, const std::vector<int>& pars);
    void poll(Accounts& accounts, std::string& note); // note gets errors and "request sent"
}

#endif
