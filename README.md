# Instructions for build
- Im currently running on Msys2 UCRT64
- needs gcc compiler and glm 

- cd into src then **make** should build **golf.exe** and **editor.exe**

# Game modes

The game opens on a main screen:

- **Solo**: play the course on your own.
- **Two Player**: take turns, one shot each, then move to the next hole together.
  - **Create room / Join** (browser version only): one player makes a room and gets a
    4-letter code, the other types the code and joins. They play over a WebSocket to the
    site's room server (`server/game/consumers.py`). Each browser replays the other
    player's shots with the same physics, so both screens stay the same.
  - **Same computer**: both players share one mouse. This is the only two player option
    in the desktop build, which has no WebSockets.

To try online play on your own computer, build and run the website image (see
`server/DEPLOY.md`), open http://localhost:8080 in two browser windows, make a room
in one and join it from the other.

Room server tests: `cd server` then `python manage.py test game`

# TODO

- We should make a agents.md file 

# NOTES

- build any new features on a different branch main branch should only be for fully tested code
