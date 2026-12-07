"""JSON for the game's friends screen (accounts.h in the C++ game).

The game is on the same site, so the login cookie comes along. POSTs need the
csrftoken cookie sent back in an X-CSRFToken header; GET /api/friends/ sets it.
"""
from django.db.models import Q
from django.http import JsonResponse
from django.views.decorators.csrf import ensure_csrf_cookie
from django.views.decorators.http import require_POST

from .models import Friendship, User


@ensure_csrf_cookie
def friends(request):
    me = request.user
    if not me.is_authenticated:
        return JsonResponse({"signedIn": False})
    accepted = Friendship.objects.filter(Q(from_user=me) | Q(to_user=me), accepted=True)
    others = [f.to_user if f.from_user == me else f.from_user for f in accepted]
    waiting = Friendship.objects.filter(to_user=me, accepted=False)
    return JsonResponse({
        "signedIn": True,
        "name": me.username,
        "friendCode": me.friend_code,
        "friends": [{"name": u.username, "lastSeen": u.last_seen} for u in others],
        "requests": [f.from_user.username for f in waiting],
    })


@require_POST
def add_friend(request):
    me = request.user
    if not me.is_authenticated:
        return JsonResponse({"error": "Not signed in"}, status=401)
    them = User.objects.filter(friend_code=request.POST.get("code", "")).first()
    if them is None or them == me:
        return JsonResponse({"error": "No player with that code"}, status=404)
    if Friendship.objects.filter(Q(from_user=me, to_user=them) | Q(from_user=them, to_user=me), accepted=True).exists():
        return JsonResponse({"error": "Already friends"}, status=400)
    # they already asked us, so adding them back accepts it
    if Friendship.objects.filter(from_user=them, to_user=me).update(accepted=True):
        return JsonResponse({"ok": True, "friends": True})
    Friendship.objects.get_or_create(from_user=me, to_user=them)
    return JsonResponse({"ok": True, "friends": False})


@require_POST
def accept_friend(request):
    me = request.user
    if not me.is_authenticated:
        return JsonResponse({"error": "Not signed in"}, status=401)
    if not Friendship.objects.filter(from_user__username=request.POST.get("name", ""), to_user=me).update(accepted=True):
        return JsonResponse({"error": "No request from that player"}, status=404)
    return JsonResponse({"ok": True})
