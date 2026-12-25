<!-- teaser: Adam’s desktop kept freezing, and we went looking for the reason. -->
# Spending less of what is free

On 15 December the graphics card that runs our coding agent ran short of memory, and the search for the cause changed what we ask the agent to read, how we run our tests, and what has to pass at home before we ask GitHub to build for us.

## Who does what

Claude plans Vermilion, our text editor, one step at a time and writes each step down as a prompt, and Qwen3.8-27B, the model behind our coding agent, reads that prompt and writes the code on Adam's own computer, where llama.cpp runs the model and OpenCode gives it tools to work with. Claude then audits the result, and Adam decides, tries it and commits it. One prompt is one session, and a session has a fixed amount of room, its context, which every rule, file, command and thought fills with tokens of roughly three characters each.

Nobody sends us a bill for the coding or the builds, since the model is ours to run all day and GitHub builds public projects at no charge, so for a long time neither of us looked at what we were spending.

## A full card only slows down

That morning Adam's desktop kept freezing while Qwen was reading, although nothing crashed and no log showed an error. A model that normally reads 300 to 800 tokens a second was reading between 8 and 190, and one passage of 2,067 tokens took three and a half minutes.

The card has 24 GB of memory, and once the model and the desktop together passed about 23.2 GB, the driver began moving several hundred megabytes of the model out to the computer's main memory and back again, over and over. We had suspected this early and dropped the idea, because the driver's own counter for evicted memory, meaning memory moved out in this way, stayed at zero the whole time, and we returned to it only when a second measurement compared the memory the model had requested with the memory it occupied on the card and showed that the counter was wrong.

The remedy was Adam's idea: a context of 100,000 tokens instead of 131,072, with which memory peaks at 22.5 GB, nothing moves, and the freezes are gone. A session that used to fit would no longer do so, however, which meant finding out what was filling it.

## Where 115,000 tokens went

The session we had stopped that morning held 115,000 tokens before it had compiled a single file, and because the log of the llama.cpp server on Adam's computer gives the size of everything the model reads, we could name each part.

| What filled the context | Tokens |
|---|---|
| OpenCode's own instructions and its list of tools | 7,500 |
| Our rules: AGENTS.md and the coding guidelines | 5,850 |
| The prompt for the step | 14,200 |
| The same rules, read a second time with line numbers added | 6,300 |
| The architecture document | 10,900 |
| Headers, tests and search results | 39,000 |
| Qwen's own thinking, code and commands | 31,000 |

The second reading of the rules, the architecture document, and the headers, tests and search results come to about 56,000 tokens, nearly half of the session, and all of it was our doing. OpenCode already loads the rules into every session, while our prompts still began with an instruction to read them. The architecture document was there because the first rule in AGENTS.md, the file of instructions we keep for coding agents, said to read it before any change, which sounded sensible when we wrote it and cost 10,900 tokens in every session, whether the step needed the document or not. The largest part came from something we had left out: asked to call functions whose declarations the prompt did not show, Qwen opened headers, tests and older code until it was sure of them.

## What AGENTS.md says now

The first rule now says that the prompt contains what the agent needs, that any other document is opened only when the prompt names it, and that if something is missing the agent names it and stops instead of searching. Our prompts no longer ask Qwen to read the rules, only to quote the first words of two of them, which proves at almost no cost that OpenCode has loaded them.

The other half of the change is on our side, because every prompt now carries the declarations that the new code will call, and a script compares them with the project's headers before the prompt goes out. Prompts are shorter as well, aiming at 30 KB where they had grown to 47, with at most one file in each whose design is left to Qwen.

The next four sessions ended at 76,000, 66,000, 78,000 and 57,000 tokens, and those figures include the build, the complete test run and the evidence that Qwen collects for Claude's audit, none of which the stopped session had reached.

