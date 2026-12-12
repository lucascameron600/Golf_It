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

# Controls

- **Swing**: click anywhere on the course and drag down (how far = power, the red mark is
  full), then push back up past where you clicked. Let go before that to cancel.
  Take about 3x as long going back as coming through; leaning the push left/right
  starts the ball that way.
- **Aim**: A / D, the arrow keys, or right-drag. After each shot the aim turns to the flag.
- **Target ring**: where the shot comes down, sized to how far a good swing can stray
  with that club. It doesn't show the bounce or roll. Putts only get a ring at how far
  the putt would roll on flat ground, so you have to read the break yourself.
- Q / E clubs, scroll zoom, F free view, hold C overview, R restart hole, Esc menu.

# The course

Six holes, par 24, every green raised on a plateau (`Stamp::plateau` in golf.cpp, also
in the level editor). Short of a green, the bank sends the ball back down. Long, it drops
off the back. Green tops are tilted 1-2%, so putts break.

| # | Name | Par | Yards | What makes it hard |
|---|------|-----|-------|--------------------|
| 1 | Overlook | 4 | 388 | high tee, rolls in the landing zone, green tilted back to front |
| 2 | The Table | 3 | 169 | green on a 4 m mesa over a hollow, pin near the left edge |
| 3 | Ridgeback | 5 | 510 | dogleg left, ridge at the end of the drive, reachable over the corner |
| 4 | Sidewinder | 4 | 435 | dogleg right, fairway leans toward the corner bunker, steep false front |
| 5 | Pulpit | 3 | 136 | high tee to a small high green ringed with sand, pin over the false front |
| 6 | Homeward | 5 | 559 | uphill, cross bunkers, two-tier green with the pin on the top shelf |

To try online play on your own computer, build and run the website image (see
`server/DEPLOY.md`), open http://localhost:8080 in two browser windows, make a room
in one and join it from the other.

Room server tests: `cd server` then `python manage.py test game`

# TODO

- We should make a agents.md file 

# NOTES

- build any new features on a different branch main branch should only be for fully tested code
