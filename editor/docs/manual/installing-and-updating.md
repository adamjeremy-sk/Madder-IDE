# Installing and updating
Vermilion Editor is built for Ubuntu 24.04, 26.04 and 26.10 on 64-bit PCs (x86-64), and three installation methods
exist: its PPA, a `.deb` file, or a `.tar.gz` folder in your home folder, of which only the PPA, which the `.deb` file
offers to add, delivers new versions automatically together with the rest of the system.

## From the PPA
The PPA `ppa:adamjeremy-sk/vermilion` publishes every version for each of these releases, so that apt installs new
versions automatically alongside your other updates once these two commands have added the repository and installed
the package:
- `sudo add-apt-repository ppa:adamjeremy-sk/vermilion`
- `sudo apt install vermilion`

## From a .deb file
Every release on the project's GitHub page, `github.com/adamjeremy-sk/Vermilion-Editor`, offers a file named like
`vermilion-0.1.3-amd64.deb`, which `sudo apt install ./vermilion-0.1.3-amd64.deb` installs on each of these releases,
together with every library it needs. During the installation the package asks "Keep Vermilion updated via apt through
its PPA?": Yes, the default, adds the PPA and its signing key, trusted exclusively for this repository, whereas No adds
nothing, and `sudo dpkg-reconfigure vermilion` repeats the question later. When the PPA is already among your software
sources, or on a release that the PPA does not build for, the package asks nothing and adds nothing.

## From the .tar.gz folder
The file named like `vermilion-0.1.3-linux-x86_64.tar.gz` contains the program with its menu entry, icons and manual
page, and its installation script copies everything into your home folder without requiring a password:
- `tar -xzf vermilion-0.1.3-linux-x86_64.tar.gz`
- `vermilion-0.1.3/install.sh`

The script first verifies that the program actually runs on your system, and when it cannot, it names what is missing,
such as a library together with the package that provides it, and installs nothing. Otherwise it copies the files into
`~/.local`, refreshes the menu and the icons, and asks "Make Vermilion your default text editor? [y/N]", where Enter
means no and `install.sh --make-default` answers yes immediately (see [Command-line options](command-line-options.md)).
It also warns when the package `vermilion` is installed simultaneously, and when `~/.local/bin` is missing from your
PATH, which Ubuntu adds automatically at your next login; since this folder delivers no updates, a newer version is
installed the same way, over the previous one.

## Removing Vermilion
`sudo apt remove vermilion` removes the package, and `sudo apt purge vermilion` additionally removes the PPA entry that
the package created, though not an entry that `add-apt-repository` wrote, whereas
`~/.local/share/vermilion/install.sh --uninstall` removes a `.tar.gz` installation after restoring your default
programs exactly as `vermilion --revert-default` does. Your settings in `~/.config/vermilion` remain in every case.

## Checking a download
Every release also offers `SHA256SUMS`, Adam Hainstock's signature of it in `SHA256SUMS.asc`, and GitHub's attestation
that the project's release workflow built each file, and the notes of each release give the commands that verify them.
