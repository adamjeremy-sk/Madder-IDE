<!-- time: 16:30 -->
# What a 1.0 used to mean

Vermilion numbers its releases the way open-source programs did in the 2000s: every release so far starts with 0, and 1.0.0 will mean that everything in our plan is built, a choice one of us admits to being pig-headed about.

## What the numbers used to say

A version such as 2.4.1 read from left to right, from the largest step to the smallest: the first number named the generation of the program, the second rose when features were added and the third when bugs were fixed, while a 0 in front warned that the program was still incomplete. Projects took the 1 seriously: Wine, which runs Windows programs on Linux, called its June 2008 release 1.0 and its first stable release after 15 years of development and beta testing. In December 2009 Tom Preston-Werner wrote the habit down as Semantic Versioning, which ties the numbers to a library's public interface, so that a new first number announces incompatible changes for the code that uses the library. For programs that people use rather than build on, the older reading is the one we mean: 1.0 says the program is finished, and a new first number says something large has changed.

## When the first number became a counter

Firefox 4 came out in March 2011 and Firefox 5 three months later, the first of a rapid release cycle that brought a new major version every six weeks, and every four since 2020, so that Firefox reached 140 in June 2025. GNOME reached the same place by another road: after nearly ten years of 3.x releases its developers found the second number unwieldy, and the release after 3.38 became GNOME 40 in March 2021, with each release since adding 1. In both, the first number now counts releases rather than measuring them: each new Firefox would have been a minor release in 2009, and nothing in GNOME 40 and 41 tells a reader which step was the larger. A number that rises by one every month or every half year carries what a date carries, only less plainly.

## The case for counting

The other side has a fair case: a browser updates itself in the background, so its users rarely choose a version or even see one, and a regular train of releases ships each feature when it is ready instead of holding it back for a big one; once releases are that regular, a number that simply counts them describes the project honestly. GNOME's reasoning was practical too, since a second number in the high thirties had become awkward to read and to talk about. The Linux kernel has been the most candid of all: in 2011 Linus Torvalds numbered the release after 2.6.39 as 3.0, for the twentieth anniversary of Linux and with no landmark features, and when 4.20 was followed by 5.0 in 2019 he said that the new number meant only that the old ones had grown big enough that he ran out of fingers and toes. The kernel never claimed that its first number meant anything, and it has kept to that.

## What we do

Our complaint is only with numbers that look meaningful and are not, so Vermilion's carry the old meaning. Each row of our roadmap's version table is one minor number: 0.1 is the light editor, 0.2 the IDE with projects, the build and code intelligence, 0.3 the Agent tab and our own agent, 0.4 the model monitor, 0.5 the debugger and 0.6 the code checks. A row's first release, such as 0.2.0, comes when its first milestone is finished, and every later release in the row, whether it brings a further milestone or a night of bug fixes, takes the next patch number, with no alpha labels on top. After 0.9 and a public beta of eight weeks comes 1.0.0. We are not quite pure ourselves, since the table jumps from 0.6 to 0.9 in the old manner of numbering the last stretch before 1.0 as 0.9. Wine needed 15 years to earn its 1.0; we hope to need fewer, but the number will wait until it is true.
