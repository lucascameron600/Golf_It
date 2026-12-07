#include "online.h"

#ifdef __EMSCRIPTEN__
#include <deque>
#include <emscripten.h>
#include <emscripten/websocket.h>

// Messages arrive between frames (the browser calls onMessage), so they wait
// in the inbox until the game asks for them.
static EMSCRIPTEN_WEBSOCKET_T sock = 0;
static std::deque<std::string> inbox;

static bool onMessage(int, const EmscriptenWebSocketMessageEvent* e, void*) {
    if (e->isText) inbox.emplace_back((const char*)e->data);  // text arrives with a 0 on the end
    return true;
}

static bool onClose(int, const EmscriptenWebSocketCloseEvent*, void*) {
    inbox.emplace_back("closed");
    return true;
}

bool online::available() { return emscripten_websocket_is_supported(); }

void online::connect(const std::string& code) {
    disconnect();
    // same server as the page: wss:// on the HTTPS site, ws:// on localhost
    std::string secure = emscripten_run_script_string("location.protocol");
    std::string host = emscripten_run_script_string("location.host");
    std::string url = (secure == "https:" ? "wss://" : "ws://") + host + "/ws/room/" + code + "/";
    EmscriptenWebSocketCreateAttributes attr;
    emscripten_websocket_init_create_attributes(&attr);
    attr.url = url.c_str();
    sock = emscripten_websocket_new(&attr);
    if (sock <= 0) {
        sock = 0;
        inbox.emplace_back("closed");
        return;
    }
    emscripten_websocket_set_onmessage_callback(sock, nullptr, onMessage);
    emscripten_websocket_set_onclose_callback(sock, nullptr, onClose);
}

void online::send(const std::string& message) {
    if (sock) emscripten_websocket_send_utf8_text(sock, message.c_str());
}

bool online::receive(std::string& message) {
    if (inbox.empty()) return false;
    message = inbox.front();
    inbox.pop_front();
    return true;
}

void online::disconnect() {
    if (sock) {
        emscripten_websocket_close(sock, 1000, "");
        emscripten_websocket_delete(sock);  // no more callbacks, so no "closed" for this one
        sock = 0;
    }
    inbox.clear();
}

#else
// desktop: no WebSockets
bool online::available() { return false; }
void online::connect(const std::string&) {}
void online::send(const std::string&) {}
bool online::receive(std::string&) { return false; }
void online::disconnect() {}
#endif
