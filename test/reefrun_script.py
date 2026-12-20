#!/usr/bin/env python3
# reefrun_script.py MS: a PC_SCRIPT for Reef Runner (test/run.sh): fire to start, then the cannon
# held while the stick goes round the box, a depth charge every 7 s, boost and brake now and then.
import sys
end = int(sys.argv[1])
words = ["400:joy=fire", "700:joy="]
dirs = ["fire+left", "fire+up+left", "fire+up", "fire+up+right", "fire+right", "fire+down+right", "fire+down", "fire"]
t, i = 1000, 0
while t < end - 500:
    words.append(f"{t}:joy={dirs[i % len(dirs)]}")
    if i % 9 == 4: words.append(f"{t + 300}:joy=fire+fire2")
    if i % 13 == 6: words += [f"{t + 100}:key=3", f"{t + 900}:key="]
    if i % 17 == 10: words += [f"{t + 100}:key=1", f"{t + 700}:key="]
    t += 800
    i += 1
words.sort(key=lambda w: int(w.split(":")[0]))
print(" ".join(words))
