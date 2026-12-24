# Open board checks (one file each)

Each file is a merged change that only the board can confirm. A file each, so that two changes that add one never meet in the same lines.

- **Title:** the change. A staged option is named `*staged* \`DBOY_X\``, and an option that is OFF needs such a file.
- **Waits for:** a card (K12), an issue (#1206) or both.
  No option and no card waits for a person: what the log, a board model, a rehearsal or a film can answer is settled there, and what only hands or ears can answer waits for #1206 and holds nothing.
- **Check:** what to do, by SD card only unless it says otherwise. **Pass:** what has to be seen or heard.

`tools/board_checks.py --list` prints them all on a line each. When a check is done, delete its file and add its row to the log in
[../BOARD_TESTING.md](../BOARD_TESTING.md).
