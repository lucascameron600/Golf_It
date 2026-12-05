"""Tests for the two player rooms. Run from server/:  python manage.py test game

They talk to the real WebSocket routing in golfsite/asgi.py. asgiref's
communicator is used instead of channels.testing, which needs daphne.
"""
from asgiref.testing import ApplicationCommunicator
from django.test import SimpleTestCase

from game import consumers
from golfsite.asgi import application


class Player:
    """One browser's WebSocket to the server."""

    def __init__(self, path):
        self.socket = ApplicationCommunicator(application, {
            "type": "websocket",
            "path": path,
            "headers": [(b"host", b"localhost"), (b"origin", b"http://localhost")],
            "query_string": b"",
            "subprotocols": [],
        })

    async def connect(self):
        await self.socket.send_input({"type": "websocket.connect"})
        assert (await self.socket.receive_output())["type"] == "websocket.accept"

    async def send(self, text):
        await self.socket.send_input({"type": "websocket.receive", "text": text})

    async def receive(self):
        """The next text from the server, or "closed" when it hangs up."""
        event = await self.socket.receive_output(timeout=1)
        return event["text"] if event["type"] == "websocket.send" else "closed"

    async def nothing_waiting(self):
        return await self.socket.receive_nothing()

    async def leave(self):
        await self.socket.send_input({"type": "websocket.disconnect", "code": 1000})
        await self.socket.wait(timeout=1)


async def open_room():
    """Player 1 makes a room and player 2 joins it. Returns both and the code."""
    host = Player("/ws/room/new/")
    await host.connect()
    reply = (await host.receive()).split()
    assert reply[0] == "room" and reply[2] == "0", reply
    code = reply[1]
    guest = Player(f"/ws/room/{code.lower()}/")  # codes work in any case
    await guest.connect()
    assert await guest.receive() == f"room {code} 1"
    assert await host.receive() == "start"
    assert await guest.receive() == "start"
    return host, guest, code


class RoomTests(SimpleTestCase):
    def setUp(self):
        consumers.rooms.clear()

    async def test_make_and_join_a_room(self):
        host, guest, code = await open_room()
        self.assertEqual(len(code), 4)
        self.assertEqual(len(consumers.rooms[code]), 2)
        await host.leave()
        await guest.leave()

    async def test_messages_go_to_the_other_player_only(self):
        host, guest, _ = await open_room()
        await host.send("shot 0.5 1")
        self.assertEqual(await guest.receive(), "shot 0.5 1")
        self.assertTrue(await host.nothing_waiting())
        await guest.send("next 1")
        self.assertEqual(await host.receive(), "next 1")
        await host.leave()
        await guest.leave()

    async def test_unknown_code(self):
        player = Player("/ws/room/ZZZZ/")
        await player.connect()
        self.assertEqual(await player.receive(), "error No room with that code")
        self.assertEqual(await player.receive(), "closed")

    async def test_room_is_full(self):
        host, guest, code = await open_room()
        third = Player(f"/ws/room/{code}/")
        await third.connect()
        self.assertEqual(await third.receive(), "error That room is full")
        self.assertEqual(await third.receive(), "closed")
        await host.leave()
        await guest.leave()

    async def test_leaving_ends_the_room(self):
        host, guest, code = await open_room()
        await guest.leave()
        self.assertEqual(await host.receive(), "left")
        self.assertNotIn(code, consumers.rooms)
        late = Player(f"/ws/room/{code}/")
        await late.connect()
        self.assertEqual(await late.receive(), "error No room with that code")
        await host.leave()

    async def test_host_leaving_before_anyone_joins(self):
        host = Player("/ws/room/new/")
        await host.connect()
        code = (await host.receive()).split()[1]
        await host.leave()
        self.assertNotIn(code, consumers.rooms)
