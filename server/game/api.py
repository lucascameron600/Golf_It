"""JSON for the game's friends and leaderboard screens (accounts.h in the C++ game).

The game is on the same site, so the login cookie comes along. POSTs need the
csrftoken cookie sent back in an X-CSRFToken header; GET /api/friends/ sets it.
"""
from django.db.models import Q, Sum
from django.http import JsonResponse
from django.views.decorators.csrf import ensure_csrf_cookie
from django.views.decorators.http import require_POST

from .models import Friendship, Game, Hole, Score, User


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
        "style": me.style,
        "ballColor": me.ball_color,
        "trail": me.trail,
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


@require_POST
def save_round(request):
    # a finished round: strokes and par for each hole, in order
    me = request.user
    if not me.is_authenticated:
        return JsonResponse({"error": "Not signed in"}, status=401)
    try:
        strokes = [int(s) for s in request.POST.getlist("strokes")]
        pars = [int(p) for p in request.POST.getlist("pars")]
    except ValueError:
        strokes = []
    if not strokes or len(strokes) != len(pars) or not all(1 <= s <= 30 for s in strokes):
        return JsonResponse({"error": "Bad round"}, status=400)
    holes = [Hole.objects.get_or_create(number=i + 1, par=par)[0] for i, par in enumerate(pars)]
    game = Game.objects.create()
    game.course.set(holes)
    game.players.add(me)
    Score.objects.bulk_create([Score(game=game, user=me, hole=h, strokes=s) for h, s in zip(holes, strokes)])
    return JsonResponse({"ok": True})


def leaderboard(request):
    me = request.user
    # one row per (game, player): total strokes and the par of the holes played
    rounds = (Score.objects.values("game", "user", "user__username")
              .annotate(strokes=Sum("strokes"), par=Sum("hole__par"))
              .order_by())
    rounds = sorted(rounds, key=lambda r: (r["strokes"] - r["par"], r["strokes"]))

    def row(r):
        return {"name": r["user__username"], "toPar": r["strokes"] - r["par"], "strokes": r["strokes"],
                "isYou": r["user"] == me.pk}

    def best_each(rows):
        seen, out = set(), []
        for r in rows:
            if r["user"] not in seen:
                seen.add(r["user"])
                out.append(row(r))
        return out[:8]

    board = {"world": best_each(rounds), "friends": [], "mine": []}
    if me.is_authenticated:
        accepted = Friendship.objects.filter(Q(from_user=me) | Q(to_user=me), accepted=True)
        circle = {me.pk} | {f.to_user_id if f.from_user_id == me.pk else f.from_user_id for f in accepted}
        board["friends"] = best_each([r for r in rounds if r["user"] in circle])
        board["mine"] = [row(r) for r in rounds if r["user"] == me.pk][:8]
    return JsonResponse(board)
