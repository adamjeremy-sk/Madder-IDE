<!-- time: 16:00 -->
# The change the editor could not see

Until version 0.1.4, someone able to write to a file you had open in Vermilion could alter it so that the editor noticed nothing: the tab kept showing the old text, with no banner and no reload.

## A change or a touch

When a file's modification time or size changes on disk, Vermilion reads the file again and compares a hash of its bytes with the hash of what the tab last loaded or saved. A different hash means a real change and a banner; an identical one means a mere touch, such as a backup program resetting the time, and nothing happens. Since early December that hash had been vh64, a fast 64-bit hash of our own, designed to catch accidental changes and documented as unsuitable for secrets.

## How it was fooled

A security review by Claude Opus on 7 December showed that every step of vh64 can be reversed, so anyone able to write the file can change one 8-byte word and then place a corrective word 32 bytes later that restores the original hash, leaving the size unchanged. The review overwrote an open 186-byte script with such a forgery, and the editor went on displaying the original. The attack requires write access to a file you have open, which a shared group folder, a network share or a synchronised folder can provide, and even a secret seed would not have rescued vh64, because the corrective word needs no knowledge of it.

## The fix

Version 0.1.4 hashes with SipHash-2-4, a keyed hash that Jean-Philippe Aumasson and Daniel J. Bernstein published in 2012: without its 128-bit key, nobody can deliberately make two different inputs produce the same hash. Vermilion requests a new random key from the kernel at every start and never writes it anywhere, and since the editor stores no hashes, nothing on disk changes. Our implementation, written from the authors' paper, reproduces all 64 of their published reference values and seven values calculated independently by OpenSSL. In the rare sandbox that provides no random bytes, the editor derives a weaker key from the clock and its process number and logs a warning, so that it still starts.

## What it cost

We measured before choosing: SHA-256, the other candidate, ran at roughly a quarter of the speed of vh64, while SipHash ran at about the same speed, so resisting forgery adds almost nothing to the time needed to check a large file.

---

## Also in 0.1.4: a question before a very large file

The same review found that Vermilion would open a file of any size without asking. It asked first about binary files and about lines over the long-line limit, but never about size, and a 400 MB file of 80-byte lines opened with no question and took 1,119 MB of memory, about 2.8 times its size. At that rate a 2.5 GB log would need about 7 GB, enough on a machine with 8 GB to trigger the kernel's out-of-memory killer, which may kill some other program instead of the editor.

Version 0.1.4 asks first. Above a limit of 100 MB, the editor names the file and its size, warns that files this large can use several times their size in memory, and offers Open Anyway or Cancel, whether the file comes from File → Open, Open Recent, the command line or a file manager. Adam chose to ask before the editor reads anything: the check that finds a file's encoding, line endings and hash reads every byte, which for a file of several gigabytes takes many seconds, so after Cancel the editor has read nothing. The limit is a new setting, Large file limit, on the Files tab of Settings, from 10 to 10,000 MB.