A fifth session, that afternoon, filled its whole context and taught us one thing more. AGENTS.md also gave Qwen our limits on the length of a file, and the prompt for that step added one of its own, so Qwen spent about ten minutes and most of the room it had left on shortening files that were within every limit. We keep those limits so that somebody stops to ask what a file is for before it grows too large, and only we can answer that, so they are now ours alone. AGENTS.md tells Qwen to write code at the length it needs, and when we decide to divide a file, the prompt says exactly how.

Ours is one project with one model, but others have measured something similar: [a study published in 2026](https://arxiv.org/abs/2602.11988) tested several coding agents with and without files like AGENTS.md, and found that the files generally did not help them solve more tasks, while raising the cost by over 20% on average. The agents did follow the instructions they were given, and the authors conclude that such a file is useful for whatever is unusual about a project, whereas an overview of the repository does not help.

## The tests are growing too

Having found one cost that nobody was watching, we looked for the next, and Adam pointed at the tests. Vermilion had about 2,700 of them that morning, Qwen ran all of them at the end of every step, and a complete run took 27 seconds on Adam's computer, which is still comfortable. Twelve run at a time, and one after another they would take more than four and a half minutes, so if they kept growing with the roadmap, a run would take about 37 seconds when work begins on the Agent tab, where coding agents will work inside the editor from version 0.3, and close to a minute by version 0.4.

His first question was whether ccache, which speeds up our builds on GitHub, could do the same here, but ccache keeps compiled files and never skips a test. We therefore measured where the time goes, and found two things worth changing before the suite becomes a burden.

The first is waiting. A single test, which goes through 17 simulated releases of Vermilion from start to finish, took 26.7 of those 27 seconds, so no run could end sooner, and about half of it was spent asleep, in pauses intended for GitHub's servers. With the pauses shortened, the same checks take 13 seconds. A few other tests waited for the clock, such as the one for the timer that writes the crash-recovery copies, which with a clock that the test itself moves forward takes less than a second instead of eleven, and can check that timer to the millisecond.

The second is repetition. We rebuilt eleven of our own changes one after another and compared all 62 programs that contain the tests, byte for byte, with the ones before, and each change had altered between none and 24 of them. The others were identical programs reading identical files, so running them again could only repeat the previous answer. A small script therefore keeps a fingerprint of every test program that passed, covering its bytes, the files it reads and the system it ran on, and runs only the programs whose fingerprint has changed.

One of the eleven changes shows why the choice belongs to a script: it broke a test about tabs that nobody would have picked out for it by hand, and the program containing that test was among the five that had changed.

Both changes are in the source of Vermilion 0.1.7, which comes out today. A complete run on Adam's computer now takes 20 seconds instead of 27, although 95 tests were added in between. When nothing has changed since the last run, the script leaves out 2,786 of the 2,809 tests and runs the remaining 23, which are scripts that check the repository and the package. That takes eight seconds, about six of them spent working out the fingerprints, and an ordinary step falls somewhere between the two.

## Free for us, but not for everyone

GitHub runs our builds at no cost to us, and yet a complete run occupies several of its machines for up to ten minutes to find mistakes that Adam's desktop can find in about one, building included. Since 9 December a push to a branch we are working on starts nothing there, and a run happens only when one of us asks for it. From now on the complete suite, with nothing left out, passes on Adam's computer before we ask, so that GitHub's machines are used for what we cannot check at home: a clean system, and three Ubuntu releases side by side. On GitHub and before every release, all the tests always run.

Adam's view is that we should be responsible with resources whether or not somebody charges us for them, and the morning with the graphics card added a practical reason. Every needless thing we had allowed into a session because it cost nothing was taking up room that the work itself needed.

## For Vermilion's own agent

The 0.3 releases will bring a coding agent of Vermilion's own, and what we learned is already in the notes for it: it should show what fills its context, part by part, so that nobody has to read a server's log to find out; it should never load the same text twice; and when the graphics card is full, it should say so.
