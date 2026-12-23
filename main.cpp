#include <algorithm>  // Provides std::find and std::max for game logic.
#include <chrono>  // Provides durations used to pace the game loop.
#include <cstdlib>  // Provides EXIT_SUCCESS and EXIT_FAILURE.
#include <iostream>  // Provides console output and error streams.
#include <random>  // Provides the random generator used to place food.
#include <stdexcept>  // Provides runtime_error for terminal setup failures.
#include <string>  // Provides strings used to assemble the rendered screen.
#include <termios.h>  // Provides POSIX terminal configuration structures.
#include <thread>  // Provides sleep_for to control game speed.
#include <unistd.h>  // Provides terminal checks and low-level input functions.
#include <vector>  // Provides storage for the snake and available food cells.
#include <sys/select.h>  // Provides select for non-blocking keyboard polling.

namespace {  // Keeps game implementation details local to this source file.

constexpr int kWidth = 32;  // Sets the number of playable columns.
constexpr int kHeight = 18;  // Sets the number of playable rows.

struct Point {  // Represents one cell in the game grid.
    int x;  // Stores the horizontal cell coordinate.
    int y;  // Stores the vertical cell coordinate.

    bool operator==(const Point& other) const {  // Enables direct cell comparisons.
        return x == other.x && y == other.y;  // Points match only when both coordinates match.
    }  // Ends the point-equality comparison.
};  // Ends the grid-coordinate structure.

enum class Direction { Up, Down, Left, Right };  // Lists the four possible movement directions.

class TerminalMode {  // Temporarily configures the terminal for real-time input.
public:  // Exposes construction while keeping saved settings private.
    TerminalMode() {  // Saves the current settings and enables raw keyboard input.
        if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {  // Requires interactive terminal input and output.
            throw std::runtime_error("Run this game in a terminal.");  // Reports unsupported redirected I/O.
        }  // Ends the interactive-terminal validation.
        if (tcgetattr(STDIN_FILENO, &original_) == -1) {  // Reads terminal settings so they can be restored.
            throw std::runtime_error("Could not read terminal settings.");  // Reports a settings-read failure.
        }  // Ends the terminal-settings read check.

        termios raw = original_;  // Starts from the user's current terminal configuration.
        raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));  // Disables line buffering and key echo.
        raw.c_cc[VMIN] = 0;  // Allows reads to return immediately when no key is available.
        raw.c_cc[VTIME] = 0;  // Disables the terminal read timeout.
        if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) {  // Applies the real-time input settings.
            throw std::runtime_error("Could not enable game input mode.");  // Reports failure to configure input.
        }  // Ends the terminal raw-mode setup check.
        active_ = true;  // Records that the original settings must be restored.
    }  // Ends terminal-mode initialization.

    ~TerminalMode() {  // Restores terminal state when the game exits.
        if (active_) {  // Avoids restoring settings if setup did not complete.
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_);  // Returns the terminal to its saved configuration.
        }  // Ends the conditional terminal restoration.
        std::cout << "\033[0m\033[?25h" << std::flush;  // Resets colors and makes the cursor visible again.
    }  // Ends the terminal cleanup routine.

    TerminalMode(const TerminalMode&) = delete;  // Prevents copying the terminal-state owner.
    TerminalMode& operator=(const TerminalMode&) = delete;  // Prevents duplicate restoration ownership.

private:  // Keeps terminal implementation details internal.
    termios original_{};  // Holds the terminal settings that must be restored.
    bool active_ = false;  // Tracks whether raw mode was successfully enabled.
};  // Ends the terminal-mode helper class.

class SnakeGame {  // Owns the snake state, rules, rendering, and score.
public:  // Exposes game controls and display operations.
    SnakeGame() : random_(std::random_device{}()) {  // Seeds the random engine for food placement.
        restart();  // Sets up a fresh game board and snake.
    }  // Ends initial game setup.

