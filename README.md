# Snake Xenzia

A small terminal-based Snake Xenzia game written in C++17. It uses only the
standard library and POSIX terminal input, so it runs in macOS and Linux
terminals.

## Build and play

```sh
clang++ -std=c++17 -Wall -Wextra -pedantic main.cpp -o snake
./snake
```

- Move with **W/A/S/D** or the arrow keys.
- Press **Space** to pause or resume.
- Press **Q** to quit.
- After game over, press **R** to restart.

The snake grows when it eats `*`. Hitting a wall or the snake's own body ends
the game.
