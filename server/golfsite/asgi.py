"""Entry point for the server: plain web pages go to Django, WebSockets to Channels."""
import os

from django.core.asgi import get_asgi_application

os.environ.setdefault("DJANGO_SETTINGS_MODULE", "golfsite.settings")
# Django has to be set up before anything that imports models (like consumers)
django_app = get_asgi_application()

from django.conf import settings  # noqa: E402

if settings.DEBUG:
    # on your own computer there's no nginx, so Django serves /static/ itself
    from django.contrib.staticfiles.handlers import ASGIStaticFilesHandler
    django_app = ASGIStaticFilesHandler(django_app)

from channels.routing import ProtocolTypeRouter, URLRouter  # noqa: E402
from channels.security.websocket import AllowedHostsOriginValidator  # noqa: E402
from django.urls import path  # noqa: E402

from game.consumers import EchoConsumer, RoomConsumer  # noqa: E402

application = ProtocolTypeRouter({
    "http": django_app,
    # only accept sockets opened by pages on our own site (ALLOWED_HOSTS)
    "websocket": AllowedHostsOriginValidator(URLRouter([
        path("ws/echo/", EchoConsumer.as_asgi()),
        # two player rooms: "new" makes one, a code joins one
        path("ws/room/<str:code>/", RoomConsumer.as_asgi()),
    ])),
})