    bool handleKey(char key) {  // Processes a regular key and signals whether to keep playing.
        switch (key) {  // Selects an action based on the pressed key.
            case 'q':  // Accepts lowercase quit input.
            case 'Q':  // Accepts uppercase quit input.
                return false;  // Tells the main loop to exit.
            case 'w':  // Accepts lowercase up input.
            case 'W':  // Accepts uppercase up input.
                setDirection(Direction::Up);  // Requests upward movement.
                break;  // Finishes handling the up key.
            case 's':  // Accepts lowercase down input.
            case 'S':  // Accepts uppercase down input.
                setDirection(Direction::Down);  // Requests downward movement.
                break;  // Finishes handling the down key.
            case 'a':  // Accepts lowercase left input.
            case 'A':  // Accepts uppercase left input.
                setDirection(Direction::Left);  // Requests leftward movement.
                break;  // Finishes handling the left key.
            case 'd':  // Accepts lowercase right input.
            case 'D':  // Accepts uppercase right input.
                setDirection(Direction::Right);  // Requests rightward movement.
                break;  // Finishes handling the right key.
            case ' ':  // Uses Space to toggle pause state.
                if (!gameOver_) {  // Does not pause or resume a finished game.
                    paused_ = !paused_;  // Switches between paused and active play.
                }  // Ends the active-game pause check.
                break;  // Finishes handling the pause key.
            case 'r':  // Accepts lowercase restart input.
            case 'R':  // Accepts uppercase restart input.
                if (gameOver_) {  // Allows restart only after the game ends.
                    restart();  // Resets score, snake, direction, and food.
                }  // Ends the game-over restart check.
                break;  // Finishes handling the restart key.
            default:  // Ignores keys that are not game controls.
                break;  // Continues without changing game state.
        }  // Ends key dispatch.
        return true;  // Keeps the main loop running for all non-quit keys.
    }  // Ends regular-key handling.

    void handleArrow(char key) {  // Converts the final byte of an arrow-key sequence to a direction.
        switch (key) {  // Matches the ANSI arrow-key direction code.
            case 'A': setDirection(Direction::Up); break;  // Maps the up arrow.
            case 'B': setDirection(Direction::Down); break;  // Maps the down arrow.
            case 'D': setDirection(Direction::Left); break;  // Maps the left arrow.
            case 'C': setDirection(Direction::Right); break;  // Maps the right arrow.
            default: break;  // Ignores unrecognized escape-sequence endings.
        }  // Ends arrow-key dispatch.
    }  // Ends arrow-key handling.

    void update() {  // Advances the snake by one cell and checks game rules.
        if (paused_ || gameOver_) {  // Freezes movement while paused or after losing.
            return;  // Skips this game tick.
        }  // Ends the paused/game-over early return.

        direction_ = nextDirection_;  // Commits the most recently requested direction.
        Point next = snake_.front();  // Starts from the snake's current head position.
        switch (direction_) {  // Calculates the head's next grid cell.
            case Direction::Up: --next.y; break;  // Moves one row upward.
            case Direction::Down: ++next.y; break;  // Moves one row downward.
            case Direction::Left: --next.x; break;  // Moves one column left.
            case Direction::Right: ++next.x; break;  // Moves one column right.
        }  // Ends direction selection.

        const bool eating = next == food_;  // Determines whether the next cell contains food.
        const std::size_t bodyLength = snake_.size() - (eating ? 0U : 1U);  // Excludes the tail if it will move away.
        if (next.x < 0 || next.x >= kWidth || next.y < 0 || next.y >= kHeight ||  // Checks for crossing the board boundary.
            std::find(snake_.begin(), snake_.begin() + bodyLength, next) !=  // Searches the body that remains occupied.
                snake_.begin() + bodyLength) {  // Treats an occupied next cell as a collision.
            gameOver_ = true;  // Stops play after a wall or self collision.
            return;  // Does not move the snake after a collision.
        }  // Ends collision detection.

        snake_.insert(snake_.begin(), next);  // Adds the new head position to the snake.
        if (eating) {  // Keeps the tail in place when food is eaten.
            score_ += 10;  // Awards ten points for the food.
            placeFood();  // Chooses a new unoccupied food cell.
        } else {  // Maintains the snake's length if no food was eaten.
            snake_.pop_back();  // Removes the old tail cell.
        }  // Ends growth or tail removal.
    }  // Ends one game update.

