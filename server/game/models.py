import random

from django.contrib.auth.models import AbstractUser
from django.db import models


class User(AbstractUser):
    # username, email, password and login come from AbstractUser
    wins = models.IntegerField(default=0)
    losses = models.IntegerField(default=0)
    points = models.IntegerField(default=0)
    friend_code = models.CharField(max_length=8, unique=True, null=True)  # what a friend types to add you
    last_seen = models.DateTimeField(null=True)

    def save(self, *args, **kwargs):
        while not self.friend_code:
            code = "".join(random.choices("0123456789", k=8))
            if not User.objects.filter(friend_code=code).exists():
                self.friend_code = code
        super().save(*args, **kwargs)


class Friendship(models.Model):
    # a friend request until the other player accepts it
    from_user = models.ForeignKey(User, related_name="sent", on_delete=models.CASCADE)
    to_user = models.ForeignKey(User, related_name="received", on_delete=models.CASCADE)
    accepted = models.BooleanField(default=False)

    class Meta:
        unique_together = ("from_user", "to_user")


class Hole(models.Model):
    number = models.IntegerField()
    par = models.IntegerField()


class Game(models.Model):
    course = models.ManyToManyField(Hole)
    players = models.ManyToManyField(User)


class Score(models.Model):
    # one row per (game, user, hole): the key is the tuple, strokes is the value
    game = models.ForeignKey(Game, on_delete=models.CASCADE)
    user = models.ForeignKey(User, on_delete=models.CASCADE)
    hole = models.ForeignKey(Hole, on_delete=models.CASCADE)
    strokes = models.IntegerField()

    class Meta:
        unique_together = ("game", "user", "hole")
