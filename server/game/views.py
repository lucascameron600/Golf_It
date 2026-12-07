from django.contrib.auth import authenticate, login, logout
from django.shortcuts import redirect, render

from .forms import JoinForm, LoginForm


def index(request):
    return render(request, "game/index.html")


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
