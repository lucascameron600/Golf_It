from django.urls import path

from game import views

urlpatterns = [
    path("", views.index),
    path("join/", views.join),
    path("login/", views.user_login),
    path("logout/", views.user_logout),
    path("account/", views.account),
]
