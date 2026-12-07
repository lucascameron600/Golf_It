#!/bin/bash
# Starts both programs in the container: gunicorn (Django) and nginx in front of it.

# The database starts empty in every new container, so make its tables first
python manage.py migrate --noinput

# One worker process: it's async, so it handles many players at once, and
# later game state kept in memory stays in one place.
gunicorn golfsite.asgi:application \
    --worker-class uvicorn_worker.UvicornWorker \
    --workers 1 \
    --bind 127.0.0.1:8000 &

nginx -g "daemon off;" &

# If either one stops, stop the container too, so Cloud Run restarts it
# instead of leaving half a website running.
wait -n
exit $?
