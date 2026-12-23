#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <termios.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <sys/select.h>

namespace {

constexpr int kWidth = 32;
constexpr int kHeight = 18;

struct Point {
    int x;
    int y;

    bool operator==(const Point& other) const {
        return x == other.x && y == other.y;
    }
};

enum class Direction { Up, Down, Left, Right };

class TerminalMode {
public:
    TerminalMode() {
        if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
            throw std::runtime_error("Run this game in a terminal.");
        }
        if (tcgetattr(STDIN_FILENO, &original_) == -1) {
            throw std::runtime_error("Could not read terminal settings.");
        }

        termios raw = original_;
        raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) {
            throw std::runtime_error("Could not enable game input mode.");
        }
        active_ = true;
    }

    ~TerminalMode() {
        if (active_) {
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_);
        }
        std::cout << "\033[0m\033[?25h" << std::flush;
    }

    TerminalMode(const TerminalMode&) = delete;
    TerminalMode& operator=(const TerminalMode&) = delete;

private:
    termios original_{};
    bool active_ = false;
};

class SnakeGame {
public:
    SnakeGame() : random_(std::random_device{}()) {
        restart();
    }

    bool handleKey(char key) {
        switch (key) {
            case 'q':
            case 'Q':
                return false;
            case 'w':
            case 'W':
                setDirection(Direction::Up);
                break;
            case 's':
            case 'S':
                setDirection(Direction::Down);
                break;
            case 'a':
            case 'A':
                setDirection(Direction::Left);
                break;
            case 'd':
            case 'D':
                setDirection(Direction::Right);
                break;
            case ' ':
                if (!gameOver_) {
                    paused_ = !paused_;
                }
                break;
            case 'r':
            case 'R':
                if (gameOver_) {
                    restart();
                }
                break;
            default:
                break;
        }
        return true;
    }

    void handleArrow(char key) {
        switch (key) {
            case 'A': setDirection(Direction::Up); break;
            case 'B': setDirection(Direction::Down); break;
            case 'D': setDirection(Direction::Left); break;
            case 'C': setDirection(Direction::Right); break;
            default: break;
        }
    }

    void update() {
        if (paused_ || gameOver_) {
            return;
        }

        direction_ = nextDirection_;
        Point next = snake_.front();
        switch (direction_) {
            case Direction::Up: --next.y; break;
            case Direction::Down: ++next.y; break;
            case Direction::Left: --next.x; break;
            case Direction::Right: ++next.x; break;
        }

        const bool eating = next == food_;
        const std::size_t bodyLength = snake_.size() - (eating ? 0U : 1U);
        if (next.x < 0 || next.x >= kWidth || next.y < 0 || next.y >= kHeight ||
            std::find(snake_.begin(), snake_.begin() + bodyLength, next) !=
                snake_.begin() + bodyLength) {
            gameOver_ = true;
            return;
        }

        snake_.insert(snake_.begin(), next);
        if (eating) {
            score_ += 10;
            placeFood();
        } else {
            snake_.pop_back();
        }
    }

    void render() const {
        std::string screen = "\033[H";
        screen += "\033[1;36m XENZIA SNAKE \033[0m  Score: " +
                  std::to_string(score_) + "   (WASD/arrows move, Space pause, Q quit)\n";
        screen += '+' + std::string(kWidth, '-') + "+\n";

        for (int y = 0; y < kHeight; ++y) {
            screen += '|';
            for (int x = 0; x < kWidth; ++x) {
                const Point cell{x, y};
                if (cell == snake_.front()) {
                    screen += "\033[1;32m@\033[0m";
                } else if (cell == food_) {
                    screen += "\033[1;31m*\033[0m";
                } else if (std::find(snake_.begin() + 1, snake_.end(), cell) !=
                           snake_.end()) {
                    screen += "\033[32mo\033[0m";
                } else {
                    screen += ' ';
                }
            }
            screen += "|\n";
        }
        screen += '+' + std::string(kWidth, '-') + "+\n";

        if (gameOver_) {
            screen += "\033[1;31mGame over!\033[0m Press R to play again or Q to quit.\n";
        } else if (paused_) {
            screen += "\033[1;33mPaused.\033[0m Press Space to resume.\n";
        }
        std::cout << screen << std::flush;
    }

    int delayMilliseconds() const {
        return std::max(55, 120 - score_ / 10 * 3);
    }

private:
    void setDirection(Direction direction) {
        const bool opposite =
            (direction_ == Direction::Up && direction == Direction::Down) ||
            (direction_ == Direction::Down && direction == Direction::Up) ||
            (direction_ == Direction::Left && direction == Direction::Right) ||
            (direction_ == Direction::Right && direction == Direction::Left);
        if (!opposite) {
            nextDirection_ = direction;
        }
    }

    void placeFood() {
        std::vector<Point> emptyCells;
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 0; x < kWidth; ++x) {
                const Point cell{x, y};
                if (std::find(snake_.begin(), snake_.end(), cell) == snake_.end()) {
                    emptyCells.push_back(cell);
                }
            }
        }
        if (emptyCells.empty()) {
            gameOver_ = true;
            return;
        }
        std::uniform_int_distribution<std::size_t> pick(0, emptyCells.size() - 1);
        food_ = emptyCells[pick(random_)];
    }

    void restart() {
        snake_ = {{kWidth / 2, kHeight / 2},
                  {kWidth / 2 - 1, kHeight / 2},
                  {kWidth / 2 - 2, kHeight / 2}};
        direction_ = Direction::Right;
        nextDirection_ = Direction::Right;
        score_ = 0;
        gameOver_ = false;
        paused_ = false;
        placeFood();
    }

    std::vector<Point> snake_;
    Point food_{};
    Direction direction_ = Direction::Right;
    Direction nextDirection_ = Direction::Right;
    int score_ = 0;
    bool gameOver_ = false;
    bool paused_ = false;
    std::mt19937 random_;
};

void readInput(SnakeGame& game, bool& running) {
    static int escapeState = 0;
    while (running) {
        fd_set input;
        FD_ZERO(&input);
        FD_SET(STDIN_FILENO, &input);
        timeval timeout{0, 0};
        const int ready = select(STDIN_FILENO + 1, &input, nullptr, nullptr, &timeout);
        if (ready <= 0) {
            return;
        }

        char key = 0;
        if (read(STDIN_FILENO, &key, 1) != 1) {
            return;
        }
        if (escapeState == 0) {
            escapeState = key == '\033' ? 1 : 0;
            if (key != '\033') {
                running = game.handleKey(key);
            }
        } else if (escapeState == 1) {
            escapeState = key == '[' ? 2 : 0;
        } else {
            escapeState = 0;
            game.handleArrow(key);
        }
    }
}

}  // namespace

int main() {
    try {
        TerminalMode terminal;
        SnakeGame game;
        bool running = true;
        std::cout << "\033[2J\033[H\033[?25l";
        while (running) {
            readInput(game, running);
            game.update();
            game.render();
            std::this_thread::sleep_for(
                std::chrono::milliseconds(game.delayMilliseconds()));
        }
        std::cout << "\033[0m\n";
    } catch (const std::exception& error) {
        std::cerr << "Snake Xenzia: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
