# Encrypted projects: security
> **Coming in version 0.2.0.** Encrypted projects arrive with the IDE's first release, and no release before it has them. Their core, which makes, opens and locks a container, and the guard that locks it for you are built and tested; the windows that use them come next.

An encrypted project lives in a container file of its own, which opens with your password and locks again when you are done. This page describes what that protects, what it leaves unprotected, how the protection holds up and how it has been tested: the design and the testing, never a weakness that a release has not yet fixed.

## What it protects
- **The project's files,** encrypted with AES-256 in LUKS2, the format Linux uses for entire disks, which keeps them confidential while the project is locked.
- **Everything Vermilion writes about them:** recovery copies of unsaved text remain inside the container, and no name of a file inside appears in Recent Files, among the tabs remembered at a quit or in a crash report.
- **The project's name:** the container is named by eight random digits and the real name exists only inside, so no file name or list outside it identifies the project.
- **How much you stored:** the container's entire size is filled with random data when it is created, so nobody can determine how much of it holds your work.

## What it does not protect against
- **A program running under your own account while the project is open,** which can read whatever you can, as with any open folder.
- **An administrator of the computer,** who can read the memory of every program.
- **What the operating system itself writes,** such as unencrypted swap; encrypting the entire disk as well covers it.
- **Alterations to the file:** the encryption keeps the contents confidential, but a block that someone alters, or an earlier copy restored in its place, goes unnoticed. LUKS2 can verify every block, but `cryptsetup` still describes that mode as experimental, so Vermilion waits until it no longer does.
- **Damage to the key and to its copy,** the container's first 16 MB and the hidden file beside it, as when the disk holding both fails: the project is then unrecoverable whatever password you have, so a backup is the remedy, as for any important file.

## How it holds up
- **Passwords:** at least 15 characters, with no requirements about symbols, strengthened by argon2id with 1 GiB of memory, which makes every guess expensive. A recovery key of 40 characters is displayed once when the project is created and never saved, and it opens the project when the password is forgotten.
- **Only containers Vermilion creates:** before a container is opened, its header must be exactly what Vermilion writes, its two copies identical and its settings no weaker than Vermilion's own, and anything else is refused. The verification is repeated after the password is accepted and again once the container is mounted, and any failure locks it immediately.
- **A copy of the key:** Vermilion keeps the container's first 16 MB, which hold the encrypted key, in a hidden file beside it as well. A password change is made on that copy first and written into the container only once complete, so a crash or power cut during the change leaves the old password or the new one working, and an opening that finds the container's header damaged restores it from the copy.
- **Only from your own disk:** a container on a network or virtual folder is refused, and so is a file that another program holds open for writing; one that other accounts could modify is first made yours alone.
- **No secret leaves the program:** the password never appears on a command line, in the environment or in a log, and nothing Vermilion starts for the container can write a crash report.
- **The light editor stays out:** it never opens a file inside an encrypted project, and passes it to the IDE instead.

## The guard
- **Installed only for encrypted projects:** the guard comes in a package of its own, which the IDE's package merely suggests, so a package manager such as apt never installs it unless you choose encrypted projects.
- **A small service in your own session,** running under your account and never as administrator, starts with the computer once you have an encrypted project, and while you have one it has no switch to turn it off; Vermilion refuses to open an encrypted project whenever the guard does not answer.
- **It locks the project** after a period without input (5 minutes unless you choose between 1 and 60), the last 30 seconds of it a countdown that any input cancels, when the computer goes to sleep or shuts down, when you log out and when the IDE crashes, and at the next login it locks anything a crashed desktop left open.
- **It measures input across the whole desktop** under X11, GNOME and the Wayland desktops that report real input alone, so a film playing does not count as input. Elsewhere, as in KDE's Wayland session, only what you type or click in Vermilion counts, so the project locks sooner, never later.
- **No program holds a lock up:** a program still using the project is asked to quit and ended a few seconds later, a frozen IDE included. Only the desktop's own parts and programs of other accounts are never ended; when one of them holds the project, the guard removes its folder from the system, so that nothing new can open a file in it, and repeats the lock until it succeeds.
- **It removes traces other programs leave:** the thumbnails a file manager makes of pictures inside the project, the desktop's notes about its files, and their entries in the list of recently used files.
- **It explains a crash without revealing your work:** when the IDE crashes, the guard writes a note inside the project naming the functions that were running, and never reads the program's memory or your text.
- **Nothing runs as administrator:** Vermilion opens a container through the system's own disk service, which on today's Ubuntu releases asks for no further password. If a later release requires an administrator's password for that, each opening will ask for it.

## How it has been tested
- **Before any code existed,** the design went through two rounds of attacks in virtual machines running Ubuntu 24.04, 26.04 and 26.10, which changed the design in several places.
- **Once it was implemented,** a third round attacked the actual code on the same three releases, with more than 70 recorded runs: hostile containers, a second account switched in at the screen, files modified while they were being opened, deliberate crashes and searches of the disk for any trace of a password. In none of them could another account on the same computer read, mount or lock the project.
- **Two more rounds re-tested every fix** on all three releases, with every earlier attack repeated. They cut a password change short at each of cryptsetup's writes in turn, 14 to 18 times on each release, killed Vermilion at each stage of its own change and tore the 16 MB key area by hand: every time, the old password or the new one opened the project, and a damaged key area was restored from its copy.
- **Two code reviews** by reviewers who had not written the code, fuzz testing of the header verification, the tests run under AddressSanitizer and UBSan, and mutation testing, which alters the code deliberately to prove that the tests notice.
- **The guard was attacked the same way,** in virtual machines on all three releases: real suspends, crashed and frozen programs, hostile messages on the session's bus, and another program claiming a project that was already open. Independent reviews of its code came before and after, and a test that plays events in random orders, checking the guard's promises after each one, discovered six faults that no review had noticed, all fixed.
- **Every finding is fixed before release,** with a test that fails without its fix, and every result in the record was verified against its log by a reviewer who had not run it. Problems discovered this way are described only after their fix has shipped. A weakness found in another project's code, such as cryptsetup's or udisks', is reported privately to that project and not disclosed here, and until its fix ships Vermilion works around it in its own code. A final round of attacks and deliberate breakage on the whole feature, run with Claude Mythos 5.2, still lies ahead, and every test build of version 0.2.0 is attacked once more before the release.
