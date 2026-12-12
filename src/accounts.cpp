#include "accounts.h"

#ifdef __EMSCRIPTEN__
#include <cstdlib>
#include <emscripten.h>

// The browser's fetch() does the request (with the login cookie), then turns
// the JSON into short lines like "friend|bob|Offline" and queues them for poll().
EM_JS_DEPS(accounts, "$stringToNewUTF8");

EM_JS(void, accounts_fetch, (const char* pathPtr, const char* fieldPtr, const char* valuePtr), {
    const path = UTF8ToString(pathPtr), field = UTF8ToString(fieldPtr), value = UTF8ToString(valuePtr);
    const inbox = Module.accountsInbox = Module.accountsInbox || [];
    let options = {};
    if (field) {
        // Django wants the csrftoken cookie sent back on every POST
        const token = (document.cookie.match(/csrftoken=([^;]+)/) || [])[1] || "";
        options = { method: "POST", body: new URLSearchParams({ [field]: value }), headers: { "X-CSRFToken": token } };
    }
    fetch(path, options).then(r => r.json()).then(d => {
        if (d.error) { inbox.push("note|" + d.error); return; }
        if (d.ok) { inbox.push(d.friends === false ? "sent" : "refresh"); return; }
        inbox.push("me|" + (d.signedIn ? 1 : 0) + "|" + (d.name || "") + "|" + (d.friendCode || ""));
        for (const f of d.friends || [])
            inbox.push("friend|" + f.name + "|" + (f.lastSeen ? "Last seen " + new Date(f.lastSeen).toLocaleDateString() : "Offline"));
        for (const name of d.requests || []) inbox.push("request|" + name);
    }).catch(() => inbox.push("note|Could not reach the server"));
});

EM_JS(char*, accounts_next, (), {
    const inbox = Module.accountsInbox;
    return inbox && inbox.length ? stringToNewUTF8(inbox.shift()) : 0;
});

void accountsApi::refresh() { accounts_fetch("/api/friends/", "", ""); }
void accountsApi::addFriend(const std::string& code) { accounts_fetch("/api/friends/add/", "code", code.c_str()); }
void accountsApi::acceptFriend(const std::string& name) { accounts_fetch("/api/friends/accept/", "name", name.c_str()); }

void accountsApi::poll(Accounts& accounts, std::string& note) {
    while (char* raw = accounts_next()) {
        std::string line = raw;
        free(raw);
        // split on |
        std::vector<std::string> part;
        size_t start = 0, bar;
        while ((bar = line.find('|', start)) != std::string::npos) { part.push_back(line.substr(start, bar - start)); start = bar + 1; }
        part.push_back(line.substr(start));

        if (part[0] == "me") {  // a fresh list follows
            accounts.signedIn = part[1] == "1";
            accounts.name = part[2];
            accounts.friendCode = part[3];
            accounts.friends.clear();
        } else if (part[0] == "friend") {
            accounts.friends.push_back({ part[1], false, false, part[2] });
        } else if (part[0] == "request") {
            accounts.friends.push_back({ part[1], false, false, "Wants to be your friend", true });
        } else if (part[0] == "note") {
            note = part[1];
        } else if (part[0] == "sent") {
            note = "Friend request sent";
        } else if (part[0] == "refresh") {
            note.clear();
            refresh();
        }
    }
}

#else
// desktop: no website to talk to
void accountsApi::refresh() {}
void accountsApi::addFriend(const std::string&) {}
void accountsApi::acceptFriend(const std::string&) {}
void accountsApi::poll(Accounts&, std::string&) {}
#endif
