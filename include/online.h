#ifndef ONLINE_H
#define ONLINE_H
#include <string>

// Online two player: one WebSocket to the website's room server
// (server/game/consumers.py). Messages are short lines of text, like
// "room ABCD 0" from the server or "shot ..." between the players.
// WebSockets come with the browser, so only the web build is online; on the
// desktop available() is false and the game offers same-computer play instead.
namespace online {
    bool available();
    void connect(const std::string& code);  // "new" makes a room, a code joins one
    void send(const std::string& message);
    bool receive(std::string& message);     // the next message, false if none is waiting.
                                            // "closed" means the connection dropped
    void disconnect();
}

#endif
