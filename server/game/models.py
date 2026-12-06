from django.contrib.auth.models import AbstractUser
from django.db import models


class User(AbstractUser):
    # username, email, password and login come from AbstractUser
    wins = models.IntegerField(default=0)
    losses = models.IntegerField(default=0)
    points = models.IntegerField(default=0)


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