    void render() const {  // Draws the current board and status in the terminal.
        std::string screen = "\033[H";  // Moves the cursor to the top-left without clearing the screen.
        screen += "\033[1;36m XENZIA SNAKE \033[0m  Score: " +  // Adds the colored title and score label.
                  std::to_string(score_) + "   (WASD/arrows move, Space pause, Q quit)\n";  // Displays the score and controls.
        screen += '+' + std::string(kWidth, '-') + "+\n";  // Draws the top border.

        for (int y = 0; y < kHeight; ++y) {  // Visits each board row from top to bottom.
            screen += '|';  // Draws the left edge of the current row.
            for (int x = 0; x < kWidth; ++x) {  // Visits each cell from left to right.
                const Point cell{x, y};  // Represents the cell currently being rendered.
                if (cell == snake_.front()) {  // Checks whether the cell contains the head.
                    screen += "\033[1;32m@\033[0m";  // Draws the head as a bright green @.
                } else if (cell == food_) {  // Checks whether the cell contains food.
                    screen += "\033[1;31m*\033[0m";  // Draws food as a bright red *.
                } else if (std::find(snake_.begin() + 1, snake_.end(), cell) !=  // Searches all snake segments after the head.
                           snake_.end()) {  // Confirms the cell belongs to the snake body.
                    screen += "\033[32mo\033[0m";  // Draws the body as a green o.
                } else {  // Handles a cell with no snake or food.
                    screen += ' ';  // Leaves an empty board cell blank.
                }  // Ends selection of the cell's display symbol.
            }  // Ends rendering of the current board row.
            screen += "|\n";  // Draws the right edge and ends the current row.
        }  // Ends the row-rendering loop.
        screen += '+' + std::string(kWidth, '-') + "+\n";  // Draws the bottom border.

        if (gameOver_) {  // Shows restart instructions after a collision or win.
            screen += "\033[1;31mGame over!\033[0m Press R to play again or Q to quit.\n";  // Displays the game-over message.
        } else if (paused_) {  // Shows a resume hint while play is paused.
            screen += "\033[1;33mPaused.\033[0m Press Space to resume.\n";  // Displays the paused message.
        }  // Ends the game-over or paused status selection.
        std::cout << screen << std::flush;  // Writes the complete frame immediately.
    }  // Ends frame rendering.

    int delayMilliseconds() const {  // Computes the delay between game updates.
        return std::max(55, 120 - score_ / 10 * 3);  // Speeds up every ten points but keeps a safe minimum delay.
    }  // Ends the speed calculation.

private:  // Keeps movement validation and food/reset helpers internal.
    void setDirection(Direction direction) {  // Queues a direction unless it reverses the snake into itself.
        const bool opposite =  // Detects a request for the direction directly behind the current heading.
            (direction_ == Direction::Up && direction == Direction::Down) ||  // Rejects downward reversal from upward travel.
            (direction_ == Direction::Down && direction == Direction::Up) ||  // Rejects upward reversal from downward travel.
            (direction_ == Direction::Left && direction == Direction::Right) ||  // Rejects rightward reversal from leftward travel.
            (direction_ == Direction::Right && direction == Direction::Left);  // Rejects leftward reversal from rightward travel.
        if (!opposite) {  // Accepts straight movement and perpendicular turns.
            nextDirection_ = direction;  // Applies the accepted direction on the next update.
        }  // Ends the allowed-turn check.
    }  // Ends direction validation.

    void placeFood() {  // Picks a random cell that is not occupied by the snake.
        std::vector<Point> emptyCells;  // Collects all currently available board cells.
        for (int y = 0; y < kHeight; ++y) {  // Scans every row of the board.
            for (int x = 0; x < kWidth; ++x) {  // Scans every column in the current row.
                const Point cell{x, y};  // Forms the candidate food location.
                if (std::find(snake_.begin(), snake_.end(), cell) == snake_.end()) {  // Keeps cells not in the snake.
                    emptyCells.push_back(cell);  // Adds the unoccupied cell to the choices.
                }  // Ends the empty-cell check.
            }  // Ends the column scan.
        }  // Ends the row scan.
        if (emptyCells.empty()) {  // Detects when the snake fills every board cell.
            gameOver_ = true;  // Ends the game because no food cell remains.
            return;  // Skips random selection when there are no available cells.
        }  // Ends the full-board check.
        std::uniform_int_distribution<std::size_t> pick(0, emptyCells.size() - 1);  // Creates an inclusive valid index range.
        food_ = emptyCells[pick(random_)];  // Selects and stores one random empty cell.
    }  // Ends random food placement.

