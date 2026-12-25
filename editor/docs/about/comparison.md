# Comparison
*Data updated on 2026/12/20*

Vermilion is three separate programs, each installed on its own, and its two editors are compared separately, each with editors of its own kind. The light editor `vermilion`, available now, stands beside four plain text and code editors. The IDE `vermilion-ide`, a program of its own from version 0.2.0 that runs beside the light editor rather than replacing it, stands beside Zed and Notepatra, two code editors that pair editing with an AI agent. Each column describes the editor's latest release, and "Yes" means that the editor offers the feature itself, without a plugin from another project.

## The light editor
| | Vermilion (`vermilion`) | gedit | Mousepad | Notepad++ | Crimson Editor |
|---|---|---|---|---|---|
| Latest release | 0.1.8 | 51.1 | 0.7.0 | 8.9.9.1 | 3.94 |
| Written in | C++17 | C | C | C++ | C++ |
| Interface | GTK 4 | GTK 3 | GTK 3 | Win32 | MFC |
| Platforms | Linux | Linux, macOS, Windows | Linux, BSD | Windows | Windows |
| Licence | GPL-3.0-or-later | GPL-2.0-or-later | GPL-2.0-or-later | GPL-3.0-or-later | MIT |
| Recovery after a crash | Yes | — | Yes | Yes | — |
| Compare with the file on disk | Yes | — | — | — | — |
| Printing | — | Yes | Yes | Yes | Yes |
| Spell checking | Yes | Yes | Yes | — | Yes |
| Plugins | — | Yes | Yes | Yes | — |
| Macros | — | — | — | Yes | Yes |
| Made by | [Adam Hainstock](https://github.com/adamjeremy-sk/Vermilion-Editor) | gedit Technology | The Xfce project | Don Ho and contributors | [Ingyu Kang](https://github.com/igkang00/CrimsonEditor) |

## The IDE
| | Vermilion (`vermilion-ide`) | Zed | Notepatra |
|---|---|---|---|
| Latest release | Planned (0.2.0) | 1.33.0 | 0.1.137 |
| Written in | C++17 | Rust | C++ and Rust |
| Interface | GTK 4 | GPUI | Qt 5 |
| Platforms | Linux | Linux, macOS, Windows | Linux, macOS, Windows |
| Licence | GPL-3.0-or-later | GPL-3.0-or-later, parts Apache-2.0 | GPL-3.0 |
| AI agent | Planned (0.3.0) | Yes | Yes |
| Local models | Planned (0.3.0) | Yes | Yes |
| Outside agents | Planned (0.3.0) | Yes | Yes |
| Diff view | Yes | Yes | Yes |
| Git | — | Yes | Yes |
| Encrypted projects | Planned (0.2.0) | — | — |
| Terminal | Planned (0.4.0) | Yes | Yes |
| Debugger | Planned (0.5.0) | Yes | — |
| Plugins | — | Yes | Yes |
| Collaboration | — | Yes | — |
| llama.cpp monitor | Planned (0.4.0) | — | — |
| Telemetry | — | Yes | — |
| Paid plans | — | Yes | — |
| Made by | [Adam Hainstock](https://github.com/adamjeremy-sk/Vermilion-Editor) | Zed Industries | [singhpratech](https://github.com/singhpratech/notepatra) |

A dash (—) means that the editor does not offer the feature, or that its own documentation does not mention it, while "Planned" gives the Vermilion version that should bring it. The versions come from each project's own repository, checked again at every documentation sweep: [gedit](https://gitlab.gnome.org/World/gedit/gedit), [Mousepad](https://gitlab.xfce.org/apps/mousepad), [Notepad++](https://github.com/notepad-plus-plus/notepad-plus-plus), [Crimson Editor](https://github.com/igkang00/CrimsonEditor), [Zed](https://github.com/zed-industries/zed) and [Notepatra](https://github.com/singhpratech/notepatra).
