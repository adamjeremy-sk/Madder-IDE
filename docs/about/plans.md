# Plans
Vermilion is three separate programs over one code base and one version number, each installed on its own, and only the first is released today. The releases hold `vermilion`, the light editor, and the repository also builds an early `vermilion-ide`, a program with packages of its own from v0.2.0, which runs beside the light editor rather than replacing it. Release by release the IDE gains projects and the tools of its Panel: v0.2.0 brings projects, the Panel and Explorer at the end of milestone M3, the later 0.2 releases add build and run, Find in Files and code intelligence, v0.3.0 brings the Agent tab, the later 0.3 releases bring Vermilion's own agent, and v0.5.0 the debugger, while `ctxmon`, the model monitor, runs inside the IDE and, as a program with packages of its own, on its own from v0.4.0. The [roadmap](../roadmap.md) lists the gates that build each part.

## The IDE window
```
+--------------------------------------------------------------------------------+
| File Edit Search View Tools Explorer Agent Ctxmon Terminal Build Debug Help    |
|------------------------------------------------------+-------------------------|
| tabs: main.cpp | util.h | ...                        | Explorer | Build | ...  |
|------------------------------------------------------|-------------------------|
|                                                      | ../                     |
|   editor (syntax colours, line numbers,              | v weather-app/          |
|   breakpoint dots, current-line arrow)               |   v src/                |
|                                                      |       main.cpp          |
|                                                      |       util.h            |
|                                                      |     CMakeLists.txt      |
|------------------------------------------------------+-------------------------|
| status bar                                                                     |
+--------------------------------------------------------------------------------+
```
The menu bar and the status bar run the full width of the window, with the editor and the Panel between them. The Panel holds the IDE's tools as tabs: Explorer from v0.2.0, Search and Build from a later 0.2 release, the Agent from v0.3.0, the Terminal and ctxmon from v0.4.0, and Debug from v0.5.0, each with a menu of its own. The sketch puts it on the right, but Settings can move it to the left, the bottom or the top, and from the same 0.2 release its tabs can sit in two groups. As in the light editor, there is no toolbar, since every command is a menu item that shows its shortcut.

## The parts
- **Projects (v0.2.0):** a project is a folder holding `.vermilion/project.vpf`, a file meant to be committed, while each person's open tabs and expanded folders stay in a file git ignores. The project file can name the language its text is spell checked in, and `.vermilion/dictionary.txt`, committed too, holds the words the project's people add, which the IDE uses inside the project in place of Vermilion's own word list. File → Open Project… lists every known project, and Export Project… packs one into a `.tar.gz` for another person or computer.
- **Encrypted projects (v0.2.0):** a project can be made as encrypted, so that it lives in a container file of its own, named by eight random digits so that no file name or list outside it gives its name away. The container is the LUKS format that Linux uses to encrypt whole disks, with AES-256, which is expected to withstand quantum computers as well. It opens with a password of at least 15 characters, and a recovery key, shown once, stands in for a forgotten one. A guard locks it when the project closes, after 5 minutes without input, when the computer sleeps and after a crash, and Vermilion keeps its unsaved text and recent files inside the container. A security key such as a YubiKey is planned as a second factor, and a check on a real desktop comes first.
- **Explorer (v0.2.0):** a tree with folders first, shown in bold and ending in `/`, hidden files shown inside a project and hidden outside it, Sync to the active tab, a refresh whenever files change on disk, and one window for copying and moving. In a project, Delete moves an item into a folder of its own, `.vermilion/flush/`, and closing the project asks which flushed items go to the system's Trash.
- **Build, Problems and Find in Files (0.2 releases):** a build command, a run command and a working folder kept per project, with CMake's commands offered for a CMake project, and the output in the Build tab, where the errors and warnings of gcc and clang become links that open each file at its line; Find in Files, in the Search tab, shows its matches the same way.
- **Code intelligence (0.2 releases):** through clangd, errors underlined as you type, completion, Go to Definition, Find References and information on hover, with Format File running clang-format and Go to File opening a file by part of its name.
- **Terminal (v0.4.0):** a VTE terminal, built first inside ctxmon, then as the Panel's Terminal tab.
- **Debugger (v0.5.0):** a minimal debugger driving gdb through its Debug Adapter Protocol, with breakpoints in the gutter and their conditions, continue and step, the call stack with each frame's variables, threads, a gdb command line, and keyboard input through the Terminal tab, while attaching, core dumps and remote debugging are left out.
- **The New Project wizard (v0.6.0):** a language, a build preset and a starting skeleton for a new project, with a readable `PROJECT.md` that an agent reads first and helps keep current.
- **Code checks (v0.6.0):** build configurations with sanitizers and hardening flags, Run Tests with each failure as a problem, coverage marked in the gutter, default clang-tidy checks, fuzz tests, and two agent commands, `/review` and `/mutate`, which review a change and show what the tests miss.

## The Agent tab (v0.3.0)
The Agent tab runs an outside coding agent through the Agent Client Protocol, OpenCode first and any agent that speaks the protocol after it, and the 0.3 releases after v0.3.0 add Vermilion's own agent beside it, which reads and edits only through the open tabs. The agent brings its own model, tools and permission rules, so a local llama.cpp server is a setting of the agent, and Vermilion stores no key. The tab streams the conversation, shows each tool call with its permission question, opens a proposed change in the diff view, and handles `/clear`, `/copy` and `/history` itself while passing every other slash command to the agent. Vermilion also runs an MCP server of its own, answering only on the loopback address and only with a token generated at each start, which gives agents the open tabs, their unsaved text, the selection and the Problems list, and whose tools also edit, though only the text of a tab, which waits there unsaved until someone reviews and saves it. There is no plugin system: these protocols, with the language server and debug adapter protocols, are how other programs extend Vermilion.

## ctxmon (v0.4.0)
ctxmon watches running llama.cpp servers, one card each, showing the context in use with a bar, the generation and prompt speeds, graphs of both over time, the latest requests, and warnings at 80% and 95% of the context. Beside the cards, one section shows the PC itself: the CPU, every GPU, the fans, the memory and the swap. Its logic is already built and tested in `src/ctxmon/core`, ported from a Python original that supplies the expected values of its tests, and the window comes later as the ctxmon tab of `vermilion-ide` and as the standalone program `ctxmon`.

## Versions
- 0.1.0: the light editor `vermilion` alone, at the end of milestone M2
- 0.2.0: the IDE's first release, with projects, the Panel and Explorer, at the end of milestone M3, and the 0.2 releases after it add build and run, Problems, Find in Files and code intelligence
- 0.3.0: the Agent tab, and the 0.3 releases after it add Vermilion's own agent
- 0.4.0: ctxmon with the PC readings and the terminal
- 0.5.0: the debugger
- 0.6.0: the cost display, the New Project wizard, the gate framework and the code checks
- 0.9.0: packaging and notices, then an eight-week beta and 1.0.0

The [roadmap's version table](../roadmap.md#versions) gives the full contents of each of these versions, and every release between them, whenever a gate adds something worth shipping or a bug is fixed, takes the next patch number, so 1.0.0 waits until the whole plan is built.
