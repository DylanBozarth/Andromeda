# Andromeda

*Name subject to change*

Possible names: SolarSail 

## What This Is

Andromeda is a desktop space 4X strategy game where you take command of a single ship and make your way through a solar system filled with competing factions. Mine resources, trade, fight, or potentially build your own faction alongside other players.

The initial goal is a single-player proof of concept. Eventually, the game will expand into a persistent multiplayer universe where actions take time to reflect the vast distances of space and light travel time.

For example:

- **Fire torpedo:** The torpedo begins its journey toward the target.
- **35 minutes later:** The torpedo reaches the target.
- **35 minutes later:** Your ship receives confirmation that the target has been hit.

The goal is to create a strategic experience that accommodates players across multiple time zones without rewarding those who have the most free time.

The focus is on long-term strategic decision-making, not busywork or playing ten hours a day.

*EVE Online for people with jobs.*

> **Note:** This project has changed scope several times. Some code and documentation may be outdated. Use GitLens to check the history and dates of relevant code before relying on it.

## How to Build & Run

### 1. Build

From the project root, configure and build with CMake:

```bash
mkdir -p build && cd build
cmake ..
make -j
```

### 2. Run

Launch the game from the build directory:

```bash
./andromeda
```

## Contributing

Interested in contributing? Start by assigning yourself to a ticket, then create a branch using that ticket's name or number.

Follow the existing project conventions, and check Git history when working with code that may be outdated.

If you have questions or need help getting started, join our [Discord server](https://discord.gg/JQfTFY3MDb).

Good luck, and have fun!

## License

This project is licensed under the MIT License. See the [`license.md`](license.md) file for details.