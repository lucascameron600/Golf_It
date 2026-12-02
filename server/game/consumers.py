from channels.generic.websocket import AsyncWebsocketConsumer


class EchoConsumer(AsyncWebsocketConsumer):
    """Sends every message straight back. Just proves WebSockets work end to end."""

    async def receive(self, text_data=None, bytes_data=None):
        await self.send(text_data=text_data)
