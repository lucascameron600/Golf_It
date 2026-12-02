# One image with the whole website: the game compiled for the browser,
# nginx in front, and gunicorn running Django behind it.
# Build from the top of the repo:  docker build --platform linux/amd64 -t golf-it .

# ---------- stage 1: compile the C++ game to WebAssembly ----------
# $BUILDPLATFORM = your own computer's chip, so this runs at full speed on a Mac.
# What it makes (.js, .wasm, .data) runs in any browser, whatever the server's chip.
FROM --platform=$BUILDPLATFORM emscripten/emsdk:7.0.1 AS game

# GLM (the math library, headers only) and the HUD's bold font aren't in this image
RUN git clone --quiet --depth 1 --branch 1.0.1 https://github.com/g-truc/glm.git /opt/glm \
    && apt-get update \
    && apt-get install -y --no-install-recommends fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /golf
COPY include include
COPY libs libs
COPY data data
COPY web web
COPY src src
RUN make -C src web   # writes web/build/golf.js, golf.wasm, golf.data

# ---------- stage 2: the website ----------
FROM python:3.12-slim

# nginx from Debian; drop its default site, which would also try to use port 80
RUN apt-get update \
    && apt-get install -y --no-install-recommends nginx \
    && rm -rf /var/lib/apt/lists/* /etc/nginx/sites-enabled/default

WORKDIR /app

# packages first, so changing our code doesn't reinstall them on every build
COPY server/requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY server/ .
# the game from stage 1 becomes one of the site's static files
COPY --from=game /golf/web/build/ game/static/game/
# gather the static files into /app/staticfiles for nginx
RUN python manage.py collectstatic --noinput
COPY server/deploy/nginx.conf /etc/nginx/conf.d/golf.conf

EXPOSE 8080
# run through bash so it works even if the file lost its "executable" mark (e.g. built on Windows)
CMD ["bash", "/app/deploy/start.sh"]
