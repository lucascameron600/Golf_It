"""Settings for the Golf It website (Django + Channels)."""
import os
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent.parent

# The defaults are for running on your own computer. On Cloud Run, set
# DJANGO_SECRET_KEY and leave DJANGO_DEBUG unset so visitors never see debug pages.
SECRET_KEY = os.environ.get("DJANGO_SECRET_KEY", "dev-only-not-secret")
DEBUG = os.environ.get("DJANGO_DEBUG") == "1"
# ".run.app" matches any Cloud Run URL, so we don't need to know ours ahead of time
ALLOWED_HOSTS = ["localhost", "127.0.0.1", ".run.app"]
# nginx drops the port and Cloud Run's https ends before nginx, so Django can't
# match a form's origin on its own. These are the pages allowed to post forms.
CSRF_TRUSTED_ORIGINS = ["http://localhost:8080", "https://*.run.app"]

INSTALLED_APPS = [
    "django.contrib.auth",
    "django.contrib.contenttypes",
    "django.contrib.sessions",
    "django.contrib.staticfiles",
    "game",
]

AUTH_USER_MODEL = "game.User"

MIDDLEWARE = [
    "django.middleware.security.SecurityMiddleware",
    "django.contrib.sessions.middleware.SessionMiddleware",
    "django.middleware.common.CommonMiddleware",
    "django.middleware.csrf.CsrfViewMiddleware",
    "django.contrib.auth.middleware.AuthenticationMiddleware",
]

ROOT_URLCONF = "golfsite.urls"
ASGI_APPLICATION = "golfsite.asgi.application"

TEMPLATES = [{
    "BACKEND": "django.template.backends.django.DjangoTemplates",
    "APP_DIRS": True,  # looks in game/templates/
    "OPTIONS": {"context_processors": ["django.template.context_processors.request"]},  # pages can use request.user
}]

DATABASES = {
    "default": {
        "ENGINE": "django.db.backends.sqlite3",
        "NAME": BASE_DIR / "db.sqlite3",
    }
}

STATIC_URL = "static/"
# collectstatic copies every app's static/ folder here, and nginx serves it from there
STATIC_ROOT = BASE_DIR / "staticfiles"
