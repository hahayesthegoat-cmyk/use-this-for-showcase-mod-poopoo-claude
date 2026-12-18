# Eternal Showcase Bot

Record a macro, then play it back for clean level showcases. Built for Geode v6 / GD 2.2091.

## Use
Pause in a level and you'll see five buttons along the bottom:
- **Record**: restarts the level and records your inputs. In practice mode, inputs after a checkpoint are thrown away when you respawn.
- **Play**: restarts the level and plays the macro back.
- **Off**: turns the bot off.
- **Save / Load**: macros are saved per level ID in the mod's save folder (`macros/<levelID>.json`).

## Build
- Easiest: push this folder to a GitHub repo. The included Actions workflow builds a `.geode` file for you, and you download it from the run's artifacts.
- Local: install the Geode SDK + CLI, then run `geode build`.

Put the `.geode` file in your `geode/mods` folder.
