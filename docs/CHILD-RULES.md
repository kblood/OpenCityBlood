# Rules for agents that port a system

You port one system of the game from Rust/Bevy to Blood. Work alone: do not start other agents.

## Read, in this order
1. `C:/Users/Caldor/AppData/Local/Programs/Blood/share/blood/skill/SKILL.md` and `references/traps.md`
2. `docs/BLOOD.md`, `docs/ARCHITECTURE.md`
3. All of `src/contract/*.blood` (what you may use) and the example `src/fuel/` (the shape to copy)
4. Your Bevy crate under `C:/Devstuff/GameDev/OpenCityBevy/crates/` — READ ONLY, never change anything there.
   Its `plugin` part shows how it behaves; its plain modules and tests are what you port.

## Where you work
- `C:/Devstuff/GameDev/OpenCityBlood`, only your own `src/<system>/` folder(s). Never edit `src/contract`, `src/app`,
  `src/host`, `native/`, `tools/`, docs or another system. Other agents are editing their folders right now.
- If you need something in the contract or the app, do not edit it: work round it and say so in your report.
- Keep the four signatures of the stub (`init`, `think`, `react`, `draw`; also `move_all` if there is one).

## How
- Small files, a few hundred lines at most. Write a file, then run `tools/test.sh <system>` at once; fix all errors
  before writing more. Give the Bash call a timeout of 600000. Never start two test runs at the same time.
- Do not build or start the game; the lead does that.
- First what the player sees and can do, then the details. Bring the Bevy tests that carry numbers with the rules.
  A file that does not compile is worse than a missing feature: at the end everything in your folder must pass.
- What you did not port, say so. A stub is called a stub.

## Commit
Your own files only, when your tests pass, at the end (and earlier if you like):

    git add src/<system> && git commit -m "Port <system>: <what>" -m "Co-Authored-By: Claude Haiku 5.5 <noreply@anthropic.com>" -- src/<system> && git push

Never `git add -A`, never stash, never reset, never checkout other files. If git says the index is locked, wait and retry.

## Never
No command that waits for input, no background loops, no windows, no sound, do not kill processes, nothing outside the
repository and your temp folder.

## Report (last message, short)
What is ported (with test count), what is not, what the lead must wire up, and any Blood bug or surprise (with a small example).
