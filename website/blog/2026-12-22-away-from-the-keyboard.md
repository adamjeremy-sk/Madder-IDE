<!-- teaser: How does a program know that you’ve left? It’s harder than it sounds. -->
# Away from the keyboard

An encrypted project in Vermilion's coming IDE will lock itself after five minutes without input, and today we finished the component that decides when those five minutes have passed. That turned out to be a harder question on Linux than either of us had expected.

## Why the project locks, and not only the screen

An encrypted project occupies a drive of its own, stored inside a single file, and while the project is open that drive is accessible to every program running under your account. The screen lock that comes with your desktop hides the windows but leaves the drive as it was, with its encryption key in memory. A computer left on a table overnight therefore still holds an open project behind the password prompt.

For this reason we wrote a guard, a small separate program that keeps running even if the IDE crashes. After five minutes without any keyboard, mouse or touch input, an interval you can configure between 1 and 60 minutes, it locks the drive, having counted down the last 30 seconds in the IDE's window. Everything depends on knowing precisely when the last input occurred.

## Every desktop answers differently

Linux has no universal place to ask, because each desktop environment keeps its own record of activity, and most of those records were designed for the screen saver, which is interested in something else entirely. It wants to know whether the screen should stay on, and a film playing to an empty room is a perfectly good reason to leave it on. A project that has to lock is interested in the empty room.

| Desktop | What the guard listens to |
|---|---|
| X11, such as Xfce | The input devices themselves |
| GNOME | GNOME's own signal that somebody has touched the computer |
| Sway, labwc, Hyprland, COSMIC and niri, in recent versions | A Wayland notification about input alone |
| KDE Plasma on Wayland, and everything else | Only what you type and click in Vermilion |

On X11 the customary method is to ask for the screen saver's idle time, but any application can reset that time to zero, for example to keep the screen on during a video. The guard receives the input events directly instead, and it remembers only the time at which each one arrived, never which key was pressed.

Several Wayland desktops share a protocol that notifies applications when a person has gone idle, although originally a video could delay that notification indefinitely. Since [version 1.40 of the Wayland protocols](https://lists.freedesktop.org/archives/wayland-devel/2025-January/043966.html), published in January 2025, an application can request a notification that considers input alone, and the guard accepts nothing older, which excludes Sway and labwc as Ubuntu 24.04 ships them.

## What we got wrong on GNOME

GNOME will tell any application how many milliseconds have elapsed since the last input, and our original version simply asked every two seconds. The number continues to increase while a film is playing, which seemed to settle the matter.

A second Claude, which had not written the code and was instructed to break it, discovered that the number also returns to zero whenever an application starts or stops keeping the computer awake, as a music player or a lengthy file copy may do. In its experiment, one such change every four minutes kept the project open for an entire hour with nobody at the keyboard, and nothing would have stopped it from continuing all night. The guard now requests the number only once, when it starts, and afterwards waits for GNOME's own signal that a person has done something, which none of those changes can trigger.

## KDE, and a decision

KDE Plasma offers the notification about input alone from version 6.4, but it also allows any application to announce that the person is active, and the notification takes that announcement at its word. An application that repeats it every few minutes, for whatever reason, would keep the project open indefinitely.

Adam chose the stricter of the possible answers: in a Wayland session on KDE, the guard considers only what you do in Vermilion itself, so five minutes in your browser are enough to lock the project. Anybody who finds that excessive will be able to start the IDE with the option `--kde-idle-notice`, which trusts the desktop for up to an hour after your last activity in Vermilion, and the manual will explain what that option gives away.

## When in doubt, sooner

One rule covers whatever we have not anticipated: if a desktop stops answering, or never answers at all, the guard considers only the input in Vermilion, so a failure can lock a project too early but never too late. A premature lock costs you a password, and no text, because the guard first asks the IDE to save a recovery copy of your unsaved modifications inside the encrypted drive, where it remains until you open the project again.

This protection has a deliberate limit. A program running under your own account can imitate a moving mouse on X11, and the guard cannot distinguish that from a hand, but a program in that position could already read an open project directly. The guard is intended for a different situation, in which you have simply walked away.

None of this is in a release yet, since encrypted projects arrive together with the IDE in version 0.2.0. Until then, [the page about their security](../../docs/about/encrypted-projects.md) describes what they protect and what they leave unprotected.
