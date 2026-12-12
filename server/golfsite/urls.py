from django.urls import path

from game import api, views

urlpatterns = [
    path("", views.index),
    path("about/", views.about),
    path("join/", views.join),
    path("login/", views.user_login),
    path("logout/", views.user_logout),
    path("account/", views.account),
    path("api/friends/", api.friends),
    path("api/friends/add/", api.add_friend),
    path("api/friends/accept/", api.accept_friend),
    path("api/rounds/", api.save_round),
    path("api/leaderboard/", api.leaderboard),
]