    void restart() {  // Restores all game state to its starting values.
        snake_ = {{kWidth / 2, kHeight / 2},  // Places the head in the center of the board.
                  {kWidth / 2 - 1, kHeight / 2},  // Places the first body segment behind the head.
                  {kWidth / 2 - 2, kHeight / 2}};  // Places the second body segment behind the first.
        direction_ = Direction::Right;  // Starts movement heading to the right.
        nextDirection_ = Direction::Right;  // Initializes the queued direction consistently.
        score_ = 0;  // Clears the previous score.
        gameOver_ = false;  // Marks the new game as active.
        paused_ = false;  // Ensures the restarted game is not paused.
        placeFood();  // Places the first food item in an empty cell.
    }  // Ends game reset.

    std::vector<Point> snake_;  // Stores the head first, followed by the body and tail.
    Point food_{};  // Stores the current food cell.
    Direction direction_ = Direction::Right;  // Stores the direction used for the current tick.
    Direction nextDirection_ = Direction::Right;  // Stores the queued direction for the next tick.
    int score_ = 0;  // Tracks the player's points.
    bool gameOver_ = false;  // Indicates whether play has ended.
    bool paused_ = false;  // Indicates whether movement is temporarily stopped.
    std::mt19937 random_;  // Generates pseudo-random food-cell selections.
};  // Ends the game-state and behavior class.

void readInput(SnakeGame& game, bool& running) {  // Reads available keys without blocking the game loop.
    static int escapeState = 0;  // Remembers progress through an arrow-key escape sequence.
    while (running) {  // Processes queued input until no key remains or the game is quit.
        fd_set input;  // Declares the file-descriptor set for select.
        FD_ZERO(&input);  // Clears any descriptors left in the set.
        FD_SET(STDIN_FILENO, &input);  // Watches standard input for a pressed key.
        timeval timeout{0, 0};  // Makes select return immediately instead of waiting.
        const int ready = select(STDIN_FILENO + 1, &input, nullptr, nullptr, &timeout);  // Polls input readiness.
        if (ready <= 0) {  // Handles no input and select errors by leaving this polling pass.
            return;  // Lets the caller continue updating and rendering the game.
        }  // Ends the no-input early return.

        char key = 0;  // Holds the next input byte.
        if (read(STDIN_FILENO, &key, 1) != 1) {  // Attempts to read one byte from the terminal.
            return;  // Stops polling if no byte was read.
        }  // Ends the failed-read early return.
        if (escapeState == 0) {  // Starts a new key or arrow-key sequence.
            escapeState = key == '\033' ? 1 : 0;  // Marks an escape byte as the start of an arrow sequence.
            if (key != '\033') {  // Sends regular keys directly to game controls.
                running = game.handleKey(key);  // Updates the loop state or handles the key action.
            }  // Ends regular key dispatch.
        } else if (escapeState == 1) {  // Expects the bracket after the escape byte.
            escapeState = key == '[' ? 2 : 0;  // Advances to direction parsing or resets on an invalid sequence.
        } else {  // Parses the direction byte after the escape and bracket.
            escapeState = 0;  // Resets the sequence parser for the next key.
            game.handleArrow(key);  // Routes the arrow direction to the game.
        }  // Ends escape-sequence processing.
    }  // Ends input polling.
}  // Ends non-blocking input handling.

}  // namespace: closes the implementation-only scope.

int main() {  // Starts the game and manages terminal lifetime.
    try {  // Ensures setup and runtime errors produce a readable message.
        TerminalMode terminal;  // Enables raw input and restores terminal state on scope exit.
        SnakeGame game;  // Creates and initializes the snake game.
        bool running = true;  // Controls the main loop until the player quits.
        std::cout << "\033[2J\033[H\033[?25l";  // Clears the terminal, homes the cursor, and hides it.
        while (running) {  // Repeats game input, movement, and rendering.
            readInput(game, running);  // Handles any keys waiting in the input buffer.
            game.update();  // Advances the snake by one tick if play is active.
            game.render();  // Displays the updated board and status.
            std::this_thread::sleep_for(  // Waits for the speed-controlled next tick.
                std::chrono::milliseconds(game.delayMilliseconds()));  // Converts the tick delay to a duration.
        }  // Ends the main game loop.
        std::cout << "\033[0m\n";  // Resets terminal color and prints a final newline.
    } catch (const std::exception& error) {  // Handles reported terminal setup or runtime exceptions.
        std::cerr << "Snake Xenzia: " << error.what() << '\n';  // Prints the failure reason to standard error.
        return EXIT_FAILURE;  // Returns an error status to the operating system.
    }  // Ends exception handling.
    return EXIT_SUCCESS;  // Reports normal program termination.
}  // Ends the entry-point function.
