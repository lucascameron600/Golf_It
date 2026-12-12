from django.contrib.auth import authenticate, login, logout, update_session_auth_hash
from django.contrib.auth.decorators import login_required
from django.contrib.auth.forms import PasswordChangeForm
from django.shortcuts import redirect, render

from .forms import AccountForm, JoinForm, LoginForm, PlayerForm
from .models import User


def index(request):
    return render(request, "game/index.html")


def about(request):
    return render(request, "game/about.html")


def join(request):
    join_form = JoinForm(request.POST or None)
    if join_form.is_valid():
        user = join_form.save(commit=False)
        user.set_password(join_form.cleaned_data["password"])
        user.save()
        return redirect("/login/")
    return render(request, "game/join.html", {"join_form": join_form})


def user_login(request):
    login_form = LoginForm(request.POST or None)
    if login_form.is_valid():
        user = authenticate(username=login_form.cleaned_data["username"],
                            password=login_form.cleaned_data["password"])
        if user:
            login(request, user)
            return redirect("/")
        print("Failed login for username: {}".format(login_form.cleaned_data["username"]))
        login_form.add_error(None, "Wrong username or password.")
    return render(request, "game/login.html", {"login_form": login_form})


def user_logout(request):
    logout(request)
    return redirect("/")


@login_required(login_url="/login/")
def account(request):
    # a copy of the user, so a bad edit doesn't change the name shown in the header
    profile_form = AccountForm(instance=User.objects.get(pk=request.user.pk))
    password_form = PasswordChangeForm(request.user)
    player_form = PlayerForm(instance=request.user)
    if "save_player" in request.POST:
        player_form = PlayerForm(request.POST, instance=User.objects.get(pk=request.user.pk))
        if player_form.is_valid():
            player_form.save()
            return redirect("/account/")
    elif "save_profile" in request.POST:
        profile_form = AccountForm(request.POST, instance=User.objects.get(pk=request.user.pk))
        if profile_form.is_valid():
            profile_form.save()
            return redirect("/account/")
    elif "change_password" in request.POST:
        password_form = PasswordChangeForm(request.user, request.POST)
        if password_form.is_valid():
            # stay logged in with the new password
            update_session_auth_hash(request, password_form.save())
            return redirect("/account/")
    return render(request, "game/account.html",
                  {"profile_form": profile_form, "password_form": password_form, "player_form": player_form})
