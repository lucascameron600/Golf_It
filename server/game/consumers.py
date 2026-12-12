import random

from channels.generic.websocket import AsyncWebsocketConsumer


class EchoConsumer(AsyncWebsocketConsumer):
    """Sends every message straight back. Just proves WebSockets work end to end."""

    async def receive(self, text_data=None, bytes_data=None):
        await self.send(text_data=text_data)


# Open rooms: code -> the sockets of the players in it (at most 2). Kept in
# memory, which works because the site runs as one process (see deploy/start.sh).
rooms = {}

# no I or O, so a code can't be misread as 1 or 0
CODE_LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ"


def new_code():
    while True:
        code = "".join(random.choices(CODE_LETTERS, k=4))
        if code not in rooms:
            return code


class RoomConsumer(AsyncWebsocketConsumer):
    """Two player rooms for the game.

    /ws/room/new/  makes a room; the server replies "room ABCD 0" (code, your player number)
    /ws/room/ABCD/ joins it;     the server replies "room ABCD 1"
    Once both are in, both get "start", and every message one player sends is
    passed to the other unchanged (the game's own shots and turns). If either
    player leaves, the other gets "left" and the room closes. Problems come
    back as "error <reason>".
    """

    async def connect(self):
        self.code = None
        await self.accept()
        code = self.scope["url_route"]["kwargs"]["code"].upper()
        if code == "NEW":
            code = new_code()
            rooms[code] = []
        elif code not in rooms:
            await self.fail("No room with that code")
            return
        elif len(rooms[code]) >= 2:
            await self.fail("That room is full")
            return

        self.code = code
        players = rooms[code]
        players.append(self)
        await self.send(text_data=f"room {code} {len(players) - 1}")
        if len(players) == 2:
            for player in players:
                await player.send(text_data="start")

    async def fail(self, reason):
        await self.send(text_data=f"error {reason}")
        await self.close()

    async def receive(self, text_data=None, bytes_data=None):
        if text_data is None:
            return
        for player in rooms.get(self.code, []):
            if player is not self:
                await player.send(text_data=text_data)

    async def disconnect(self, close_code):
        # one player leaving ends the room, so nobody can join a game half way
        players = rooms.pop(self.code, []) if self.code else []
        for player in players:
            if player is not self:
                player.code = None
                await player.send(text_data="left")
